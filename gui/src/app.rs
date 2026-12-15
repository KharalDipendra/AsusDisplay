use std::collections::{HashMap, HashSet};
use std::path::PathBuf;
use std::rc::Rc;
use std::time::Duration;

use gpui::{
    AnyElement, App, ClipboardItem, Context, Decorations, Div, Entity, FontWeight, InteractiveElement, IntoElement,
    KeyDownEvent, MouseButton, ParentElement, PathPromptOptions, Render, SharedString, Stateful,
    StatefulInteractiveElement, Styled, Subscription, Window, div, prelude::FluentBuilder, px, rgb,
};

use asusdisplay::{Kind, ProductLine};
use asusdisplay::appsync::{AppRule, InstalledApp};
use asusdisplay::color_report::FactoryColorReport;
use asusdisplay::dial::DialInfo;
use asusdisplay::firmware::FirmwareCheckResult;
use asusdisplay::hotkeys_config::{self, HotkeyConfig};
use asusdisplay::multiframe::MultiFrameConfig;
use asusdisplay::os_controls::{DisplayOsInfo, OsThemes};
use asusdisplay::profiles::MonitorProfile;
use asusdisplay::schedule::{ScheduleConfig, ScheduleEntry, parse_time};
use asusdisplay::updater::UpdateInfo;
use asusdisplay::zenscreen::ZenScreenConfig;

use crate::assets::*;
use crate::autostart;
use crate::components::{Callback, TextInput, Variant, button, card, dropdown, row, segmented, slider, switch, toolbar_button};
use crate::gamepad::GamepadManager;
use crate::hotkeys::HotkeyManager;
use crate::i18n::{self, UiLanguage};
use crate::multiframe_ui::{MultiFrameHookManager, flash_monitor_numbers};
use crate::pages;
use crate::settings::{self, GuiSettings};
use crate::target_mode::TargetModeManager;
use crate::theme::{self, AppTheme};
use crate::tray::{SystemTrayHandle, TrayAction, TrayStateSnapshot};
use crate::worker::{FeatureState, LightBarSnapshot, MonitorInfo, WorkerCommand, WorkerEvent, WorkerHandle};

const REPO_URL: &str = "https://github.com/KharalDipendra/AsusDisplay";

/// Settings that mean nothing to most people (the OSD remote and the VCP table version).
const HIDDEN: [&str; 2] = ["vcp-version", "osd"];

#[derive(Clone, Copy, PartialEq, Eq)]
pub(crate) enum Page {
    Picture,
    Color,
    Gaming,
    OledCare,
    Spatial,
    Inputs,
    MultiScreen,
    HotKeys,
    System,
    LightBar,
    ProArt,
    ZenScreen,
    Profiles,
    Settings,
}

impl Page {
    const ALL: [Page; 14] = [
        Page::Picture,
        Page::Color,
        Page::Gaming,
        Page::OledCare,
        Page::Spatial,
        Page::Inputs,
        Page::MultiScreen,
        Page::HotKeys,
        Page::System,
        Page::LightBar,
        Page::ProArt,
        Page::ZenScreen,
        Page::Profiles,
        Page::Settings,
    ];

    fn parse(s: &str) -> Option<Page> {
        match s.trim().to_ascii_lowercase().as_str() {
            "picture" => Some(Page::Picture),
            "color" | "colour" => Some(Page::Color),
            "gaming" => Some(Page::Gaming),
            "oled" | "oled-care" | "oledcare" => Some(Page::OledCare),
            "spatial" | "glasses" | "airvision" => Some(Page::Spatial),
            "inputs" | "input" => Some(Page::Inputs),
            "multiscreen" | "multiframe" | "multi-screen" => Some(Page::MultiScreen),
            "hotkeys" | "hotkey" => Some(Page::HotKeys),
            "system" => Some(Page::System),
            "lightbar" | "light-bar" => Some(Page::LightBar),
            "proart" | "calibration" | "dial" => Some(Page::ProArt),
            "zenscreen" | "battery" => Some(Page::ZenScreen),
            "profiles" | "profile" => Some(Page::Profiles),
            "settings" | "setting" => Some(Page::Settings),
            _ => None,
        }
    }

    fn i18n_key(self) -> &'static str {
        match self {
            Page::Picture => "picture",
            Page::Color => "color",
            Page::Gaming => "gaming",
            Page::OledCare => "oled",
            Page::Spatial => "spatial",
            Page::Inputs => "inputs",
            Page::MultiScreen => "multiscreen",
            Page::HotKeys => "hotkeys",
            Page::System => "system",
            Page::LightBar => "lightbar",
            Page::ProArt => "proart",
            Page::ZenScreen => "zenscreen",
            Page::Profiles => "profiles",
            Page::Settings => "settings",
        }
    }

    fn label(self, lang: UiLanguage) -> &'static str {
        i18n::tr(lang, self.i18n_key())
    }

    fn icon(self) -> &'static [u8] {
        match self {
            Page::Picture => ICON_SUN,
            Page::Color => ICON_DROP,
            Page::Gaming => ICON_CROSSHAIR,
            Page::OledCare => ICON_SHIELD,
            Page::Spatial | Page::System => ICON_MONITOR,
            Page::Inputs | Page::MultiScreen => ICON_PIP,
            Page::HotKeys | Page::Settings => ICON_SLIDERS,
            Page::LightBar => ICON_LIGHTBAR,
            Page::ProArt | Page::ZenScreen | Page::Profiles => ICON_LAYERS,
        }
    }
}

/// Which page a monitor setting lives on, from the library's group.
fn page_of(f: &FeatureState) -> Page {
    match (f.key, f.group) {
        ("input" | "kvm", _) | (_, "PIP") => Page::Inputs,
        (_, "Picture" | "HDR") => Page::Picture,
        (_, "Color") => Page::Color,
        (_, "Gaming" | "GamePlus") => Page::Gaming,
        (_, "OLED Care") => Page::OledCare,
        (_, "Spatial") => Page::Spatial,
        _ => Page::System,
    }
}

fn section_of(f: &FeatureState) -> &'static str {
    match (f.key, f.group) {
        ("input" | "kvm", _) => "Input",
        (_, "PIP") => "Picture in Picture",
        (_, "OSD") => "On-Screen Menu",
        (_, "Info") => "About This Monitor",
        (_, group) => group,
    }
}

/// App state that outlives the window while it's hidden in the tray.
pub struct DaemonState {
    pub worker: WorkerHandle,
    tray: Option<SystemTrayHandle>,
    hotkeys: HotkeyManager,
    pub(crate) hotkeys_cfg: HotkeyConfig,
    gamepad: GamepadManager,
    target_mode: TargetModeManager,
    multiframe_hooks: MultiFrameHookManager,
    pub(crate) settings: GuiSettings,
    window_visible: bool,
    pub(crate) monitors: Vec<MonitorInfo>,
    pub(crate) active: usize,
    scanning: bool,
    discovery_hint: Option<String>,
    features: HashMap<usize, Vec<FeatureState>>,
    failed: HashSet<usize>,
    pub(crate) lightbar: Option<LightBarSnapshot>,
    profiles: Vec<MonitorProfile>,
    appsync: asusdisplay::appsync::AppSyncConfig,
    appsync_match: Option<String>,
    installed_apps: Vec<InstalledApp>,
    schedule: ScheduleConfig,
    schedule_active: Option<String>,
    pub(crate) multiframe: MultiFrameConfig,
    pub(crate) zenscreen: ZenScreenConfig,
    fw_checks: HashMap<usize, FirmwareCheckResult>,
    pub(crate) color_reports: HashMap<usize, FactoryColorReport>,
    pub(crate) icc_profiles: Vec<PathBuf>,
    pub(crate) dial: Option<DialInfo>,
    pub(crate) os_displays: Vec<DisplayOsInfo>,
    pub(crate) os_themes: OsThemes,
    #[cfg_attr(not(windows), allow(dead_code))]
    pub(crate) taskbar_autohide: Option<bool>,
    comparing: HashMap<usize, bool>,
    requested_page: Option<Page>,
    status: Option<(String, bool)>,
    status_seq: u64,
    autostart: bool,
    update_info: Option<UpdateInfo>,
    update_checking: bool,
    update_applying: Option<String>,
    update_dismissed: Option<String>,
}

impl DaemonState {
    #[allow(clippy::too_many_arguments)]
    pub fn new(
        worker: WorkerHandle,
        tray: Option<SystemTrayHandle>,
        hotkeys: HotkeyManager,
        hotkeys_cfg: HotkeyConfig,
        gamepad: GamepadManager,
        target_mode: TargetModeManager,
        multiframe_hooks: MultiFrameHookManager,
        settings: GuiSettings,
        window_visible: bool,
        _cx: &mut Context<Self>,
    ) -> Self {
        let active = std::env::args()
            .skip_while(|a| a != "--monitor" && a != "-m")
            .nth(1)
            .and_then(|v| v.parse().ok())
            .unwrap_or(0);
        Self {
            worker,
            tray,
            hotkeys,
            hotkeys_cfg,
            gamepad,
            target_mode,
            multiframe_hooks,
            settings,
            window_visible,
            monitors: Vec::new(),
            active,
            scanning: true,
            discovery_hint: None,
            features: HashMap::new(),
            failed: HashSet::new(),
            lightbar: None,
            profiles: Vec::new(),
            appsync: Default::default(),
            appsync_match: None,
            installed_apps: Vec::new(),
            schedule: Default::default(),
            schedule_active: None,
            multiframe: Default::default(),
            zenscreen: Default::default(),
            fw_checks: HashMap::new(),
            color_reports: HashMap::new(),
            icc_profiles: Vec::new(),
            dial: None,
            os_displays: Vec::new(),
            os_themes: OsThemes { system_light: false, app_light: false },
            taskbar_autohide: None,
            comparing: HashMap::new(),
            requested_page: None,
            status: None,
            status_seq: 0,
            autostart: autostart::is_autostart_enabled(),
            update_info: None,
            update_checking: false,
            update_applying: None,
            update_dismissed: None,
        }
    }

    pub fn stop_background_managers(&mut self) {
        self.hotkeys.stop();
        self.gamepad.stop();
        self.target_mode.stop();
        self.multiframe_hooks.stop();
    }

    pub fn request_page(&mut self, name: &str, cx: &mut Context<Self>) {
        if let Some(p) = Page::parse(name) {
            self.requested_page = Some(p);
            cx.notify();
        }
    }

    pub(crate) fn update_hotkey_config(&mut self, cfg: HotkeyConfig, cx: &mut Context<Self>) {
        if let Err(e) = hotkeys_config::save_config(&cfg) {
            self.set_status(format!("Couldn't save hotkeys: {e}"), true, cx);
        }
        self.hotkeys_cfg = cfg.clone();
        self.settings.hotkeys_enabled = cfg.enabled;
        let _ = settings::save(&self.settings);
        self.hotkeys.reload(cfg.clone());
        self.gamepad.set_enabled(cfg.gamepad_osd_enabled);
        cx.notify();
    }

    pub(crate) fn update_multiframe(&mut self, cfg: MultiFrameConfig, cx: &mut Context<Self>) {
        self.multiframe_hooks.reload(cfg.clone());
        self.multiframe = cfg.clone();
        self.worker.send(WorkerCommand::SaveMultiFrameConfig { config: cfg });
        cx.notify();
    }

    pub(crate) fn update_zenscreen(&mut self, cfg: ZenScreenConfig, cx: &mut Context<Self>) {
        self.zenscreen = cfg.clone();
        self.worker.send(WorkerCommand::SaveZenScreenConfig { config: cfg });
        cx.notify();
    }

    pub(crate) fn identify_monitors(&self) {
        flash_monitor_numbers(self.os_displays.clone());
    }

    fn sync_target_mode_overlay(&mut self) {
        let active_mon = self.monitors.get(self.active);
        let oled_bounds = if self.settings.target_mode
            && let Some(m) = active_mon
            && m.is_oled
        {
            self.os_displays
                .iter()
                .find(|d| d.id.split('#').next().unwrap_or(&d.id).eq_ignore_ascii_case(m.id.split('#').next().unwrap_or(&m.id)))
                .map(|d| d.work_area)
        } else {
            None
        };
        self.target_mode.sync(self.settings.target_mode, oled_bounds);
    }

    fn sync_theme(&self) {
        let line = self.monitors.get(self.active).map_or(ProductLine::Unknown, |m| m.product_line);
        theme::set_active_theme(self.settings.theme, line);
    }

    fn update_settings(&mut self, change: impl FnOnce(&mut GuiSettings), cx: &mut Context<Self>) {
        change(&mut self.settings);
        if let Err(e) = settings::save(&self.settings) {
            self.set_status(format!("Couldn't save settings: {e}"), true, cx);
        }
        cx.notify();
    }

    pub fn sync_window_visible(&mut self, visible: bool) {
        if self.window_visible != visible {
            self.window_visible = visible;
            self.sync_tray();
        }
    }

    fn active_features(&self) -> &[FeatureState] {
        self.features.get(&self.active).map_or(&[], Vec::as_slice)
    }

    pub(crate) fn feature(&self, key: &str) -> Option<&FeatureState> {
        self.active_features().iter().find(|f| f.key == key && f.supported)
    }

    fn discover(&mut self, cx: &mut Context<Self>) {
        self.scanning = true;
        self.worker.send(WorkerCommand::Discover { fresh: true });
        self.worker.send(WorkerCommand::RefreshLightBar);
        cx.notify();
    }

    fn select_monitor(&mut self, index: usize, cx: &mut Context<Self>) {
        if index >= self.monitors.len() {
            return;
        }
        self.active = index;
        self.sync_theme();
        self.sync_target_mode_overlay();
        self.worker.send(WorkerCommand::SetActiveMonitor { index });
        self.worker.send(WorkerCommand::LoadMonitor { index });
        self.sync_tray();
        cx.notify();
    }

    /// Shows the new value right away and queues the write; the worker reports back if it fails.
    fn write(&mut self, key: &'static str, input: String, force: bool, cx: &mut Context<Self>) {
        if self.settings.sync_brightness
            && key == "brightness"
            && self.monitors.len() > 1
            && let Ok(new_val) = input.parse::<i32>()
        {
            let active = self.active;
            let old_val = self
                .features
                .get(&active)
                .and_then(|l| l.iter().find(|f| f.key == "brightness"))
                .map(|f| i32::from(f.current));
            let delta = old_val.map(|old| new_val - old);

            for index in 0..self.monitors.len() {
                let target_val: u16 = if index == active {
                    new_val.clamp(0, 100) as u16
                } else if let Some(d) = delta
                    && let Some(f) = self.features.get(&index).and_then(|l| l.iter().find(|f| f.key == "brightness"))
                {
                    let max = i32::from(f.max.max(1));
                    (i32::from(f.current) + d).clamp(0, max) as u16
                } else {
                    new_val.clamp(0, 100) as u16
                };

                if let Some(f) = self.features.get_mut(&index).and_then(|l| l.iter_mut().find(|f| f.key == "brightness")) {
                    f.current = target_val;
                }
                self.worker.send(WorkerCommand::Write {
                    index,
                    key,
                    input: target_val.to_string(),
                    force,
                });
            }
            self.sync_tray();
            cx.notify();
            return;
        }

        let index = self.active;
        let is_proart = self.monitors.get(index).is_some_and(|m| m.product_line == ProductLine::ProArt);
        if let Some(list) = self.features.get_mut(&index) {
            if let Some(f) = list.iter_mut().find(|f| f.key == key) {
                match f.kind {
                    Kind::Continuous => f.current = input.parse().unwrap_or(f.current),
                    Kind::Toggle => f.on = input == "on",
                    Kind::Enum => {
                        f.selected = Some(input.clone());
                        if let Some(c) = f.choices.iter().find(|c| c.name == input) {
                            f.text = c.label.clone();
                        }
                    }
                    _ => {}
                }
            }
            if key == "color-temp" && !is_proart {
                let is_user = input.eq_ignore_ascii_case("user");
                for f in list.iter_mut().filter(|f| matches!(f.key, "red" | "green" | "blue")) {
                    if is_user {
                        if f.blocked.as_deref() == Some("Set Color Temperature to User") {
                            f.blocked = None;
                        }
                    } else {
                        f.blocked = Some("Set Color Temperature to User".into());
                    }
                }
            }
        }
        self.worker.send(WorkerCommand::Write { index, key, input, force });
        self.sync_tray();
        cx.notify();
    }

    pub(crate) fn update_lightbar(&mut self, cmd: WorkerCommand, change: impl FnOnce(&mut asusdisplay::lightbar::LightBarHwState), cx: &mut Context<Self>) {
        if let Some(lb) = &mut self.lightbar {
            change(&mut lb.state);
        }
        self.worker.send(cmd);
        self.sync_tray();
        cx.notify();
    }

    fn save_appsync(&mut self, change: impl FnOnce(&mut asusdisplay::appsync::AppSyncConfig), cx: &mut Context<Self>) {
        change(&mut self.appsync);
        self.worker.send(WorkerCommand::SaveAppSyncConfig { config: self.appsync.clone() });
        cx.notify();
    }

    fn save_schedule(&mut self, change: impl FnOnce(&mut ScheduleConfig), cx: &mut Context<Self>) {
        change(&mut self.schedule);
        self.schedule.entries.sort_by_key(ScheduleEntry::minutes_of_day);
        self.worker.send(WorkerCommand::SaveScheduleConfig { config: self.schedule.clone() });
        cx.notify();
    }

    fn cycle_choice(&mut self, key: &'static str, cx: &mut Context<Self>) {
        let Some(f) = self.feature(key) else { return };
        if f.choices.is_empty() {
            return;
        }
        let next_idx = f
            .selected
            .as_deref()
            .and_then(|cur| f.choices.iter().position(|c| c.name == cur))
            .map_or(0, |i| (i + 1) % f.choices.len());
        let next = f.choices[next_idx].name.clone();
        self.write(key, next, false, cx);
    }

    fn set_status(&mut self, message: impl Into<String>, is_error: bool, cx: &mut Context<Self>) {
        self.status = Some((message.into(), is_error));
        self.status_seq += 1;
        let seq = self.status_seq;
        let secs = if is_error { 8 } else { 4 };
        cx.spawn(async move |this, cx| {
            cx.background_executor().timer(Duration::from_secs(secs)).await;
            let _ = this.update(cx, |s, cx| {
                if s.status_seq == seq {
                    s.status = None;
                    cx.notify();
                }
            });
        })
        .detach();
        cx.notify();
    }

    fn set_autostart(&mut self, enabled: bool, cx: &mut Context<Self>) {
        match autostart::set_autostart_enabled(enabled) {
            Ok(()) => self.autostart = autostart::is_autostart_enabled(),
            Err(e) => self.set_status(format!("Couldn't change launch at login: {e}"), true, cx),
        }
        cx.notify();
    }

    fn start_update_check(&mut self, cx: &mut Context<Self>) {
        if !self.update_checking && self.update_applying.is_none() {
            self.update_checking = true;
            self.worker.send(WorkerCommand::CheckForUpdate { manual: true });
            cx.notify();
        }
    }

    fn start_update_apply(&mut self, info: UpdateInfo, cx: &mut Context<Self>) {
        if self.update_applying.is_none() {
            self.update_applying = Some(format!("Downloading {}…", info.tag));
            self.worker.send(WorkerCommand::ApplyUpdate { info });
            cx.notify();
        }
    }

    pub(crate) fn handle_worker_event(&mut self, event: WorkerEvent, cx: &mut Context<Self>) {
        match event {
            WorkerEvent::MonitorsDiscovered { monitors, hint } => {
                let previous = self.monitors.get(self.active).map(|m| m.model_name.clone());
                self.monitors = monitors;
                self.scanning = false;
                self.discovery_hint = hint;
                self.features.clear();
                self.failed.clear();
                self.fw_checks.clear();
                self.comparing.clear();
                if let Some(i) = previous.and_then(|p| self.monitors.iter().position(|m| m.model_name == p)) {
                    self.active = i;
                }
                if self.active >= self.monitors.len() {
                    self.active = 0;
                }
                self.sync_theme();
                self.sync_target_mode_overlay();
                if !self.monitors.is_empty() {
                    self.worker.send(WorkerCommand::SetActiveMonitor { index: self.active });
                    self.worker.send(WorkerCommand::LoadMonitor { index: self.active });
                }
            }
            WorkerEvent::MonitorLoaded { index, features } => {
                self.failed.remove(&index);
                self.discovery_hint = None;
                if self.settings.sync_osd_language
                    && index == self.active
                    && let Some(lang_str) = features.iter().find(|f| f.key == "language").and_then(|f| f.selected.as_deref())
                    && let Some(ui_lang) = UiLanguage::from_osd_choice_name(lang_str)
                {
                    self.settings.ui_language = ui_lang;
                }
                self.features.insert(index, features);
            }
            WorkerEvent::MonitorFailed { index, hint } => {
                self.failed.insert(index);
                if hint.is_some() {
                    self.discovery_hint = hint;
                }
            }
            WorkerEvent::FeatureUpdated { index, feature } => {
                if let Some(f) = self.features.get_mut(&index).and_then(|l| l.iter_mut().find(|f| f.key == feature.key)) {
                    *f = feature;
                }
            }
            WorkerEvent::FeaturesUpdated { index, features } => {
                if let Some(list) = self.features.get_mut(&index) {
                    for feature in features {
                        if let Some(f) = list.iter_mut().find(|f| f.key == feature.key) {
                            *f = feature;
                        }
                    }
                }
            }
            WorkerEvent::LightBarLoaded { snapshot } => self.lightbar = snapshot,
            WorkerEvent::ProfilesUpdated { profiles } => self.profiles = profiles,
            WorkerEvent::AppSyncUpdated { config, active_rule } => {
                self.appsync = config;
                self.appsync_match = active_rule;
            }
            WorkerEvent::InstalledAppsUpdated { apps } => self.installed_apps = apps,
            WorkerEvent::ScheduleUpdated { config, active_entry } => {
                self.schedule = config;
                self.schedule_active = active_entry;
            }
            WorkerEvent::FirmwareChecked { index, result } => {
                self.fw_checks.insert(index, result);
            }
            WorkerEvent::ColorReportLoaded { index, report } => {
                self.color_reports.insert(index, report);
            }
            WorkerEvent::IccProfilesUpdated { profiles } => self.icc_profiles = profiles,
            WorkerEvent::DialUpdated { info } => self.dial = info,
            WorkerEvent::OsInfoUpdated { displays, themes, taskbar_autohide } => {
                self.os_displays = displays;
                self.os_themes = themes;
                self.taskbar_autohide = taskbar_autohide;
                self.sync_target_mode_overlay();
            }
            WorkerEvent::MultiFrameUpdated { config } => self.multiframe = config,
            WorkerEvent::ZenScreenUpdated { config } => self.zenscreen = config,
            WorkerEvent::ReportGenerated { markdown } => {
                cx.write_to_clipboard(ClipboardItem::new_string(markdown));
                self.set_status("Support report copied to the clipboard", false, cx);
            }
            WorkerEvent::CompareStateChanged { index, comparing } => {
                self.comparing.insert(index, comparing);
            }
            WorkerEvent::UpdateChecked { info, manual } => {
                self.update_checking = false;
                let up_to_date = !info.update_available;
                let current = info.current_version.clone();
                if manual && info.update_available {
                    self.update_dismissed = None;
                }
                self.update_info = Some(info);
                if manual && up_to_date {
                    self.set_status(format!("AsusDisplay {current} is up to date"), false, cx);
                }
            }
            WorkerEvent::UpdateApplying { status } => {
                self.update_applying = Some(status);
            }
            WorkerEvent::UpdateApplyFailed { error } => {
                self.update_applying = None;
                self.set_status(format!("Update failed: {error}"), true, cx);
            }
            WorkerEvent::UpdateManualRequired { message, url } => {
                self.update_applying = None;
                self.set_status(message, false, cx);
                cx.open_url(&url);
            }
            WorkerEvent::UpdateRestarting { message } => {
                self.update_applying = Some(message);
                self.stop_background_managers();
                self.worker.send(WorkerCommand::Shutdown);
                crate::ipc::cleanup_ipc_file();
                cx.quit();
                return;
            }
            WorkerEvent::StatusMessage { message, is_error } => {
                if is_error && message.starts_with("Update check failed:") {
                    self.update_checking = false;
                }
                self.set_status(message, is_error, cx);
            }
        }
        self.sync_tray();
        cx.notify();
    }

    pub fn handle_tray_action(&mut self, action: TrayAction, cx: &mut Context<Self>) {
        match action {
            TrayAction::SelectMonitor(index) => self.select_monitor(index, cx),
            TrayAction::Write { key, input } => self.write(key, input, false, cx),
            TrayAction::StepBrightness(delta) => {
                if self.settings.sync_brightness && self.monitors.len() > 1 {
                    for index in 0..self.monitors.len() {
                        self.worker.send(WorkerCommand::StepBrightness { index, delta });
                    }
                } else {
                    self.worker.send(WorkerCommand::StepBrightness { index: self.active, delta });
                }
            }
            TrayAction::HotkeyTriggered(action) => {
                self.worker.send(WorkerCommand::ExecuteHotkey {
                    action,
                    target_under_cursor: self.hotkeys_cfg.target_under_cursor,
                });
            }
            TrayAction::OsdOperate(op) => {
                self.worker.send(WorkerCommand::OsdOperate { index: self.active, op });
            }
            TrayAction::ApplyProfile(name) => self.worker.send(WorkerCommand::ApplyProfile { index: self.active, name }),
            TrayAction::SetLightBarPower(on) => self.update_lightbar(
                WorkerCommand::SetLightBarPower { on },
                |s| {
                    s.front_on = on;
                    s.rgb_on = on && s.rgb_on;
                },
                cx,
            ),
            TrayAction::SetLightBarBrightness(level) => self.update_lightbar(
                WorkerCommand::SetLightBarBrightness { level },
                |s| {
                    s.front_on = level > 0;
                    s.brightness = level;
                },
                cx,
            ),
            TrayAction::ToggleCrosshair => {
                if let Some(f) = self.feature("crosshair") {
                    let is_off = f.selected.as_deref().is_none_or(|s| s == "off");
                    let next = if is_off {
                        f.choices.iter().find(|c| c.name != "off").map(|c| c.name.clone())
                    } else {
                        Some("off".to_string())
                    };
                    if let Some(val) = next {
                        self.write("crosshair", val, false, cx);
                    }
                }
            }
            TrayAction::CycleFpsCounter => self.cycle_choice("fps-counter", cx),
            TrayAction::CycleInput => self.cycle_choice("input", cx),
            TrayAction::Standby => self.write("power", "standby".into(), true, cx),
            TrayAction::Refresh => self.discover(cx),
            TrayAction::ToggleWindow | TrayAction::ShowWindow { .. } | TrayAction::Quit => {}
        }
    }

    fn sync_tray(&self) {
        let Some(tray) = &self.tray else { return };
        let info = self.monitors.get(self.active);
        let choices = |key| {
            self.feature(key).map_or_else(Vec::new, |f| f.choices.iter().map(|c| (c.name.clone(), c.label.clone())).collect())
        };
        let level = |key| self.feature(key).filter(|f| f.blocked.is_none()).map(|f| f.current);
        let hdr_choices = self.feature("hdr").map_or_else(Vec::new, |f| {
            f.choices
                .iter()
                .filter(|c| c.raw != 0)
                .map(|c| (c.name.clone(), c.label.clone()))
                .collect()
        });
        tray.update(TrayStateSnapshot {
            monitors: self.monitors.clone(),
            active_monitor: self.active,
            model_name: info.map(|m| m.model_name.clone()).unwrap_or_default(),
            connector: info.map(|m| m.connector.clone()).unwrap_or_default(),
            is_oled: info.is_some_and(|m| m.is_oled),
            brightness: level("brightness"),
            contrast: level("contrast"),
            current_mode: self.feature("mode").and_then(|f| f.selected.clone()),
            available_modes: choices("mode"),
            current_hdr: self.feature("hdr").and_then(|f| f.selected.clone()),
            available_hdr: hdr_choices,
            current_input: self.feature("input").and_then(|f| f.selected.clone()),
            available_inputs: choices("input"),
            profiles: self.profiles.iter().map(|p| p.name.clone()).collect(),
            lightbar_connected: self.lightbar.is_some(),
            lightbar_on: self.lightbar.as_ref().is_some_and(|l| l.state.front_on || l.state.rgb_on),
            window_visible: self.window_visible,
        });
    }
}

/// Asks before a disruptive write (power off, reset, pixel cleaning).
struct Confirm {
    key: &'static str,
    input: String,
    title: String,
    body: String,
}

pub struct MainView {
    pub(crate) daemon: Entity<DaemonState>,
    _sub: Subscription,
    page: Page,
    /// The dropdown that is open, by id.
    pub(crate) open_menu: Option<SharedString>,
    confirm: Option<Confirm>,
    profile_name: TextInput,
    export_dwc: bool,
    rule_process: TextInput,
    rule_mode: Option<String>,
    rule_monitor: Option<String>,
    schedule_time: TextInput,
    schedule_target: Option<String>,
    pub(crate) lb_rule_process: TextInput,
    pub(crate) lb_rule_preset: Option<String>,
    #[cfg_attr(not(target_os = "linux"), allow(dead_code))]
    move_pending: bool,
}

impl MainView {
    pub fn new(daemon: Entity<DaemonState>, _window: &mut Window, cx: &mut Context<Self>) -> Self {
        let initial_page = std::env::args()
            .skip_while(|a| a != "--page" && a != "-p")
            .nth(1)
            .and_then(|v| Page::parse(&v))
            .unwrap_or(Page::Picture);
        daemon.update(cx, |s, _| {
            if s.installed_apps.is_empty() {
                s.worker.send(WorkerCommand::RefreshInstalledApps);
            }
        });
        Self {
            _sub: cx.observe(&daemon, |this, d, cx| {
                let req = d.update(cx, |s, _| s.requested_page.take());
                if let Some(p) = req {
                    this.page = p;
                }
                cx.notify();
            }),
            daemon,
            page: initial_page,
            open_menu: None,
            confirm: None,
            profile_name: TextInput::new("Profile name, e.g. Night", cx),
            export_dwc: false,
            rule_process: TextInput::new("App name, e.g. cs2 or mpv", cx),
            rule_mode: None,
            rule_monitor: None,
            schedule_time: TextInput::new("Time (24h), e.g. 21:00", cx),
            schedule_target: Some("bright:40".into()),
            lb_rule_process: TextInput::new("App name for Light Bar preset", cx),
            lb_rule_preset: None,
            move_pending: false,
        }
    }

    fn write(&mut self, key: &'static str, input: String, cx: &mut Context<Self>) {
        let feature = self.daemon.read(cx).feature(key).cloned();
        match feature {
            Some(f) if f.force && !(f.kind == Kind::Toggle && input == "off") => {
                let choice = f.choices.iter().find(|c| c.name == input).map(|c| c.label.clone());
                self.confirm = Some(Confirm {
                    key,
                    input,
                    title: choice.map_or_else(|| format!("{}?", f.label), |c| format!("{}: {c}?", f.label)),
                    body: f.note.unwrap_or("This can interrupt what's on screen.").to_string(),
                });
            }
            _ => self.daemon.update(cx, |s, cx| s.write(key, input, false, cx)),
        }
        cx.notify();
    }

    fn save_profile(&mut self, cx: &mut Context<Self>) {
        let name = self.profile_name.value.trim().to_string();
        self.daemon.update(cx, |s, cx| {
            if name.is_empty() {
                s.set_status("Type a name for the profile first", true, cx);
            } else {
                s.worker.send(WorkerCommand::SaveProfile { index: s.active, name });
            }
        });
        self.profile_name.value.clear();
    }

    fn add_rule(&mut self, cx: &mut Context<Self>) {
        let process = self.rule_process.value.trim().to_string();
        let target = self.rule_mode.as_deref().and_then(|v| {
            if let Some(raw) = v.strip_prefix("mode:") {
                raw.parse::<u16>().ok().map(|m| (Some(m), None))
            } else if let Some(profile) = v.strip_prefix("profile:") {
                Some((None, Some(profile.to_string())))
            } else {
                v.parse::<u16>().ok().map(|m| (Some(m), None))
            }
        });
        let (Some((target_mode, target_profile)), false) = (target, process.is_empty()) else {
            self.daemon.update(cx, |s, cx| s.set_status("Type an app name and pick a picture mode or profile", true, cx));
            return;
        };
        let rule_mon = self.rule_monitor.clone();
        self.daemon.update(cx, |s, cx| {
            s.save_appsync(
                |c| {
                    let id = format!("rule-{}", c.rules.len() + 1);
                    let name = process.trim_end_matches(".exe").to_string();
                    c.rules.push(AppRule {
                        id,
                        name,
                        process_match: process,
                        target_mode,
                        target_profile,
                        monitor: rule_mon.clone(),
                        enabled: true,
                    });
                },
                cx,
            )
        });
        self.rule_process.value.clear();
    }

    fn add_schedule_entry(&mut self, cx: &mut Context<Self>) {
        let Some((hour, minute)) = parse_time(&self.schedule_time.value) else {
            self.daemon.update(cx, |s, cx| s.set_status("Enter a 24-hour time like 08:00 or 21:30", true, cx));
            return;
        };
        let target = self.schedule_target.as_deref().and_then(|v| {
            if let Some(level) = v.strip_prefix("bright:") {
                level.parse::<u16>().ok().map(|b| (Some(b), None, format!("Brightness {b}%")))
            } else {
                v.strip_prefix("profile:")
                    .map(|profile| (None, Some(profile.to_string()), format!("Profile {profile}")))
            }
        });
        let Some((target_brightness, target_profile, name)) = target else {
            self.daemon.update(cx, |s, cx| s.set_status("Pick a brightness level or saved profile", true, cx));
            return;
        };
        self.daemon.update(cx, |s, cx| {
            s.save_schedule(
                |c| {
                    let id = format!("sched-{:02}{:02}-{}", hour, minute, c.entries.len() + 1);
                    c.entries.push(ScheduleEntry {
                        id,
                        name,
                        hour,
                        minute,
                        target_brightness,
                        target_profile,
                        enabled: true,
                    });
                },
                cx,
            )
        });
        self.schedule_time.value.clear();
    }
}

/// Wraps a view update as a click handler.
pub(crate) fn on_view(view: &Entity<MainView>, f: impl Fn(&mut MainView, &mut Context<MainView>) + 'static) -> impl Fn(&mut Window, &mut App) + 'static {
    let view = view.clone();
    move |_, cx| {
        view.update(cx, |this, cx| {
            f(this, cx);
            cx.notify();
        })
    }
}

pub(crate) fn on_daemon(daemon: &Entity<DaemonState>, f: impl Fn(&mut DaemonState, &mut Context<DaemonState>) + 'static) -> impl Fn(&mut Window, &mut App) + 'static {
    let daemon = daemon.clone();
    move |_, cx| daemon.update(cx, |s, cx| f(s, cx))
}

pub(crate) fn hint(text: impl Into<String>) -> Option<(String, gpui::Rgba)> {
    Some((text.into(), theme::subtle()))
}

fn monitor_label(monitors: &[MonitorInfo], i: usize) -> String {
    let m = &monitors[i];
    let twins = monitors.iter().filter(|o| o.model_name == m.model_name).count();
    if twins > 1 { format!("{} ({})", m.model_name, i + 1) } else { m.model_name.clone() }
}

impl MainView {
    fn titlebar(&self, state: &DaemonState, view: &Entity<Self>, window: &Window) -> impl IntoElement {
        let client_decorated = matches!(window.window_decorations(), Decorations::Client { .. });
        let controls = cfg!(windows) || (cfg!(target_os = "linux") && client_decorated);

        let tabs = (0..state.monitors.len()).map(|i| {
            let active = i == state.active;
            div()
                .id(("monitor-tab", i))
                .h(px(28.))
                .px(px(12.))
                .rounded(px(6.))
                .flex()
                .items_center()
                .gap(px(8.))
                .text_size(px(13.))
                .text_color(if active { theme::text() } else { theme::subtle() })
                .when(active, |d| d.bg(theme::overlay()))
                .cursor_pointer()
                .hover(|s| s.bg(theme::hover()).text_color(theme::text()))
                .on_click(on_daemon(&self.daemon, move |s, cx| s.select_monitor(i, cx)).pipe_click())
                .child(icon(ICON_MONITOR, 14., if active { theme::accent() } else { theme::muted() }))
                .child(monitor_label(&state.monitors, i))
        });

        div()
            .h(px(40.))
            .flex_shrink_0()
            .flex()
            .items_center()
            .bg(theme::surface())
            .border_b_1()
            .border_color(theme::border())
            .child(
                drag_area(div().id("title"), view)
                    .h_full()
                    .pl(px(14.))
                    .pr(px(16.))
                    .flex()
                    .items_center()
                    .gap(px(8.))
                    .child(icon(ICON_LOGO, 18., theme::accent()))
                    .child(div().text_size(px(13.)).font_weight(FontWeight::SEMIBOLD).child("AsusDisplay")),
            )
            .child(div().flex().items_center().gap(px(4.)).children(tabs))
            .child(drag_area(div().id("title-drag"), view).flex_1().h_full())
            .child(div().pr(px(6.)).child(toolbar_button(
                "rescan",
                ICON_REFRESH,
                if state.scanning { "Scanning…" } else { "Rescan" },
                on_daemon(&self.daemon, |s, cx| s.discover(cx)),
            )))
            .when(controls, |d| d.child(self.window_controls(window)))
    }

    fn window_controls(&self, window: &Window) -> impl IntoElement {
        let max_icon = if window.is_maximized() { ICON_WIN_RESTORE } else { ICON_WIN_MAX };
        let control = |id: &'static str, data: &'static [u8], close: bool| {
            div()
                .id(id)
                .w(px(46.))
                .h_full()
                .flex()
                .items_center()
                .justify_center()
                .text_color(theme::subtle())
                .hover(move |s| if close { s.bg(rgb(0xc42b1c)).text_color(theme::text()) } else { s.bg(theme::hover()) })
                .child(gpui::svg().data(data).size(px(14.)).text_color(theme::subtle()))
        };

        #[cfg(not(target_os = "linux"))]
        let buttons = [
            control("win-min", ICON_WIN_MIN, false).window_control_area(gpui::WindowControlArea::Min),
            control("win-max", max_icon, false).window_control_area(gpui::WindowControlArea::Max),
            control("win-close", ICON_WIN_CLOSE, true).window_control_area(gpui::WindowControlArea::Close),
        ];
        #[cfg(target_os = "linux")]
        let buttons = {
            let daemon = self.daemon.clone();
            [
                control("win-min", ICON_WIN_MIN, false).on_click(|_, w, _| w.minimize_window()),
                control("win-max", max_icon, false).on_click(|_, w, _| w.zoom_window()),
                control("win-close", ICON_WIN_CLOSE, true).on_click(move |_, w, cx| {
                    daemon.update(cx, |s, _| s.sync_window_visible(false));
                    w.remove_window();
                }),
            ]
        };
        div().h_full().flex().children(buttons)
    }

    fn sidebar(&self, pages: &[Page], lang: UiLanguage, view: &Entity<Self>) -> impl IntoElement {
        div()
            .w(px(200.))
            .flex_shrink_0()
            .h_full()
            .p(px(10.))
            .flex()
            .flex_col()
            .gap(px(2.))
            .bg(theme::surface())
            .border_r_1()
            .border_color(theme::border())
            .children(pages.iter().map(|&p| {
                let active = p == self.page;
                let lbl = p.label(lang);
                div()
                    .id(SharedString::from(p.i18n_key()))
                    .h(px(36.))
                    .px(px(10.))
                    .rounded(px(6.))
                    .flex()
                    .items_center()
                    .gap(px(10.))
                    .text_size(px(14.))
                    .text_color(if active { theme::text() } else { theme::subtle() })
                    .when(active, |d| d.bg(theme::overlay()))
                    .cursor_pointer()
                    .hover(|s| s.bg(theme::hover()).text_color(theme::text()))
                    .on_click(on_view(view, move |this, _| {
                        this.page = p;
                        this.open_menu = None;
                    })
                    .pipe_click())
                    .child(icon(p.icon(), 16., if active { theme::accent() } else { theme::muted() }))
                    .child(lbl)
            }))
    }

    /// Rows for one monitor setting.
    fn feature_row(&self, f: &FeatureState, view: &Entity<Self>) -> AnyElement {
        let key = f.key;
        let disabled = f.blocked.is_some();
        let write: Callback<String> = {
            let view = view.clone();
            Rc::new(move |input, _, cx| view.update(cx, |this, cx| this.write(key, input, cx)))
        };
        let id = SharedString::from(key);
        let control: AnyElement = match f.kind {
            Kind::Continuous => {
                let write = write.clone();
                slider(id, f.current, f.max, disabled, Rc::new(move |v: u16, w: &mut Window, cx: &mut App| write(v.to_string(), w, cx)))
                    .into_any_element()
            }
            Kind::Toggle => {
                let next = if f.on { "off" } else { "on" };
                switch(id, f.on, disabled, move |w, cx| write(next.into(), w, cx)).into_any_element()
            }
            Kind::Enum => {
                let options: Vec<(String, String)> = f.choices.iter().map(|c| (c.name.clone(), c.label.clone())).collect();
                let short = options.len() <= 4 && options.iter().map(|(_, l)| l.len()).sum::<usize>() <= 28;
                if short {
                    segmented(key, &options, f.selected.as_deref(), disabled, write).into_any_element()
                } else {
                    let open = self.open_menu.as_ref() == Some(&id);
                    let toggle: Callback<bool> = {
                        let (view, id) = (view.clone(), id.clone());
                        Rc::new(move |open, _, cx| {
                            view.update(cx, |this, cx| {
                                this.open_menu = open.then(|| id.clone());
                                cx.notify();
                            })
                        })
                    };
                    dropdown(key, &options, f.selected.as_deref(), open, disabled, toggle, write).into_any_element()
                }
            }
            Kind::Action => div()
                .flex()
                .flex_wrap()
                .justify_end()
                .gap(px(6.))
                .children(f.choices.iter().map(|c| {
                    let (write, name) = (write.clone(), c.name.clone());
                    let variant = if f.force { Variant::Danger } else { Variant::Normal };
                    button(SharedString::from(format!("{key}-{}", c.name)), c.label.clone(), variant, disabled, move |w, cx| {
                        write(name.clone(), w, cx)
                    })
                }))
                .into_any_element(),
            Kind::Info => div().text_size(px(14.)).text_color(theme::subtle()).child(f.text.clone()).into_any_element(),
        };
        let hint = match &f.blocked {
            Some(reason) => Some((reason.clone(), theme::gold())),
            None => f.note.map(|n| (n.to_string(), theme::subtle())),
        };
        row(f.label, hint, control).into_any_element()
    }

    fn feature_page(&self, state: &DaemonState, page: Page, view: &Entity<Self>) -> Vec<AnyElement> {
        let mut features: Vec<&FeatureState> =
            state.active_features().iter().filter(|f| page_of(f) == page && !HIDDEN.contains(&f.key)).collect();
        // Picture mode decides what everything else can do, so it goes first.
        features.sort_by_key(|f| f.key != "mode");

        let mut sections: Vec<(&str, Vec<AnyElement>)> = Vec::new();
        for f in features {
            let title = section_of(f);
            let el = self.feature_row(f, view);
            match sections.iter_mut().find(|(t, _)| *t == title) {
                Some((_, rows)) => rows.push(el),
                None => sections.push((title, vec![el])),
            }
        }
        // The page heading already names a section with the same title.
        let mut cards: Vec<AnyElement> =
            sections.into_iter().map(|(title, rows)| card(if title == page.label(UiLanguage::En) { "" } else { title }, rows).into_any_element()).collect();

        if page == Page::Picture {
            let active = state.active;
            let comparing = state.comparing.get(&active).copied().unwrap_or(false);
            let same_model_count = state
                .monitors
                .get(active)
                .map_or(0, |cur| state.monitors.iter().filter(|m| m.model_name.eq_ignore_ascii_case(&cur.model_name)).count());
            let mode_sync = state.settings.mode_sync;
            let mut pic_rows = vec![
                row(
                    "Before / After Compare",
                    hint("Temporarily previews your pre-edit baseline settings or saves the current state as baseline."),
                    div()
                        .flex()
                        .gap(px(6.))
                        .child(button(
                            "compare-toggle",
                            if comparing { "Restore Edited" } else { "Preview Baseline" },
                            if comparing { Variant::Primary } else { Variant::Normal },
                            false,
                            on_daemon(&self.daemon, move |s, _| {
                                s.worker.send(WorkerCommand::CompareHold { index: active, active: !comparing });
                            }),
                        ))
                        .child(button(
                            "compare-commit",
                            "Apply Baseline",
                            Variant::Normal,
                            false,
                            on_daemon(&self.daemon, move |s, _| {
                                s.worker.send(WorkerCommand::CommitCompareBaseline { index: active });
                            }),
                        )),
                )
                .into_any_element(),
            ];
            if same_model_count > 1 {
                pic_rows.push(
                    row(
                        "Same-model Mode Sync",
                        hint("Replicates Picture/Color changes and Reset across connected monitors of the same model."),
                        switch("mode-sync", mode_sync, false, on_daemon(&self.daemon, move |s, cx| {
                            let next = !mode_sync;
                            s.worker.send(WorkerCommand::SetModeSync { enabled: next });
                            s.update_settings(|cfg| cfg.mode_sync = next, cx);
                        })),
                    )
                    .into_any_element(),
                );
            }
            if let Some(os_disp) = state.os_displays.iter().find(|od| {
                state.monitors.get(active).is_some_and(|m| {
                    od.id.split('#').next().unwrap_or(&od.id).eq_ignore_ascii_case(m.id.split('#').next().unwrap_or(&m.id))
                })
            }) {
                let hdr_en = os_disp.hdr_enabled;
                let auto_hdr = state.settings.auto_sync_hdr;
                pic_rows.push(
                    row(
                        "OS HDR",
                        hint(if os_disp.hdr_supported { "Toggles Windows/KDE HDR output for this display." } else { "OS reports HDR unsupported on this output." }),
                        switch("os-hdr", hdr_en, !os_disp.hdr_supported, on_daemon(&self.daemon, move |s, _| {
                            s.worker.send(WorkerCommand::SetOsHdr { index: active, enable: !hdr_en });
                        })),
                    )
                    .into_any_element(),
                );
                pic_rows.push(
                    row(
                        "Auto-Sync HDR UI state",
                        hint("Keeps SDR/HDR locks aligned with OS HDR changes."),
                        switch("auto-sync-hdr", auto_hdr, false, on_daemon(&self.daemon, move |s, cx| {
                            s.update_settings(|cfg| cfg.auto_sync_hdr = !auto_hdr, cx);
                        })),
                    )
                    .into_any_element(),
                );
            }
            cards.push(card("Sync & Compare", pic_rows).into_any_element());
        }

        if page == Page::OledCare {
            let target_on = state.settings.target_mode;
            let tm_hint = if cfg!(windows) {
                "Dims everything outside the active foreground window with a click-through black veil."
            } else {
                "Overlay dimmer requires Windows or an X11 compositor; Wayland compositors restrict global overlays."
            };
            cards.insert(
                0,
                card(
                    "Target Mode",
                    vec![row(
                        "OLED Target Mode",
                        hint(tm_hint),
                        switch("oled-target-mode", target_on, !cfg!(windows), on_daemon(&self.daemon, move |s, cx| {
                            let next = !target_on;
                            s.update_settings(|cfg| cfg.target_mode = next, cx);
                            s.sync_target_mode_overlay();
                        })),
                    )
                    .into_any_element()],
                )
                .into_any_element(),
            );
            if let Some(usage) = state.feature("usage-hours")
                && usage.blocked.is_none()
            {
                let hours = format!("{} hours", usage.text);
                let status_card = card(
                    "Panel Status",
                    vec![
                        row(
                            "Panel usage time",
                            hint("Reported directly by the monitor (VCP 0xC0)."),
                            div().text_size(px(14.)).font_weight(FontWeight::SEMIBOLD).text_color(theme::text()).child(hours),
                        )
                        .into_any_element(),
                    ],
                )
                .into_any_element();
                cards.insert(0, status_card);
            }
        }

        if page == Page::System {
            if let Some(osd) = state.feature("osd") {
                cards.push(self.osd_remote_card(osd, view));
            }
            cards.push(self.device_info_and_fw_card(state));
            cards.push(self.os_tweaks_card(state));
        }

        cards
    }

    fn osd_remote_card(&self, osd: &FeatureState, view: &Entity<Self>) -> AnyElement {
        let has = |name: &str| osd.choices.iter().any(|c| c.name == name);
        let key_btn = |id: &'static str, label: &'static str, cmd: &'static str, variant: Variant| {
            let view = view.clone();
            button(id, label, variant, !has(cmd), move |_, cx| {
                view.update(cx, |this, cx| this.write("osd", cmd.into(), cx))
            })
        };

        let dpad = div()
            .flex()
            .flex_col()
            .items_center()
            .gap(px(6.))
            .child(key_btn("osd-up", "Up", "up", Variant::Normal))
            .child(
                div()
                    .flex()
                    .items_center()
                    .gap(px(6.))
                    .child(key_btn("osd-left", "Left", "left", Variant::Normal))
                    .child(key_btn("osd-enter", "Enter", "enter", Variant::Primary))
                    .child(key_btn("osd-right", "Right", "right", Variant::Normal)),
            )
            .child(key_btn("osd-down", "Down", "down", Variant::Normal));

        let nav = div()
            .flex()
            .flex_wrap()
            .justify_end()
            .gap(px(6.))
            .child(key_btn("osd-show", "Menu", "show", Variant::Primary))
            .child(key_btn("osd-back", "Back", "back", Variant::Normal))
            .child(key_btn("osd-close", "Close", "close", Variant::Normal));

        let mut extras = div()
            .flex()
            .flex_wrap()
            .justify_end()
            .gap(px(6.))
            .child(key_btn("osd-input", "Input", "input", Variant::Normal))
            .child(key_btn("osd-quickfit", "QuickFit", "quickfit", Variant::Normal))
            .child(key_btn("osd-s1", "Shortcut 1", "shortcut1", Variant::Normal))
            .child(key_btn("osd-s2", "Shortcut 2", "shortcut2", Variant::Normal));
        if has("self-calibration") {
            extras = extras.child(key_btn("osd-cal", "Self Calibration", "self-calibration", Variant::Primary));
        }

        card(
            "On-Screen Menu Remote",
            vec![
                row("Menu", hint("Open or dismiss the monitor's own OSD menu."), nav).into_any_element(),
                row("Navigation", hint("Move through the OSD without reaching behind the monitor."), dpad).into_any_element(),
                row("Quick Keys", hint("Trigger monitor input, QuickFit, shortcut keys, or ProArt self-calibration."), extras).into_any_element(),
            ],
        )
        .into_any_element()
    }

    fn device_info_and_fw_card(&self, state: &DaemonState) -> AnyElement {
        let active = state.active;
        let info = state.monitors.get(active);
        let os_disp = info.and_then(|m| {
            let base = m.id.split('#').next().unwrap_or(&m.id);
            state.os_displays.iter().find(|d| d.id.split('#').next().unwrap_or(&d.id).eq_ignore_ascii_case(base))
        });
        let res_str = os_disp.map_or_else(|| "–".into(), |d| format!("{}×{} @ {}Hz ({}°)", d.width, d.height, d.refresh_hz, d.orientation_deg));
        let sn_str = info.and_then(|m| m.serial.clone()).unwrap_or_else(|| "–".into());
        let fw_check = state.fw_checks.get(&active);

        let mut rows = vec![
            row("Resolution & Refresh", hint(format!("Serial: {sn_str}")), div().text_size(px(13.)).text_color(theme::text()).child(res_str)).into_any_element(),
            row(
                "Identify Displays",
                hint("Shows monitor index overlays (1, 2, ...) on connected screens."),
                button("sys-identify", "Identify Monitors", Variant::Normal, state.os_displays.is_empty(), on_daemon(&self.daemon, |s, _| {
                    s.identify_monitors();
                })),
            )
            .into_any_element(),
            row(
                "Monitor Firmware Update",
                hint(match fw_check {
                    Some(r) if r.up_to_date => format!("Up to date ({})", r.current_fw_label.as_deref().unwrap_or("?")),
                    Some(r) => format!("Update available: MCM{}", r.latest_fw.unwrap_or(0)),
                    None => "Checks public ASUS CDN for newer scalar/MCU firmware.".into(),
                }),
                {
                    let mut box_el = div().flex().gap(px(6.)).child(button(
                        "fw-check",
                        "Check Update",
                        Variant::Primary,
                        info.is_none(),
                        on_daemon(&self.daemon, move |s, _| s.worker.send(WorkerCommand::CheckFirmware { index: active })),
                    ));
                    if let Some(url) = fw_check.and_then(|r| r.download_url.clone()) {
                        let worker = state.worker.clone();
                        box_el = box_el.child(button("fw-dl", "Download ZIP…", Variant::Normal, false, move |_, cx| {
                            let dir = std::env::home_dir().unwrap_or_default();
                            let rx = cx.prompt_for_paths(PathPromptOptions { files: false, directories: true, multiple: false, prompt: None });
                            let (w, u) = (worker.clone(), url.clone());
                            let _ = dir;
                            cx.spawn(async move |_| {
                                if let Ok(Ok(Some(paths))) = rx.await
                                    && let Some(dest_dir) = paths.into_iter().next()
                                {
                                    w.send(WorkerCommand::DownloadFirmware { url: u, dest_dir });
                                }
                            })
                            .detach();
                        }));
                    }
                    box_el
                },
            )
            .into_any_element(),
        ];
        let _ = &mut rows;
        card("Device Info & Firmware", rows).into_any_element()
    }

    fn os_tweaks_card(&self, state: &DaemonState) -> AnyElement {
        let active = state.active;
        let auto_rot = state.settings.auto_rotate;
        let cur_deg = state
            .monitors
            .get(active)
            .and_then(|m| {
                let base = m.id.split('#').next().unwrap_or(&m.id);
                state.os_displays.iter().find(|d| d.id.split('#').next().unwrap_or(&d.id).eq_ignore_ascii_case(base))
            })
            .map(|d| d.orientation_deg.to_string());
        let rot_opts: Vec<(String, String)> = [("0", "0°"), ("90", "90°"), ("180", "180°"), ("270", "270°")]
            .into_iter()
            .map(|(v, l)| (v.into(), l.into()))
            .collect();
        let d_rot = self.daemon.clone();

        let mut rows = vec![
            row(
                "Display Orientation",
                hint("Manually rotate the active monitor via OS display settings."),
                segmented(
                    "os-rotate",
                    &rot_opts,
                    cur_deg.as_deref(),
                    state.monitors.is_empty(),
                    Rc::new(move |v: String, _, cx| {
                        if let Ok(deg) = v.parse::<u16>() {
                            d_rot.update(cx, |s, _| s.worker.send(WorkerCommand::RotateDisplay { index: active, degrees: deg }));
                        }
                    }),
                ),
            )
            .into_any_element(),
            row(
                "Auto-Rotate (Pivot VCP 0xAA)",
                hint("Automatically rotates when pivoting supported ProArt/ZenScreen monitors."),
                switch("sys-auto-rotate", auto_rot, false, on_daemon(&self.daemon, move |s, cx| {
                    let next = !auto_rot;
                    s.worker.send(WorkerCommand::SetAutoRotate { enabled: next });
                    s.update_settings(|cfg| cfg.auto_rotate = next, cx);
                })),
            )
            .into_any_element(),
        ];

        #[cfg(windows)]
        {
            let tb = state.taskbar_autohide.unwrap_or(false);
            rows.push(
                row(
                    "Windows Taskbar Auto-Hide",
                    hint("Reduces static taskbar burn-in risk on OLED monitors."),
                    switch("os-taskbar-hide", tb, false, on_daemon(&self.daemon, move |s, _| {
                        s.worker.send(WorkerCommand::SetTaskbarAutoHide { enable: !tb });
                    })),
                )
                .into_any_element(),
            );
        }

        let sys_light = state.os_themes.system_light;
        let app_light = state.os_themes.app_light;
        rows.push(
            row(
                "OS Light / Dark Theme",
                hint("Toggles Windows Personalize or GNOME/KDE dark mode."),
                div()
                    .flex()
                    .gap(px(8.))
                    .child(button(
                        "os-sys-theme",
                        if sys_light { "System: Light" } else { "System: Dark" },
                        Variant::Normal,
                        false,
                        on_daemon(&self.daemon, move |s, _| {
                            s.worker.send(WorkerCommand::SetOsThemes { system_light: !sys_light, app_light });
                        }),
                    ))
                    .child(button(
                        "os-app-theme",
                        if app_light { "Apps: Light" } else { "Apps: Dark" },
                        Variant::Normal,
                        false,
                        on_daemon(&self.daemon, move |s, _| {
                            s.worker.send(WorkerCommand::SetOsThemes { system_light: sys_light, app_light: !app_light });
                        }),
                    ))
                    .child(button(
                        "os-refresh",
                        "Refresh",
                        Variant::Normal,
                        false,
                        on_daemon(&self.daemon, |s, _| {
                            s.worker.send(WorkerCommand::RefreshOsInfo);
                        }),
                    )),
            )
            .into_any_element(),
        );

        card("OS Integration & Rotation", rows).into_any_element()
    }

    fn profiles_page(&self, state: &DaemonState, view: &Entity<Self>, window: &Window) -> Vec<AnyElement> {
        let no_monitor = state.monitors.is_empty();
        let save = div()
            .flex()
            .items_center()
            .gap(px(8.))
            .px(px(16.))
            .py(px(12.))
            .child(self.profile_name.render("profile-name", window, {
                let view = view.clone();
                move |ev: &KeyDownEvent, _, cx| {
                    view.update(cx, |this, cx| {
                        if this.profile_name.key(ev, cx) {
                            this.save_profile(cx);
                        }
                        cx.notify();
                    })
                }
            }))
            .child(button("save-profile", "Save current settings", Variant::Primary, no_monitor, on_view(view, |this, cx| this.save_profile(cx))));

        let export_dwc = self.export_dwc;
        let mut rows = vec![save.into_any_element()];
        for (i, p) in state.profiles.iter().enumerate() {
            let (apply, export, delete) = (p.name.clone(), p.name.clone(), p.name.clone());
            let worker = state.worker.clone();
            let actions = div()
                .flex()
                .gap(px(6.))
                .child(button(("apply", i), "Apply", Variant::Primary, no_monitor, on_daemon(&self.daemon, move |s, _| {
                    s.worker.send(WorkerCommand::ApplyProfile { index: s.active, name: apply.clone() })
                })))
                .child(button(("export", i), "Export…", Variant::Normal, false, move |_, cx| {
                    let file = format!("{}.json", asusdisplay::profiles::sanitize_profile_name(&export));
                    let dir = std::env::home_dir().unwrap_or_default();
                    let rx = cx.prompt_for_new_path(&dir, Some(&file));
                    let (worker, name) = (worker.clone(), export.clone());
                    cx.spawn(async move |_| {
                        if let Ok(Ok(Some(path))) = rx.await {
                            worker.send(WorkerCommand::ExportProfile { name, path, dwc_format: export_dwc });
                        }
                    })
                    .detach();
                }))
                .child(button(("delete", i), "Delete", Variant::Danger, false, on_daemon(&self.daemon, move |s, _| {
                    s.worker.send(WorkerCommand::DeleteProfile { name: delete.clone() })
                })));
            rows.push(row(p.name.clone(), hint(format!("Saved from {}", p.model)), actions).into_any_element());
        }
        let worker = state.worker.clone();
        rows.push(
            row(
                "Export in DisplayWidget Center format",
                hint("Exports `{ModelName, ProductLine, vcp}` JSON compatible with official ASUS DWC 1.4.1.0."),
                switch("export-dwc-fmt", export_dwc, false, on_view(view, |this, _| this.export_dwc = !this.export_dwc)),
            )
            .into_any_element(),
        );
        rows.push(
            row(
                "Import a profile",
                hint("Load an AsusDisplay or official DisplayWidget Center .json export"),
                button("import", "Import…", Variant::Normal, false, move |_, cx| {
                    let rx = cx.prompt_for_paths(PathPromptOptions { files: true, directories: false, multiple: false, prompt: None });
                    let worker = worker.clone();
                    cx.spawn(async move |_| {
                        if let Ok(Ok(Some(paths))) = rx.await
                            && let Some(path) = paths.into_iter().next()
                        {
                            worker.send(WorkerCommand::ImportProfile { path });
                        }
                    })
                    .detach();
                }),
            )
            .into_any_element(),
        );

        let mut cards = vec![card("Saved Profiles", rows).into_any_element()];
        cards.push(card("Day / Night Schedule", self.schedule_rows(state, view, window)).into_any_element());
        let mode = state.feature("mode");
        if mode.is_some() || !state.profiles.is_empty() {
            cards.push(card("Automatic Picture Mode", self.appsync_rows(state, mode, view, window)).into_any_element());
        }
        cards
    }

    fn schedule_rows(&self, state: &DaemonState, view: &Entity<Self>, window: &Window) -> Vec<AnyElement> {
        let cfg = &state.schedule;
        let menu = |id: &'static str| -> (bool, Callback<bool>) {
            let view = view.clone();
            let open = self.open_menu.as_deref() == Some(id);
            (
                open,
                Rc::new(move |open, _, cx| {
                    view.update(cx, |this, cx| {
                        this.open_menu = open.then(|| id.into());
                        cx.notify();
                    })
                }),
            )
        };

        let enabled = cfg.enabled;
        let mut rows = vec![row(
            "Run brightness & profile schedule",
            hint(match &state.schedule_active {
                Some(active) => format!("Active: {active}"),
                None => "Automatically change brightness or apply a profile at set times of day.".into(),
            }),
            switch("schedule-on", enabled, false, on_daemon(&self.daemon, move |s, cx| s.save_schedule(|c| c.enabled = !enabled, cx))),
        )
        .into_any_element()];

        if state.monitors.len() > 1 {
            let mut monitor_opts = vec![("all".to_string(), "All monitors".to_string())];
            for m in &state.monitors {
                if !monitor_opts.iter().any(|(v, _)| v.eq_ignore_ascii_case(&m.model_name)) {
                    monitor_opts.push((m.model_name.clone(), m.model_name.clone()));
                }
            }
            let current = cfg.target_monitor.as_deref().unwrap_or("all");
            let (open, toggle) = menu("schedule-monitor");
            let d = self.daemon.clone();
            rows.push(
                row(
                    "Apply to",
                    None,
                    dropdown(
                        "schedule-monitor",
                        &monitor_opts,
                        Some(current),
                        open,
                        false,
                        toggle,
                        Rc::new(move |v: String, _, cx| {
                            d.update(cx, |s, cx| {
                                s.save_schedule(
                                    |c| c.target_monitor = if v == "all" { None } else { Some(v.clone()) },
                                    cx,
                                )
                            })
                        }),
                    ),
                )
                .into_any_element(),
            );
        }

        for (i, entry) in cfg.entries.iter().enumerate() {
            let target = entry
                .target_profile
                .as_ref()
                .map(|p| format!("Profile: {p}"))
                .or_else(|| entry.target_brightness.map(|b| format!("Brightness {b}%")))
                .unwrap_or_else(|| entry.name.clone());
            let entry_on = entry.enabled;
            let controls = div()
                .flex()
                .items_center()
                .gap(px(10.))
                .child(switch(("sched-on", i), entry_on, false, on_daemon(&self.daemon, move |s, cx| {
                    s.save_schedule(|c| c.entries.get_mut(i).into_iter().for_each(|e| e.enabled = !entry_on), cx)
                })))
                .child(button(("sched-del", i), "Remove", Variant::Danger, false, on_daemon(&self.daemon, move |s, cx| {
                    s.save_schedule(|c| { if i < c.entries.len() { c.entries.remove(i); } }, cx)
                })));
            rows.push(row(entry.time_label(), hint(target), controls).into_any_element());
        }

        let mut targets: Vec<(String, String)> = [100u16, 80, 60, 40, 25, 10]
            .into_iter()
            .map(|b| (format!("bright:{b}"), format!("Brightness {b}%")))
            .collect();
        for p in &state.profiles {
            targets.push((format!("profile:{}", p.name), format!("Profile: {}", p.name)));
        }

        let (open, toggle) = menu("schedule-new-target");
        let pick_target: Callback<String> = {
            let view = view.clone();
            Rc::new(move |v, _, cx| {
                view.update(cx, |this, cx| {
                    this.schedule_target = Some(v);
                    cx.notify();
                })
            })
        };
        rows.push(
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .px(px(16.))
                .py(px(12.))
                .child(self.schedule_time.render("schedule-time", window, {
                    let view = view.clone();
                    move |ev: &KeyDownEvent, _, cx| {
                        view.update(cx, |this, cx| {
                            if this.schedule_time.key(ev, cx) {
                                this.add_schedule_entry(cx);
                            }
                            cx.notify();
                        })
                    }
                }))
                .child(dropdown("schedule-new-target", &targets, self.schedule_target.as_deref(), open, false, toggle, pick_target))
                .child(button("schedule-add", "Add", Variant::Primary, false, on_view(view, |this, cx| this.add_schedule_entry(cx))))
                .into_any_element(),
        );
        rows
    }

    fn appsync_rows(&self, state: &DaemonState, mode: Option<&FeatureState>, view: &Entity<Self>, window: &Window) -> Vec<AnyElement> {
        let cfg = &state.appsync;
        let modes: Vec<(String, String)> = mode
            .map(|m| m.choices.iter().map(|c| (c.raw.to_string(), c.label.clone())).collect())
            .unwrap_or_default();
        let mut rule_targets: Vec<(String, String)> = modes
            .iter()
            .map(|(v, l)| (format!("mode:{v}"), l.clone()))
            .collect();
        for p in &state.profiles {
            rule_targets.push((format!("profile:{}", p.name), format!("Profile: {}", p.name)));
        }
        let mode_label = |raw: u16| modes.iter().find(|(v, _)| *v == raw.to_string()).map_or("Unknown mode", |(_, l)| l.as_str()).to_string();
        let menu = |id: &'static str| -> (bool, Callback<bool>) {
            let view = view.clone();
            let open = self.open_menu.as_deref() == Some(id);
            (
                open,
                Rc::new(move |open, _, cx| {
                    view.update(cx, |this, cx| {
                        this.open_menu = open.then(|| id.into());
                        cx.notify();
                    })
                }),
            )
        };

        let enabled = cfg.enabled;
        let mut rows = vec![row(
            "Switch picture mode for apps",
            hint(match &state.appsync_match {
                Some(rule) => format!("Now using the mode for {rule}"),
                None => "When an app below is running, the monitor switches to its mode or profile.".into(),
            }),
            switch("appsync-on", enabled, false, on_daemon(&self.daemon, move |s, cx| s.save_appsync(|c| c.enabled = !enabled, cx))),
        )
        .into_any_element()];

        if state.monitors.len() > 1 {
            let mut monitor_opts = vec![
                ("active".to_string(), "Active monitor".to_string()),
                ("all".to_string(), "All monitors".to_string()),
            ];
            for m in &state.monitors {
                if !monitor_opts.iter().any(|(v, _)| v.eq_ignore_ascii_case(&m.model_name)) {
                    monitor_opts.push((m.model_name.clone(), m.model_name.clone()));
                }
            }
            let current_target = cfg.target_monitor.as_deref().unwrap_or("active");
            let (open, toggle) = menu("appsync-monitor");
            let d = self.daemon.clone();
            rows.push(
                row(
                    "Apply to",
                    None,
                    dropdown(
                        "appsync-monitor",
                        &monitor_opts,
                        Some(current_target),
                        open,
                        false,
                        toggle,
                        Rc::new(move |v: String, _, cx| {
                            d.update(cx, |s, cx| {
                                s.save_appsync(
                                    |c| c.target_monitor = if v == "active" { None } else { Some(v.clone()) },
                                    cx,
                                )
                            })
                        }),
                    ),
                )
                .into_any_element(),
            );
        }

        if !modes.is_empty() {
            let mut fallback = vec![("none".to_string(), "Leave it".to_string())];
            fallback.extend(modes.iter().cloned());
            let (open, toggle) = menu("appsync-fallback");
            let d = self.daemon.clone();
            rows.push(
                row(
                    "When none of them is running",
                    None,
                    dropdown(
                        "appsync-fallback",
                        &fallback,
                        Some(cfg.default_mode.map_or_else(|| "none".to_string(), |m| m.to_string()).as_str()),
                        open,
                        false,
                        toggle,
                        Rc::new(move |v: String, _, cx| d.update(cx, |s, cx| s.save_appsync(|c| c.default_mode = v.parse().ok(), cx))),
                    ),
                )
                .into_any_element(),
            );
        }

        for (i, rule) in cfg.rules.iter().enumerate() {
            let target = rule.target_profile.clone().map_or_else(|| rule.target_mode.map(mode_label).unwrap_or_default(), |p| format!("Profile {p}"));
            let mon_tag = rule.monitor.as_deref().map_or_else(String::new, |m| format!(" [{m}]"));
            let rule_on = rule.enabled;
            let controls = div()
                .flex()
                .items_center()
                .gap(px(10.))
                .child(switch(("rule-on", i), rule_on, false, on_daemon(&self.daemon, move |s, cx| {
                    s.save_appsync(|c| c.rules.get_mut(i).into_iter().for_each(|r| r.enabled = !rule_on), cx)
                })))
                .child(button(("rule-del", i), "Remove", Variant::Danger, false, on_daemon(&self.daemon, move |s, cx| {
                    s.save_appsync(|c| { if i < c.rules.len() { c.rules.remove(i); } }, cx)
                })));
            rows.push(row(rule.name.clone(), hint(format!("{}{mon_tag} → {target}", rule.process_match)), controls).into_any_element());
        }

        let only_on_mon = cfg.only_when_on_monitor;
        rows.push(
            row(
                "Only trigger on active monitor",
                hint("Requires foreground app window to live on that monitor."),
                switch("appsync-on-mon", only_on_mon, false, on_daemon(&self.daemon, move |s, cx| {
                    s.save_appsync(|c| c.only_when_on_monitor = !only_on_mon, cx)
                })),
            )
            .into_any_element(),
        );

        if !state.installed_apps.is_empty() {
            let app_opts: Vec<(String, String)> = state
                .installed_apps
                .iter()
                .take(80)
                .map(|a| (a.process_match.clone(), format!("{} ({})", a.name, a.process_match)))
                .collect();
            let (open, toggle) = menu("appsync-pick-app");
            let view_app = view.clone();
            rows.push(
                row(
                    "Pick installed app",
                    hint("Select an installed/running app to prefill the rule below."),
                    dropdown(
                        "appsync-pick-app",
                        &app_opts,
                        None,
                        open,
                        false,
                        toggle,
                        Rc::new(move |v: String, _, cx| {
                            view_app.update(cx, |this, cx| {
                                this.rule_process.value = v;
                                cx.notify();
                            });
                        }),
                    ),
                )
                .into_any_element(),
            );
        }

        let (open, toggle) = menu("appsync-new-mode");
        let pick_mode: Callback<String> = {
            let view = view.clone();
            Rc::new(move |v, _, cx| view.update(cx, |this, cx| {
                this.rule_mode = Some(v);
                cx.notify();
            }))
        };
        rows.push(
            div()
                .flex()
                .items_center()
                .gap(px(8.))
                .px(px(16.))
                .py(px(12.))
                .child(self.rule_process.render("rule-process", window, {
                    let view = view.clone();
                    move |ev: &KeyDownEvent, _, cx| {
                        view.update(cx, |this, cx| {
                            if this.rule_process.key(ev, cx) {
                                this.add_rule(cx);
                            }
                            cx.notify();
                        })
                    }
                }))
                .child(dropdown("appsync-new-mode", &rule_targets, self.rule_mode.as_deref(), open, false, toggle, pick_mode))
                .child(button("rule-add", "Add", Variant::Primary, false, on_view(view, |this, cx| this.add_rule(cx))))
                .into_any_element(),
        );
        rows
    }

    fn settings_page(&self, state: &DaemonState, view: &Entity<Self>) -> Vec<AnyElement> {
        let autostart = state.autostart;
        let sync_brightness = state.settings.sync_brightness;
        let mut general = vec![
            row(
                "Launch at login",
                hint("Starts AsusDisplay in the system tray when you sign in."),
                switch("autostart", autostart, false, on_daemon(&self.daemon, move |s, cx| s.set_autostart(!autostart, cx))),
            )
            .into_any_element(),
            row(
                "Sync brightness across monitors",
                hint("Adjusts all monitors together while keeping each monitor's brightness offset."),
                switch("sync-brightness", sync_brightness, false, on_daemon(&self.daemon, move |s, cx| {
                    s.update_settings(|cfg| cfg.sync_brightness = !sync_brightness, cx);
                })),
            )
            .into_any_element(),
        ];

        let theme_opts: Vec<(String, String)> = AppTheme::ALL.iter().map(|t| (t.id().into(), t.label().into())).collect();
        let d_theme = self.daemon.clone();
        general.push(
            row(
                "App Theme",
                hint("Auto matches ROG, ProArt, or Standard to the active monitor."),
                segmented(
                    "app-theme",
                    &theme_opts,
                    Some(state.settings.theme.id()),
                    false,
                    Rc::new(move |v: String, _, cx| {
                        let t = AppTheme::parse(&v);
                        d_theme.update(cx, |s, cx| {
                            s.update_settings(|cfg| cfg.theme = t, cx);
                            s.sync_theme();
                        });
                    }),
                ),
            )
            .into_any_element(),
        );

        let lang_opts: Vec<(String, String)> = UiLanguage::ALL.iter().map(|l| (l.id().into(), l.label().into())).collect();
        let lang_id: SharedString = "ui-lang-menu".into();
        let lang_open = self.open_menu.as_ref() == Some(&lang_id);
        let lang_toggle: Callback<bool> = {
            let (view, lang_id) = (view.clone(), lang_id.clone());
            Rc::new(move |open, _, cx| {
                view.update(cx, |this, cx| {
                    this.open_menu = open.then(|| lang_id.clone());
                    cx.notify();
                });
            })
        };
        let d_lang = self.daemon.clone();
        general.push(
            row(
                "Language",
                hint("UI display language (can optionally sync with monitor OSD 0xCC)."),
                dropdown(
                    "ui-lang-menu",
                    &lang_opts,
                    Some(state.settings.ui_language.id()),
                    lang_open,
                    false,
                    lang_toggle,
                    Rc::new(move |v: String, _, cx| {
                        let lang = UiLanguage::parse(&v);
                        d_lang.update(cx, |s, cx| {
                            s.update_settings(|cfg| cfg.ui_language = lang, cx);
                            if s.settings.sync_osd_language {
                                s.write("language", lang.osd_choice_name().into(), false, cx);
                            }
                        });
                    }),
                ),
            )
            .into_any_element(),
        );

        let sync_osd = state.settings.sync_osd_language;
        general.push(
            row(
                "Sync Monitor OSD Language (0xCC)",
                hint("Updates monitor OSD language when changing app language."),
                switch("sync-osd-lang", sync_osd, false, on_daemon(&self.daemon, move |s, cx| {
                    let next = !sync_osd;
                    s.update_settings(|cfg| cfg.sync_osd_language = next, cx);
                })),
            )
            .into_any_element(),
        );

        let idle_opts: Vec<(String, String)> = [("0", "Off"), ("5", "5m"), ("10", "10m"), ("15", "15m"), ("30", "30m")]
            .into_iter()
            .map(|(v, l)| (v.to_string(), l.to_string()))
            .collect();
        let current_idle = state.settings.idle_dim_minutes.to_string();
        let idle_level = state.settings.idle_dim_level;
        let idle_mins = state.settings.idle_dim_minutes;
        let d_idle = self.daemon.clone();
        let d_idle_lvl = self.daemon.clone();
        general.push(
            row(
                "Idle dimming (OLED)",
                hint("Dims screens when away without triggering display sleep, then restores on input."),
                segmented(
                    "idle-dim",
                    &idle_opts,
                    Some(current_idle.as_str()),
                    false,
                    Rc::new(move |v: String, _, cx| {
                        if let Ok(minutes) = v.parse::<u16>() {
                            d_idle.update(cx, |s, cx| {
                                s.update_settings(|cfg| cfg.idle_dim_minutes = minutes, cx);
                                s.worker.send(WorkerCommand::SetIdleDim { minutes, level: idle_level });
                            });
                        }
                    }),
                ),
            )
            .into_any_element(),
        );
        general.push(
            row(
                format!("Idle dim target brightness ({idle_level}%)"),
                None,
                slider("idle-dim-level", idle_level, 50, false, Rc::new(move |v: u16, _, cx| {
                    d_idle_lvl.update(cx, |s, cx| {
                        s.update_settings(|cfg| cfg.idle_dim_level = v, cx);
                        s.worker.send(WorkerCommand::SetIdleDim { minutes: idle_mins, level: v });
                    });
                })),
            )
            .into_any_element(),
        );

        let poll_opts: Vec<(String, String)> = [("1000", "1s"), ("2000", "2s"), ("3000", "3s"), ("5000", "5s")]
            .into_iter()
            .map(|(v, l)| (v.to_string(), l.to_string()))
            .collect();
        let cur_poll = state.settings.appsync_poll_ms.to_string();
        let d_poll = self.daemon.clone();
        general.push(
            row(
                "AppSync poll interval",
                hint("How often active windows are checked for AppSync rules."),
                segmented(
                    "appsync-poll-ms",
                    &poll_opts,
                    Some(cur_poll.as_str()),
                    false,
                    Rc::new(move |v: String, _, cx| {
                        if let Ok(ms) = v.parse::<u64>() {
                            d_poll.update(cx, |s, cx| {
                                s.update_settings(|cfg| cfg.appsync_poll_ms = ms, cx);
                                s.worker.send(WorkerCommand::SetAppSyncPollMs { poll_ms: ms });
                            });
                        }
                    }),
                ),
            )
            .into_any_element(),
        );

        #[cfg(windows)]
        {
            let hotkeys_on = state.settings.hotkeys_enabled;
            general.push(
                row(
                    "Global keyboard shortcuts",
                    hint("Ctrl+Alt+Up/Down brightness, C crosshair, F FPS counter, K cycle input."),
                    switch("hotkeys", hotkeys_on, false, on_daemon(&self.daemon, move |s, cx| {
                        let next = !hotkeys_on;
                        s.hotkeys.set_enabled(next);
                        s.update_settings(|cfg| cfg.hotkeys_enabled = next, cx);
                    })),
                )
                .into_any_element(),
            );
        }

        #[cfg(target_os = "linux")]
        {
            let on = state.settings.auto_rotate;
            general.push(
                row(
                    "Auto-rotate",
                    hint("Rotates the desktop when you pivot the monitor (needs xrandr, kscreen-doctor or hyprctl)."),
                    switch("auto-rotate", on, false, on_daemon(&self.daemon, move |s, cx| {
                        let next = !on;
                        s.worker.send(WorkerCommand::SetAutoRotate { enabled: next });
                        s.update_settings(|cfg| cfg.auto_rotate = next, cx);
                    })),
                )
                .into_any_element(),
            );
        }

        let timings: Vec<(String, String)> = [("1.0", "1×"), ("1.5", "1.5×"), ("2.0", "2×"), ("3.0", "3×")]
            .into_iter()
            .map(|(v, l)| (v.to_string(), l.to_string()))
            .collect();
        let current_timing = format!("{:.1}", state.settings.sleep_multiplier);
        let d = self.daemon.clone();
        general.push(
            row(
                "DDC/CI timing",
                hint("Raise this if your monitor occasionally drops reads or writes."),
                segmented(
                    "sleep-mult",
                    &timings,
                    Some(current_timing.as_str()),
                    false,
                    Rc::new(move |v: String, _, cx| {
                        if let Ok(mult) = v.parse::<f64>() {
                            d.update(cx, |s, cx| {
                                s.update_settings(|cfg| cfg.sleep_multiplier = mult, cx);
                                s.worker.send(WorkerCommand::SetSleepMultiplier { multiplier: mult });
                            });
                        }
                    }),
                ),
            )
            .into_any_element(),
        );

        let d_quit = self.daemon.clone();
        let worker = state.worker.clone();
        general.push(
            row(
                "Quit AsusDisplay",
                hint("Closing the window keeps it running in the tray. This stops it."),
                button("quit", "Quit", Variant::Normal, false, move |_, cx| {
                    d_quit.update(cx, |s, _| s.stop_background_managers());
                    worker.send(WorkerCommand::Shutdown);
                    crate::ipc::cleanup_ipc_file();
                    cx.quit();
                }),
            )
            .into_any_element(),
        );

        let auto_updates = state.settings.auto_check_updates;
        let applying = state.update_applying.is_some();
        let update_hint = if let Some(status) = &state.update_applying {
            status.clone()
        } else if state.update_checking {
            "Checking…".to_string()
        } else {
            match &state.update_info {
                Some(info) if info.update_available => {
                    format!("v{} available ({})", info.latest_version.trim_start_matches('v'), info.install_kind.label())
                }
                Some(info) => format!("Up to date (v{})", info.current_version.trim_start_matches('v')),
                None => format!("Current version v{}", env!("CARGO_PKG_VERSION")),
            }
        };
        let mut update_actions = div().flex().flex_shrink_0().items_center().gap(px(6.)).child(button(
            "update-check-now",
            "Check now",
            Variant::Normal,
            state.update_checking || applying,
            on_daemon(&self.daemon, |s, cx| s.start_update_check(cx)),
        ));
        if let Some(info) = state.update_info.as_ref().filter(|u| u.update_available) {
            if info.install_kind.can_self_update() && info.asset_url.is_some() {
                let info_clone = info.clone();
                update_actions = update_actions.child(button(
                    "update-settings-apply",
                    format!("Update to {}", info.tag),
                    Variant::Primary,
                    applying,
                    on_daemon(&self.daemon, move |s, cx| s.start_update_apply(info_clone.clone(), cx)),
                ));
            } else {
                let url = info.release_url.clone();
                update_actions = update_actions.child(button(
                    "update-settings-open",
                    "Open release",
                    Variant::Primary,
                    false,
                    move |_, cx| cx.open_url(&url),
                ));
            }
        }

        let help = vec![
            row(
                "Support report",
                hint("Copies this monitor's details so you can paste them into a bug report."),
                button("report", "Copy report", Variant::Normal, state.monitors.is_empty(), on_daemon(&self.daemon, |s, _| {
                    s.worker.send(WorkerCommand::GenerateReport { index: s.active })
                })),
            )
            .into_any_element(),
            row(
                "Check for updates automatically",
                hint("Checks GitHub Releases in the background on startup and every 6 hours."),
                switch("auto-check-updates", auto_updates, false, on_daemon(&self.daemon, move |s, cx| {
                    let next = !auto_updates;
                    s.worker.send(WorkerCommand::SetAutoCheckUpdates { enabled: next });
                    s.update_settings(|cfg| cfg.auto_check_updates = next, cx);
                })),
            )
            .into_any_element(),
            row("App updates", hint(update_hint), update_actions).into_any_element(),
            row(
                format!("AsusDisplay {}", env!("CARGO_PKG_VERSION")),
                hint("Free and open source. A star on GitHub helps other people find it."),
                button("github", "Open GitHub", Variant::Primary, false, |_, cx| cx.open_url(REPO_URL)),
            )
            .into_any_element(),
        ];
        vec![card("General", general).into_any_element(), card("Help", help).into_any_element()]
    }

    /// Shown instead of a settings page while there is nothing to show yet.
    fn placeholder(&self, state: &DaemonState) -> Option<AnyElement> {
        let rescan = || button("placeholder-rescan", "Rescan", Variant::Primary, false, on_daemon(&self.daemon, |s, cx| s.discover(cx)));
        let message = |title: String, body: &str| {
            div()
                .flex()
                .flex_col()
                .gap(px(6.))
                .p(px(24.))
                .rounded(px(10.))
                .bg(theme::surface())
                .border_1()
                .border_color(theme::border())
                .child(div().text_size(px(15.)).child(title))
                .child(div().text_size(px(13.)).text_color(theme::subtle()).child(body.to_string()))
        };
        if state.monitors.is_empty() {
            let el = if state.scanning {
                message("Looking for monitors…".into(), "This takes a few seconds.")
            } else {
                let body = state.discovery_hint.as_deref().unwrap_or(
                    "Make sure DDC/CI is turned on in your monitor's menu (usually under System Setup), then rescan.",
                );
                message("No monitors found".into(), body)
                    .child(div().pt(px(8.)).child(rescan()))
            };
            return Some(el.into_any_element());
        }
        if state.failed.contains(&state.active) {
            let model = &state.monitors[state.active].model_name;
            let body = state.discovery_hint.as_deref().unwrap_or(
                "It stopped answering, which can happen after a graphics driver restart or a cable change. Check that DDC/CI is on in the monitor's menu, then rescan.",
            );
            let el = message(format!("Can't reach {model}"), body)
                .child(div().pt(px(8.)).child(rescan()));
            return Some(el.into_any_element());
        }
        if !state.features.contains_key(&state.active) {
            let model = &state.monitors[state.active].model_name;
            return Some(message(format!("Reading settings from {model}…"), "This takes a few seconds the first time.").into_any_element());
        }
        None
    }

    fn update_banner(&self, state: &DaemonState) -> Option<impl IntoElement> {
        let info = state.update_info.as_ref().filter(|u| u.update_available)?;
        if state.update_dismissed.as_deref() == Some(info.tag.as_str()) {
            return None;
        }
        let applying = state.update_applying.is_some();
        let title = match &state.update_applying {
            Some(status) => status.clone(),
            None => format!(
                "Update available: {} (current v{})",
                info.tag,
                info.current_version.trim_start_matches('v')
            ),
        };
        let subtitle = format!("{} installation", info.install_kind.label());

        let primary_btn = if info.install_kind.can_self_update() && info.asset_url.is_some() {
            let info_clone = info.clone();
            button(
                "update-banner-apply",
                "Update now",
                Variant::Primary,
                applying,
                on_daemon(&self.daemon, move |s, cx| s.start_update_apply(info_clone.clone(), cx)),
            )
            .into_any_element()
        } else {
            let url = info.release_url.clone();
            button("update-banner-dl", "Download", Variant::Primary, false, move |_, cx| cx.open_url(&url))
                .into_any_element()
        };

        let notes_url = info.release_url.clone();
        let dismiss_tag = info.tag.clone();
        let actions = div()
            .flex()
            .flex_shrink_0()
            .items_center()
            .gap(px(6.))
            .child(primary_btn)
            .child(button("update-banner-notes", "Notes", Variant::Normal, false, move |_, cx| {
                cx.open_url(&notes_url);
            }))
            .child(button(
                "update-banner-dismiss",
                "Dismiss",
                Variant::Normal,
                applying,
                on_daemon(&self.daemon, move |s, cx| {
                    s.update_dismissed = Some(dismiss_tag.clone());
                    cx.notify();
                }),
            ));

        Some(
            div()
                .flex()
                .items_center()
                .justify_between()
                .gap(px(16.))
                .px(px(16.))
                .py(px(12.))
                .rounded(px(10.))
                .bg(theme::surface())
                .border_1()
                .border_color(theme::accent())
                .child(
                    div()
                        .flex_1()
                        .min_w(px(140.))
                        .flex()
                        .items_center()
                        .gap(px(10.))
                        .child(div().size(px(8.)).flex_shrink_0().rounded_full().bg(theme::accent()))
                        .child(
                            div()
                                .flex_1()
                                .flex()
                                .flex_col()
                                .gap(px(2.))
                                .child(
                                    div()
                                        .text_size(px(14.))
                                        .font_weight(FontWeight::SEMIBOLD)
                                        .text_color(theme::text())
                                        .child(title),
                                )
                                .child(div().text_size(px(12.5)).text_color(theme::subtle()).child(subtitle)),
                        ),
                )
                .child(actions),
        )
    }

    fn toast(state: &DaemonState) -> Option<impl IntoElement> {
        let (message, is_error) = state.status.clone()?;
        Some(
            div()
                .absolute()
                .bottom(px(16.))
                .right(px(16.))
                .max_w(px(440.))
                .px(px(14.))
                .py(px(10.))
                .rounded(px(8.))
                .bg(theme::overlay())
                .border_1()
                .border_color(if is_error { theme::love() } else { theme::border() })
                .shadow_lg()
                .flex()
                .items_center()
                .gap(px(10.))
                .text_size(px(13.))
                .child(div().size(px(8.)).flex_shrink_0().rounded_full().bg(if is_error { theme::love() } else { theme::foam() }))
                .child(message),
        )
    }

    fn confirm_dialog(&self, view: &Entity<Self>) -> Option<impl IntoElement> {
        let c = self.confirm.as_ref()?;
        let (key, input) = (c.key, c.input.clone());
        Some(
            div()
                .id("confirm")
                .absolute()
                .top_0()
                .left_0()
                .size_full()
                .occlude()
                .bg(theme::backdrop())
                .flex()
                .items_center()
                .justify_center()
                .child(
                    div()
                        .w(px(420.))
                        .p(px(20.))
                        .rounded(px(12.))
                        .bg(theme::surface())
                        .border_1()
                        .border_color(theme::border())
                        .shadow_lg()
                        .flex()
                        .flex_col()
                        .gap(px(12.))
                        .child(div().text_size(px(16.)).font_weight(FontWeight::SEMIBOLD).child(c.title.clone()))
                        .child(div().text_size(px(13.)).text_color(theme::subtle()).child(c.body.clone()))
                        .child(
                            div()
                                .pt(px(8.))
                                .flex()
                                .justify_end()
                                .gap(px(8.))
                                .child(button("confirm-cancel", "Cancel", Variant::Normal, false, on_view(view, |this, _| this.confirm = None)))
                                .child(button("confirm-ok", "Continue", Variant::Danger, false, on_view(view, move |this, cx| {
                                    this.confirm = None;
                                    let input = input.clone();
                                    this.daemon.update(cx, |s, cx| s.write(key, input, true, cx));
                                }))),
                        ),
                ),
        )
    }
}

impl Render for MainView {
    fn render(&mut self, window: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        let view = cx.entity();
        let daemon = self.daemon.clone();
        let state = daemon.read(cx);
        let lang = state.settings.ui_language;
        let active_mon = state.monitors.get(state.active);

        let pages: Vec<Page> = Page::ALL
            .into_iter()
            .filter(|&p| match p {
                Page::Picture | Page::MultiScreen | Page::HotKeys | Page::Profiles | Page::Settings => true,
                Page::LightBar => state.lightbar.is_some(),
                Page::Spatial => active_mon.is_some_and(|m| m.is_dock),
                Page::ZenScreen => active_mon.is_some_and(|m| m.product_line == ProductLine::Portable),
                Page::ProArt => active_mon.is_some_and(|m| m.product_line == ProductLine::ProArt || m.is_self_calibration) || state.dial.is_some(),
                _ => state.active_features().iter().any(|f| page_of(f) == p && !HIDDEN.contains(&f.key)),
            })
            .collect();
        if state.features.contains_key(&state.active) && !pages.contains(&self.page) {
            self.page = Page::Picture;
        }

        let body = match self.page {
            Page::LightBar => pages::lightbar_page::render(self, state, &view, window),
            Page::MultiScreen => pages::multiframe_page::render(self, state),
            Page::HotKeys => pages::hotkeys_page::render(self, state, &view),
            Page::ProArt => pages::proart_page::render(self, state),
            Page::ZenScreen => pages::zenscreen_page::render(self, state),
            Page::Profiles => self.profiles_page(state, &view, window),
            Page::Settings => self.settings_page(state, &view),
            page => match self.placeholder(state) {
                Some(el) => vec![el],
                None => self.feature_page(state, page, &view),
            },
        };

        let content = div().id("content").flex_1().h_full().overflow_y_scroll().child(
            div()
                .w_full()
                .max_w(px(860.))
                .mx_auto()
                .px(px(28.))
                .py(px(24.))
                .flex()
                .flex_col()
                .gap(px(24.))
                .children(self.update_banner(state))
                .child(div().text_size(px(22.)).font_weight(FontWeight::SEMIBOLD).child(self.page.label(lang)))
                .children(body),
        );

        let client_decorated = matches!(window.window_decorations(), Decorations::Client { .. });
        div()
            .id("root")
            .relative()
            .size_full()
            .flex()
            .flex_col()
            .bg(theme::base())
            .text_color(theme::text())
            .text_size(px(14.))
            .when(cfg!(target_os = "linux") && client_decorated, |d| d.border_1().border_color(theme::border()))
            .on_key_down(cx.listener(|this, ev: &KeyDownEvent, _, cx| {
                if ev.keystroke.key == "escape" {
                    this.open_menu = None;
                    this.confirm = None;
                    cx.notify();
                }
            }))
            .child(self.titlebar(daemon.read(cx), &view, window))
            .child(
                div()
                    .flex_1()
                    .min_h(px(0.))
                    .flex()
                    .child(self.sidebar(&pages, lang, &view))
                    .child(content),
            )
            .children(Self::toast(daemon.read(cx)))
            .children(self.confirm_dialog(&view))
            .children(resize_handles(window))
    }
}

/// Makes `el` move the window: the OS handles it on Windows, we start the move on Linux.
fn drag_area(el: Stateful<Div>, view: &Entity<MainView>) -> Stateful<Div> {
    #[cfg(target_os = "linux")]
    {
        let (down, up, moved) = (view.clone(), view.clone(), view.clone());
        el.on_mouse_down(MouseButton::Left, move |ev, w, cx| {
            if ev.click_count >= 2 {
                w.zoom_window();
            } else {
                down.update(cx, |this, _| this.move_pending = true);
            }
        })
        .on_mouse_up(MouseButton::Left, move |_, _, cx| up.update(cx, |this, _| this.move_pending = false))
        .on_mouse_move(move |_, w, cx| {
            if moved.read(cx).move_pending {
                moved.update(cx, |this, _| this.move_pending = false);
                w.start_window_move();
            }
        })
    }
    #[cfg(not(target_os = "linux"))]
    {
        let _ = (view, MouseButton::Left);
        el.window_control_area(gpui::WindowControlArea::Drag)
    }
}

/// Edge strips that resize a client-decorated Linux window. Windows keeps its native frame.
fn resize_handles(window: &Window) -> Vec<AnyElement> {
    #[cfg(target_os = "linux")]
    {
        use gpui::{CursorStyle as C, ResizeEdge as E};
        if !matches!(window.window_decorations(), Decorations::Client { .. }) || window.is_maximized() {
            return Vec::new();
        }
        let s = px(6.);
        let edge = |id: &'static str, edge: E, cursor: C, place: fn(Div, gpui::Pixels) -> Div| {
            place(div().absolute(), s)
                .id(id)
                .cursor(cursor)
                .on_mouse_down(MouseButton::Left, move |_, w, _| w.start_window_resize(edge))
                .into_any_element()
        };
        vec![
            edge("rz-t", E::Top, C::ResizeUpDown, |d, s| d.top_0().left(s).right(s).h(s)),
            edge("rz-b", E::Bottom, C::ResizeUpDown, |d, s| d.bottom_0().left(s).right(s).h(s)),
            edge("rz-l", E::Left, C::ResizeLeftRight, |d, s| d.left_0().top(s).bottom(s).w(s)),
            edge("rz-r", E::Right, C::ResizeLeftRight, |d, s| d.right_0().top(s).bottom(s).w(s)),
            edge("rz-tl", E::TopLeft, C::ResizeUpLeftDownRight, |d, s| d.top_0().left_0().size(s)),
            edge("rz-tr", E::TopRight, C::ResizeUpRightDownLeft, |d, s| d.top_0().right_0().size(s)),
            edge("rz-bl", E::BottomLeft, C::ResizeUpRightDownLeft, |d, s| d.bottom_0().left_0().size(s)),
            edge("rz-br", E::BottomRight, C::ResizeUpLeftDownRight, |d, s| d.bottom_0().right_0().size(s)),
        ]
    }
    #[cfg(not(target_os = "linux"))]
    {
        let _ = window;
        Vec::new()
    }
}

/// Adapts a `(window, cx)` handler to the `(event, window, cx)` shape `on_click` wants.
trait PipeClick {
    fn pipe_click(self) -> impl Fn(&gpui::ClickEvent, &mut Window, &mut App) + 'static;
}

impl<F: Fn(&mut Window, &mut App) + 'static> PipeClick for F {
    fn pipe_click(self) -> impl Fn(&gpui::ClickEvent, &mut Window, &mut App) + 'static {
        move |_, w, cx| self(w, cx)
    }
}
