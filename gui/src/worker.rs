use std::collections::{BTreeMap, HashMap, HashSet, VecDeque};
use std::path::PathBuf;
use std::sync::mpsc::{self, Sender, SyncSender};
use std::thread;
use std::time::{Duration, Instant};

use asusdisplay::appsync::{self, AppSyncConfig, InstalledApp};
use asusdisplay::color_report::{self, FactoryColorReport};
use asusdisplay::daemon_ipc::{DaemonItem, DaemonReply, DaemonRequest};
use asusdisplay::dial::{self, DialInfo, DialMode};
use asusdisplay::firmware::{self, FirmwareCheckResult};
use asusdisplay::hotkeys_config::HotkeyAction;
use asusdisplay::icc;
use asusdisplay::lightbar::{
    self, Effect, LightBarAutoConfig, LightBarAutoMode, LightBarAutoOff, LightBarHwState,
    LightBarPreset,
};
use asusdisplay::multiframe::{self, MultiFrameConfig};
use asusdisplay::os_controls::{self, DisplayOsInfo, OsThemes};
use asusdisplay::profiles::{self, MonitorProfile};
use asusdisplay::schedule::{self, ScheduleConfig};
use asusdisplay::updater::{self, ApplyOutcome, UpdateInfo};
use asusdisplay::zenscreen::{self, ZenScreenAction, ZenScreenConfig, ZenScreenController};
use asusdisplay::{Choice, Feature, Kind, Monitor, Options, ProductLine, Reading};

pub type RgbEffect = Effect;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct MonitorInfo {
    pub id: String,
    pub model_name: String,
    pub connector: String,
    pub serial: Option<String>,
    pub product_line: ProductLine,
    pub is_oled: bool,
    pub is_dock: bool,
    pub is_self_calibration: bool,
}

#[derive(Debug, Clone)]
pub struct LightBarSnapshot {
    pub state: LightBarHwState,
    pub count: usize,
    pub presets: Vec<LightBarPreset>,
    pub auto_config: LightBarAutoConfig,
    pub active_preset: Option<String>,
}

/// One monitor setting as the GUI shows it: the library's `Feature` plus its current `Reading`.
#[derive(Debug, Clone)]
pub struct FeatureState {
    pub key: &'static str,
    pub label: &'static str,
    pub group: &'static str,
    pub kind: Kind,
    pub note: Option<&'static str>,
    pub force: bool,
    pub choices: Vec<Choice>,
    pub current: u16,
    pub max: u16,
    pub text: String,
    pub on: bool,
    pub selected: Option<String>,
    pub blocked: Option<String>,
    pub supported: bool,
}

impl FeatureState {
    fn new(f: &Feature, declared: Option<&[u16]>, reading: Result<Reading, String>) -> Self {
        let mut s = FeatureState {
            key: f.key,
            label: f.label,
            group: f.group,
            kind: f.kind,
            note: f.note,
            force: f.force,
            choices: declared_choices(&f.choices, declared),
            current: 0,
            max: 0,
            text: String::new(),
            on: false,
            selected: None,
            blocked: None,
            supported: true,
        };
        match reading {
            Ok(r) => {
                s.blocked = r.unavailable.then(|| match r.text.as_str() {
                    "n/a in current mode" => "Not available in this picture mode".to_string(),
                    other => capitalize(other),
                });
                s.current = r.current;
                s.max = r.max;
                s.on = r.on.unwrap_or(false);
                s.selected = r.selected;
                s.text = r.text;
            }
            Err(_) if f.kind == Kind::Action => {}
            Err(reason) => {
                s.supported = false;
                s.blocked = Some(reason);
            }
        }
        s
    }
}

fn capitalize(s: &str) -> String {
    let mut c = s.chars();
    c.next().map(|first| first.to_uppercase().chain(c).collect()).unwrap_or_default()
}

fn declared_choices(all: &[Choice], declared: Option<&[u16]>) -> Vec<Choice> {
    let Some(declared) = declared.filter(|d| !d.is_empty()) else {
        return all.to_vec();
    };
    let listed = |v: u16| declared.contains(&v) || (v > 0xFF && (declared.contains(&(v & 0xFF)) || declared.contains(&(v >> 8))));
    let filtered: Vec<Choice> = all.iter().filter(|c| listed(c.raw)).cloned().collect();
    if filtered.is_empty() { all.to_vec() } else { filtered }
}

#[derive(Debug, Clone)]
pub enum WorkerCommand {
    Discover { fresh: bool },
    LoadMonitor { index: usize },
    Write { index: usize, key: &'static str, input: String, force: bool },
    StepBrightness { index: usize, delta: i16 },
    ExecuteHotkey { action: HotkeyAction, target_under_cursor: bool },
    OsdOperate { index: usize, op: u16 },
    CompareHold { index: usize, active: bool },
    CommitCompareBaseline { index: usize },
    SetModeSync { enabled: bool },
    SaveProfile { index: usize, name: String },
    ApplyProfile { index: usize, name: String },
    DeleteProfile { name: String },
    ExportProfile { name: String, path: PathBuf, dwc_format: bool },
    ImportProfile { path: PathBuf },
    SaveAppSyncConfig { config: AppSyncConfig },
    RefreshInstalledApps,
    SaveScheduleConfig { config: ScheduleConfig },
    SetSleepMultiplier { multiplier: f64 },
    SetIdleDim { minutes: u16, level: u16 },
    SetAppSyncPollMs { poll_ms: u64 },
    DaemonCli { req: DaemonRequest, reply_tx: SyncSender<DaemonReply> },
    SetActiveMonitor { index: usize },
    SetAutoRotate { enabled: bool },
    GenerateReport { index: usize },
    CheckFirmware { index: usize },
    DownloadFirmware { url: String, dest_dir: PathBuf },
    FetchColorReport { index: usize },
    SaveColorReportHtml { report: FactoryColorReport, path: PathBuf },
    RefreshIccProfiles,
    InstallIccProfile { path: PathBuf },
    LaunchProArtCalibration { index: usize },
    RefreshDial,
    SetDialMode { mode: DialMode },
    SetDialVibration { on: bool },
    RefreshOsInfo,
    SetOsHdr { index: usize, enable: bool },
    RotateDisplay { index: usize, degrees: u16 },
    #[cfg_attr(not(windows), allow(dead_code))]
    SetTaskbarAutoHide { enable: bool },
    SetOsThemes { system_light: bool, app_light: bool },
    SaveMultiFrameConfig { config: MultiFrameConfig },
    SnapActiveZone { display_idx: usize, layout: u8, zone: usize },
    SaveZenScreenConfig { config: ZenScreenConfig },
    RefreshLightBar,
    SetLightBarPower { on: bool },
    SetLightBarBrightness { level: u8 },
    SetLightBarFront { on: bool, brightness: u8, kelvin: u16 },
    SetLightBarRgb { on: bool, effect: RgbEffect, r: u8, g: u8, b: u8 },
    ApplyLightBarPreset { name: String },
    SaveLightBarPreset { name: String },
    ResetLightBarPreset { name: String },
    SaveLightBarAutoConfig { config: LightBarAutoConfig },
    CheckForUpdate { manual: bool },
    ApplyUpdate { info: UpdateInfo },
    SetAutoCheckUpdates { enabled: bool },
    Shutdown,
}

#[derive(Debug, Clone)]
pub enum WorkerEvent {
    MonitorsDiscovered { monitors: Vec<MonitorInfo>, hint: Option<String> },
    MonitorLoaded { index: usize, features: Vec<FeatureState> },
    MonitorFailed { index: usize, hint: Option<String> },
    FeatureUpdated { index: usize, feature: FeatureState },
    FeaturesUpdated { index: usize, features: Vec<FeatureState> },
    LightBarLoaded { snapshot: Option<LightBarSnapshot> },
    ProfilesUpdated { profiles: Vec<MonitorProfile> },
    AppSyncUpdated { config: AppSyncConfig, active_rule: Option<String> },
    InstalledAppsUpdated { apps: Vec<InstalledApp> },
    ScheduleUpdated { config: ScheduleConfig, active_entry: Option<String> },
    FirmwareChecked { index: usize, result: FirmwareCheckResult },
    ColorReportLoaded { index: usize, report: FactoryColorReport },
    IccProfilesUpdated { profiles: Vec<PathBuf> },
    DialUpdated { info: Option<DialInfo> },
    OsInfoUpdated { displays: Vec<DisplayOsInfo>, themes: OsThemes, taskbar_autohide: Option<bool> },
    MultiFrameUpdated { config: MultiFrameConfig },
    ZenScreenUpdated { config: ZenScreenConfig },
    ReportGenerated { markdown: String },
    CompareStateChanged { index: usize, comparing: bool },
    UpdateChecked { info: UpdateInfo, manual: bool },
    UpdateApplying { status: String },
    UpdateApplyFailed { error: String },
    UpdateManualRequired { message: String, url: String },
    UpdateRestarting { message: String },
    StatusMessage { message: String, is_error: bool },
}

#[derive(Clone)]
pub struct WorkerHandle {
    pub cmd_tx: Sender<WorkerCommand>,
}

impl WorkerHandle {
    pub fn send(&self, cmd: WorkerCommand) {
        let _ = self.cmd_tx.send(cmd);
    }
}

fn monitor_info(m: &Monitor) -> MonitorInfo {
    MonitorInfo {
        id: m.id.clone(),
        model_name: m.model.clone(),
        connector: m.connector.clone().unwrap_or_default(),
        serial: m.edid.as_ref().and_then(|e| e.serial.clone()),
        product_line: m.product_line(),
        is_oled: m.is_oled(),
        is_dock: m.is_dock(),
        is_self_calibration: m.is_self_calibration(),
    }
}

fn is_syncable_picture_key(key: &str) -> bool {
    matches!(
        key,
        "mode" | "brightness" | "contrast" | "sharpness" | "saturation" | "hue"
            | "color-temp" | "red" | "green" | "blue" | "gamma" | "blue-light"
            | "shadow-boost" | "dynamic-dimming" | "ascr" | "od"
            | "offset-red" | "offset-green" | "offset-blue" | "signal"
            | "backlight" | "input-range" | "rest-reminder" | "reset"
    )
}

struct WorkerState {
    monitors: Vec<Monitor>,
    loaded: HashSet<usize>,
    retried: HashSet<String>,
    active_monitor: usize,
    sleep_multiplier: f64,
    mode_sync: bool,
    show_unsupported: bool,
    appsync_config: AppSyncConfig,
    appsync_poll_ms: u64,
    last_matched_rule: Option<String>,
    schedule_config: ScheduleConfig,
    last_schedule_entry: Option<String>,
    idle_dim_minutes: u16,
    idle_dim_level: u16,
    idle_saved_brightness: Option<Vec<(usize, u16)>>,
    auto_rotate_enabled: bool,
    last_orientations: HashMap<usize, u16>,
    compare_baselines: HashMap<usize, BTreeMap<u8, u16>>,
    compare_live: HashMap<usize, BTreeMap<u8, u16>>,
    last_pip_mode: u16,
    ez_osd_idx: usize,
    lightbar_state: LightBarHwState,
    lightbar_count: usize,
    lightbar_presets: Vec<LightBarPreset>,
    lightbar_auto: LightBarAutoConfig,
    lightbar_last_auto: Option<String>,
    lightbar_screen_off: bool,
    zenscreen_cfg: ZenScreenConfig,
    zenscreen_ctrl: ZenScreenController,
    multiframe_cfg: MultiFrameConfig,
    auto_check_updates: bool,
    ev_tx: async_channel::Sender<WorkerEvent>,
}

impl WorkerState {
    #[allow(clippy::too_many_arguments)]
    fn new(
        ev_tx: async_channel::Sender<WorkerEvent>,
        sleep_multiplier: f64,
        auto_rotate_enabled: bool,
        mode_sync: bool,
        idle_dim_minutes: u16,
        idle_dim_level: u16,
        appsync_poll_ms: u64,
        auto_check_updates: bool,
    ) -> Self {
        let lb_auto = lightbar::load_auto_config();
        let lb_presets = lightbar::load_presets_for(None);
        Self {
            monitors: Vec::new(),
            loaded: HashSet::new(),
            retried: HashSet::new(),
            active_monitor: 0,
            sleep_multiplier: if sleep_multiplier.is_finite() && sleep_multiplier > 0.0 { sleep_multiplier } else { 1.0 },
            mode_sync,
            show_unsupported: std::env::args().any(|a| a == "--all-vcp"),
            appsync_config: appsync::load_appsync_config(),
            appsync_poll_ms: appsync_poll_ms.clamp(500, 60_000),
            last_matched_rule: None,
            schedule_config: schedule::load_schedule_config(),
            last_schedule_entry: None,
            idle_dim_minutes,
            idle_dim_level: idle_dim_level.min(100),
            idle_saved_brightness: None,
            auto_rotate_enabled,
            last_orientations: HashMap::new(),
            compare_baselines: HashMap::new(),
            compare_live: HashMap::new(),
            last_pip_mode: 1,
            ez_osd_idx: 0,
            lightbar_state: LightBarHwState::default(),
            lightbar_count: 0,
            lightbar_presets: lb_presets,
            lightbar_auto: lb_auto,
            lightbar_last_auto: None,
            lightbar_screen_off: false,
            zenscreen_cfg: zenscreen::load_config(),
            zenscreen_ctrl: ZenScreenController::default(),
            multiframe_cfg: multiframe::load_config(),
            auto_check_updates,
            ev_tx,
        }
    }

    fn options(&self) -> Options {
        Options {
            sleep_multiplier: self.sleep_multiplier,
            ..Default::default()
        }
    }

    fn emit(&self, event: WorkerEvent) {
        let _ = self.ev_tx.try_send(event);
    }

    fn emit_status(&self, message: impl Into<String>, is_error: bool) {
        self.emit(WorkerEvent::StatusMessage { message: message.into(), is_error });
    }

    fn send_initial_state(&mut self) {
        self.emit(WorkerEvent::ProfilesUpdated { profiles: profiles::list_profiles() });
        self.emit(WorkerEvent::AppSyncUpdated {
            config: self.appsync_config.clone(),
            active_rule: self.last_matched_rule.clone(),
        });
        self.emit(WorkerEvent::ScheduleUpdated {
            config: self.schedule_config.clone(),
            active_entry: self.last_schedule_entry.clone(),
        });
        self.emit(WorkerEvent::MultiFrameUpdated { config: self.multiframe_cfg.clone() });
        self.emit(WorkerEvent::ZenScreenUpdated { config: self.zenscreen_cfg.clone() });
        self.emit(WorkerEvent::IccProfilesUpdated { profiles: icc::list_installed_profiles() });
        self.emit_os_info();
        self.refresh_lightbar();
        self.refresh_dial();
        self.discover(false);
        self.poll_schedule();
        if self.auto_check_updates {
            self.spawn_update_check(false, Some(Duration::from_secs(3)));
        }
    }

    fn spawn_update_check(&self, manual: bool, delay: Option<Duration>) {
        let ev_tx = self.ev_tx.clone();
        let res = thread::Builder::new().name("asusdisplay-updater".into()).spawn(move || {
            if let Some(d) = delay {
                thread::sleep(d);
            }
            match updater::check_for_update() {
                Ok(info) => {
                    let _ = ev_tx.try_send(WorkerEvent::UpdateChecked { info, manual });
                }
                Err(e) if manual => {
                    let _ = ev_tx.try_send(WorkerEvent::StatusMessage {
                        message: format!("Update check failed: {e}"),
                        is_error: true,
                    });
                }
                Err(_) => {}
            }
        });
        if let Err(e) = res
            && manual
        {
            self.emit_status(format!("Update check failed: {e}"), true);
        }
    }

    fn spawn_update_apply(&self, info: UpdateInfo) {
        let ev_tx = self.ev_tx.clone();
        self.emit(WorkerEvent::UpdateApplying { status: format!("Downloading {}…", info.tag) });
        let res = thread::Builder::new().name("asusdisplay-updater".into()).spawn(move || {
            match updater::download_and_apply(&info, true, false) {
                Ok(ApplyOutcome::Restarting(message)) => {
                    let _ = ev_tx.try_send(WorkerEvent::UpdateRestarting { message });
                }
                Ok(ApplyOutcome::ManualRequired { message, url }) => {
                    let _ = ev_tx.try_send(WorkerEvent::UpdateManualRequired { message, url });
                }
                Err(error) => {
                    let _ = ev_tx.try_send(WorkerEvent::UpdateApplyFailed { error });
                }
            }
        });
        if let Err(e) = res {
            self.emit(WorkerEvent::UpdateApplyFailed { error: e.to_string() });
        }
    }

    fn emit_os_info(&self) {
        self.emit(WorkerEvent::OsInfoUpdated {
            displays: os_controls::query_displays(),
            themes: os_controls::get_os_themes(),
            taskbar_autohide: os_controls::get_taskbar_autohide().ok(),
        });
    }

    fn discover(&mut self, fresh: bool) {
        if fresh {
            asusdisplay::clear_caps_cache();
        }
        self.set_monitors(asusdisplay::enumerate(&self.options()));
    }

    fn set_monitors(&mut self, monitors: Vec<Monitor>) {
        self.monitors = monitors;
        self.loaded.clear();
        self.compare_baselines.clear();
        self.compare_live.clear();
        let monitors: Vec<MonitorInfo> = self.monitors.iter().map(monitor_info).collect();
        let hint = monitors.is_empty().then(asusdisplay::discovery_hint).flatten();
        self.emit(WorkerEvent::MonitorsDiscovered { monitors, hint });
    }

    fn check_displays(&mut self) {
        let fresh = asusdisplay::enumerate(&self.options());
        let key = |m: &Monitor| (m.id.clone(), m.model.clone());
        if !fresh.iter().map(key).eq(self.monitors.iter().map(key)) {
            return self.set_monitors(fresh);
        }
        for (index, mut m) in fresh.into_iter().enumerate() {
            if self.retried.contains(&m.id) && m.get_vcp(0x10).is_ok() {
                self.retried.remove(&m.id);
                self.monitors[index] = m;
                self.loaded.remove(&index);
            }
        }
    }

    fn recover(&mut self, index: usize) {
        let Some(id) = self.monitors.get(index).map(|m| m.id.clone()) else { return };
        if self.retried.insert(id) {
            self.discover(false);
        } else {
            let hint = asusdisplay::discovery_hint();
            self.emit(WorkerEvent::MonitorFailed { index, hint });
        }
    }

    fn read_state_cached(
        m: &mut Monitor,
        f: &Feature,
        cache: &mut HashMap<u8, asusdisplay::Result<asusdisplay::Vcp>>,
    ) -> FeatureState {
        let declared = m.capabilities().ok().and_then(|c| c.vcp.get(&f.code).cloned());
        let reading = if f.kind == Kind::Action {
            Err(String::new())
        } else {
            m.read_cached(f, cache)
        };
        FeatureState::new(f, declared.as_deref(), reading)
    }

    fn read_state(m: &mut Monitor, f: &Feature) -> FeatureState {
        let mut cache = HashMap::new();
        Self::read_state_cached(m, f, &mut cache)
    }

    fn load_monitor(&mut self, index: usize) {
        let show_unsupported = self.show_unsupported;
        let Some(m) = self.monitors.get_mut(index) else { return };
        let defs = m.features(false);
        let readable = defs.iter().filter(|f| f.kind != Kind::Action).count();
        let mut vcp_cache = HashMap::new();
        let mut features: Vec<FeatureState> = defs
            .iter()
            .map(|f| Self::read_state_cached(m, f, &mut vcp_cache))
            .filter(|s| s.supported)
            .collect();
        let answered = features.iter().filter(|s| s.kind != Kind::Action).count();
        if show_unsupported {
            for s in m.unsupported() {
                features.push(FeatureState::new(&s.feature, None, Err(s.reason)));
            }
        }
        let id = m.id.clone();
        self.loaded.insert(index);
        if readable > 0 && answered == 0 {
            return self.recover(index);
        }
        self.retried.remove(&id);
        if let Some(pip) = features.iter().find(|f| f.key == "pip-mode" && f.current != 0) {
            self.last_pip_mode = pip.current;
        }
        if !self.compare_baselines.contains_key(&index) {
            let snap = self.monitors[index].capture_compare_snapshot_cached(&mut vcp_cache);
            self.compare_baselines.insert(index, snap);
        }
        self.emit(WorkerEvent::MonitorLoaded { index, features });
    }

    fn prewarm_next(&mut self) -> bool {
        match (0..self.monitors.len()).find(|i| !self.loaded.contains(i)) {
            Some(index) => {
                self.load_monitor(index);
                true
            }
            None => false,
        }
    }

    fn reload_feature(&mut self, index: usize, f: &Feature) -> bool {
        let Some(m) = self.monitors.get_mut(index) else { return false };
        let feature = Self::read_state(m, f);
        let ok = feature.supported;
        if ok {
            self.emit(WorkerEvent::FeatureUpdated { index, feature });
        }
        ok
    }

    fn reload_subset(
        &mut self,
        index: usize,
        defs: &[Feature],
        cache: &mut HashMap<u8, asusdisplay::Result<asusdisplay::Vcp>>,
        mut interrupt: Option<(&mpsc::Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>,
    ) -> bool {
        let mut updated = Vec::with_capacity(defs.len());
        for f in defs {
            if f.kind == Kind::Action {
                continue;
            }
            if let Some((rx, pending)) = interrupt.as_mut() {
                if check_interrupt(index, rx, pending) {
                    return false;
                }
                if has_pending_write(index, f.key, pending) {
                    continue;
                }
            }
            let Some(m) = self.monitors.get_mut(index) else { return false };
            let feature = Self::read_state_cached(m, f, cache);
            if feature.supported {
                updated.push(feature);
            }
        }
        if !updated.is_empty() {
            self.emit(WorkerEvent::FeaturesUpdated { index, features: updated });
        }
        true
    }

    /// Refreshes only `color-temp` and the RGB gain sliders that depend on it (4 DDC reads total).
    fn reload_after_color_temp(
        &mut self,
        index: usize,
        mut interrupt: Option<(&mpsc::Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>,
    ) {
        if let Some((rx, pending)) = interrupt.as_mut()
            && check_interrupt(index, rx, pending)
        {
            return;
        }
        let Some(m) = self.monitors.get_mut(index) else { return };
        let defs: Vec<Feature> = m
            .features(false)
            .into_iter()
            .filter(|f| matches!(f.key, "color-temp" | "red" | "green" | "blue"))
            .collect();
        let mut cache = HashMap::new();
        self.reload_subset(index, &defs, &mut cache, interrupt);
    }

    /// Waits briefly until the monitor reports the new mode (interruptible), then refreshes
    /// visible Picture controls first and Color/HDR/Gaming controls second — skipping static
    /// System/OSD/PIP/GamePlus/Info codes that don't change on a GameVisual switch.
    fn reload_after_mode(
        &mut self,
        index: usize,
        mode_feature: &Feature,
        target_input: &str,
        mut interrupt: Option<(&mpsc::Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>,
    ) {
        let mut cache = HashMap::new();
        for attempt in 0..7 {
            if let Some((rx, pending)) = interrupt.as_mut()
                && check_interrupt(index, rx, pending)
            {
                return;
            }
            cache.remove(&mode_feature.code);
            let matched = if let Some(m) = self.monitors.get_mut(index) {
                match m.read_cached(mode_feature, &mut cache) {
                    Ok(r) => mode_matches(mode_feature, &r, target_input),
                    Err(_) => false,
                }
            } else {
                return;
            };
            if matched {
                break;
            }
            if attempt < 6 {
                thread::sleep(Duration::from_millis(100));
            }
        }

        let Some(m) = self.monitors.get_mut(index) else { return };
        let all_defs = m.features(false);
        let phase1: Vec<Feature> = all_defs.iter().filter(|f| f.group == "Picture").cloned().collect();
        let phase2: Vec<Feature> = all_defs
            .into_iter()
            .filter(|f| matches!(f.group, "Color" | "HDR" | "Gaming"))
            .collect();

        let keep_going = match interrupt.as_mut() {
            Some((rx, pending)) => self.reload_subset(index, &phase1, &mut cache, Some((*rx, *pending))),
            None => self.reload_subset(index, &phase1, &mut cache, None),
        };
        if keep_going {
            self.reload_subset(index, &phase2, &mut cache, interrupt);
        }
    }

    fn write_single(
        &mut self,
        index: usize,
        key: &str,
        input: &str,
        force: bool,
        interrupt: Option<(&mpsc::Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>,
    ) -> bool {
        let Some(m) = self.monitors.get_mut(index) else { return false };
        let Some(f) = m.feature(key) else { return false };
        if let Err(e) = m.write(&f, input, force) {
            let model = m.model.clone();
            if self.reload_feature(index, &f) {
                self.emit_status(format!("Couldn't change {}: {e}", f.label), true);
            } else {
                self.emit_status(format!("Lost connection to {model}. Looking for monitors again…"), true);
                self.recover(index);
            }
            return false;
        }
        if key == "pip-mode"
            && let Some(val) = input.parse::<u16>().ok().filter(|&v| v != 0)
        {
            self.last_pip_mode = val;
        }
        match f.kind {
            _ if key == "mode" => self.reload_after_mode(index, &f, input, interrupt),
            _ if key == "color-temp" => self.reload_after_color_temp(index, interrupt),
            _ if key == "reset" => {
                thread::sleep(Duration::from_millis(300));
                self.load_monitor(index);
            }
            Kind::Continuous | Kind::Action => {}
            _ => {
                self.reload_feature(index, &f);
            }
        }
        true
    }

    fn write(&mut self, index: usize, key: &str, input: &str, force: bool) {
        self.write_with_interrupt(index, key, input, force, None);
    }

    fn write_with_interrupt(
        &mut self,
        index: usize,
        key: &str,
        input: &str,
        force: bool,
        interrupt: Option<(&mpsc::Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>,
    ) {
        if !self.write_single(index, key, input, force, interrupt) {
            return;
        }
        if self.mode_sync && is_syncable_picture_key(key) && self.monitors.len() > 1 {
            let model = self.monitors[index].model.clone();
            let siblings: Vec<usize> = (0..self.monitors.len())
                .filter(|&i| i != index && self.monitors[i].model.eq_ignore_ascii_case(&model))
                .collect();
            for sib in siblings {
                let _ = self.write_single(sib, key, input, force, None);
            }
        }
    }

    fn step_brightness(&mut self, index: usize, delta: i16) {
        self.write(index, "brightness", &format!("{delta:+}"), false);
        let Some(m) = self.monitors.get_mut(index) else { return };
        if let Some(f) = m.feature("brightness") {
            self.reload_feature(index, &f);
        }
    }

    fn step_feature(&mut self, index: usize, key: &'static str, delta: i16) {
        self.write(index, key, &format!("{delta:+}"), false);
        if let Some(m) = self.monitors.get_mut(index)
            && let Some(f) = m.feature(key)
        {
            self.reload_feature(index, &f);
        }
    }

    fn resolve_hotkey_monitor(&self, target_under_cursor: bool) -> usize {
        if target_under_cursor && let Some(os_id) = os_controls::monitor_id_under_cursor() {
            let base = os_id.split('#').next().unwrap_or(&os_id);
            if let Some(idx) = self.monitors.iter().position(|m| m.id.split('#').next().unwrap_or(&m.id).eq_ignore_ascii_case(base)) {
                return idx;
            }
        }
        self.active_monitor.min(self.monitors.len().saturating_sub(1))
    }

    fn execute_hotkey(&mut self, action: HotkeyAction, target_under_cursor: bool) {
        if self.monitors.is_empty() {
            return;
        }
        let idx = self.resolve_hotkey_monitor(target_under_cursor);
        match action {
            HotkeyAction::EzOsdToggle => {
                let prev_idx = self.ez_osd_idx.min(self.monitors.len() - 1);
                if let Some(m) = self.monitors.get_mut(prev_idx) {
                    let _ = m.set_vcp(0xEB, 0);
                }
                self.ez_osd_idx = (self.ez_osd_idx + 1) % self.monitors.len();
                if let Some(m) = self.monitors.get_mut(idx) {
                    let _ = m.set_vcp(0xEB, 1);
                }
            }
            HotkeyAction::BrightnessUp => self.step_brightness(idx, 5),
            HotkeyAction::BrightnessDown => self.step_brightness(idx, -5),
            HotkeyAction::ContrastUp => self.step_feature(idx, "contrast", 5),
            HotkeyAction::ContrastDown => self.step_feature(idx, "contrast", -5),
            HotkeyAction::SaturationUp => self.step_feature(idx, "saturation", 5),
            HotkeyAction::SaturationDown => self.step_feature(idx, "saturation", -5),
            HotkeyAction::OverdriveUp => self.step_feature(idx, "od", 1),
            HotkeyAction::OverdriveDown => self.step_feature(idx, "od", -1),
            HotkeyAction::BlueLightUp => self.step_feature(idx, "blue-light", 1),
            HotkeyAction::BlueLightDown => self.step_feature(idx, "blue-light", -1),
            HotkeyAction::ShadowBoostUp | HotkeyAction::ShadowBoostDown => {
                let delta = if matches!(action, HotkeyAction::ShadowBoostUp) { 1isize } else { -1 };
                self.nudge_enum(idx, "shadow-boost", delta);
            }
            HotkeyAction::ToggleAscr => {
                if let Some(m) = self.monitors.get_mut(idx)
                    && let Some(f) = m.feature("ascr")
                    && let Ok(r) = m.read(&f)
                {
                    let next = if r.on.unwrap_or(r.current != 0) { "off" } else { "on" };
                    self.write(idx, "ascr", next, false);
                }
            }
            HotkeyAction::TogglePipPbp => {
                if let Some(m) = self.monitors.get_mut(idx)
                    && let Some(f) = m.feature("pip-mode")
                    && let Ok(r) = m.read(&f)
                {
                    let target = if r.current != 0 {
                        self.last_pip_mode = r.current;
                        0
                    } else {
                        self.last_pip_mode.max(1)
                    };
                    self.write(idx, "pip-mode", &target.to_string(), false);
                }
            }
            HotkeyAction::ToggleKvm => {
                if let Some(m) = self.monitors.get_mut(idx)
                    && let Ok(v) = m.get_vcp(0xF3)
                {
                    let next = if v.current == 1 { "2" } else { "1" };
                    self.write(idx, "kvm", next, false);
                }
            }
            HotkeyAction::SwitchKvmUsb => {
                if let Some(m) = self.monitors.get_mut(idx)
                    && let Ok(v) = m.get_vcp(0xF3)
                {
                    let next = if v.current == 2 { "3" } else { "2" };
                    self.write(idx, "kvm", next, false);
                }
            }
            HotkeyAction::TogglePowerSaving => {
                if let Some(m) = self.monitors.get_mut(idx)
                    && let Some(f) = m.feature("power-saving")
                    && let Ok(r) = m.read(&f)
                {
                    let next = if r.current == 0 { "1" } else { "0" };
                    self.write(idx, "power-saving", next, false);
                }
            }
            HotkeyAction::ToggleCrosshair => {
                if let Some(m) = self.monitors.get_mut(idx)
                    && let Some(f) = m.feature("crosshair")
                    && let Ok(r) = m.read(&f)
                {
                    let next = if r.current == 0 {
                        f.choices.iter().find(|c| c.raw != 0).map_or_else(|| "1".into(), |c| c.name.clone())
                    } else {
                        "off".into()
                    };
                    self.write(idx, "crosshair", &next, false);
                }
            }
            HotkeyAction::CycleFpsCounter => self.nudge_enum(idx, "fps-counter", 1),
            HotkeyAction::CycleInput => self.nudge_enum(idx, "input", 1),
        }
    }

    fn nudge_enum(&mut self, index: usize, key: &'static str, step: isize) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        let Some(f) = m.feature(key) else { return };
        if f.choices.is_empty() {
            return;
        }
        let Ok(r) = m.read(&f) else { return };
        let pos = r
            .selected
            .as_deref()
            .and_then(|s| f.choices.iter().position(|c| c.name == s))
            .unwrap_or(0) as isize;
        let next = (pos + step).clamp(0, f.choices.len() as isize - 1) as usize;
        let next = if step == 1 && next == pos as usize { (pos as usize + 1) % f.choices.len() } else { next };
        let choice = f.choices[next].name.clone();
        self.write(index, key, &choice, false);
    }

    fn osd_operate(&mut self, index: usize, op: u16) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        if let Err(e) = m.set_vcp(0xEB, op) {
            self.emit_status(format!("OSD command failed: {e}"), true);
        }
    }

    fn compare_hold(&mut self, index: usize, active: bool) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        if active {
            let live = m.capture_compare_snapshot();
            self.compare_live.insert(index, live);
            if let Some(base) = self.compare_baselines.get(&index) {
                let _ = m.restore_compare_snapshot(base);
                self.load_monitor(index);
            }
            self.emit(WorkerEvent::CompareStateChanged { index, comparing: true });
        } else if let Some(live) = self.compare_live.remove(&index) {
            let _ = m.restore_compare_snapshot(&live);
            self.load_monitor(index);
            self.emit(WorkerEvent::CompareStateChanged { index, comparing: false });
        }
    }

    fn commit_compare_baseline(&mut self, index: usize) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        let snap = m.capture_compare_snapshot();
        self.compare_baselines.insert(index, snap);
        self.compare_live.remove(&index);
        self.emit(WorkerEvent::CompareStateChanged { index, comparing: false });
        self.emit_status("Saved Compare baseline", false);
    }

    fn save_profile(&mut self, index: usize, name: String) {
        let Some(monitor) = self.monitors.get_mut(index) else { return };
        let result = profiles::capture_profile(monitor, &name).and_then(|p| profiles::save_profile_to_disk(&p));
        match result {
            Ok(_) => {
                self.emit(WorkerEvent::ProfilesUpdated { profiles: profiles::list_profiles() });
                self.emit_status(format!("Saved profile \"{name}\""), false);
            }
            Err(e) => self.emit_status(format!("Couldn't save profile: {e}"), true),
        }
    }

    fn apply_profile(&mut self, index: usize, name: &str) {
        let Some(monitor) = self.monitors.get_mut(index) else { return };
        match profiles::load_profile(name).and_then(|p| profiles::apply_profile(monitor, &p)) {
            Ok(_) => {
                self.emit_status(format!("Applied profile \"{name}\""), false);
                self.load_monitor(index);
            }
            Err(e) => self.emit_status(format!("Couldn't apply profile \"{name}\": {e}"), true),
        }
    }

    fn delete_profile(&mut self, name: &str) {
        match profiles::delete_profile(name) {
            Ok(()) => {
                self.emit(WorkerEvent::ProfilesUpdated { profiles: profiles::list_profiles() });
                self.emit_status(format!("Deleted profile \"{name}\""), false);
            }
            Err(e) => self.emit_status(format!("Couldn't delete profile: {e}"), true),
        }
    }

    fn export_profile(&mut self, name: &str, path: PathBuf, dwc_format: bool) {
        let line = self.monitors.get(self.active_monitor).map_or(ProductLine::Unknown, Monitor::product_line);
        let res = profiles::load_profile(name).and_then(|p| {
            if dwc_format {
                profiles::export_dwc_profile(&p, line, &path)
            } else {
                profiles::export_profile(&p, &path)
            }
        });
        match res {
            Ok(()) => self.emit_status(format!("Exported \"{name}\" to {}", path.display()), false),
            Err(e) => self.emit_status(format!("Export failed: {e}"), true),
        }
    }

    fn import_profile(&mut self, path: PathBuf) {
        match profiles::import_profile(&path) {
            Ok(profile) => {
                self.emit(WorkerEvent::ProfilesUpdated { profiles: profiles::list_profiles() });
                self.emit_status(format!("Imported profile \"{}\"", profile.name), false);
            }
            Err(e) => self.emit_status(format!("Import failed: {e}"), true),
        }
    }

    fn save_appsync_config(&mut self, config: AppSyncConfig) {
        match appsync::save_appsync_config(&config) {
            Ok(()) => {
                self.appsync_config = config.clone();
                self.last_matched_rule = None;
                self.emit(WorkerEvent::AppSyncUpdated { config, active_rule: None });
            }
            Err(e) => self.emit_status(format!("Couldn't save app rules: {e}"), true),
        }
    }

    fn save_schedule_config(&mut self, config: ScheduleConfig) {
        match schedule::save_schedule_config(&config) {
            Ok(()) => {
                self.schedule_config = config.clone();
                self.last_schedule_entry = None;
                self.emit(WorkerEvent::ScheduleUpdated { config, active_entry: None });
                self.poll_schedule();
            }
            Err(e) => self.emit_status(format!("Couldn't save schedule: {e}"), true),
        }
    }

    fn schedule_targets(&self) -> Vec<usize> {
        if self.monitors.is_empty() {
            return Vec::new();
        }
        match self.schedule_config.target_monitor.as_deref() {
            None | Some("all") => (0..self.monitors.len()).collect(),
            Some(model) => {
                let matched: Vec<usize> = self
                    .monitors
                    .iter()
                    .enumerate()
                    .filter(|(_, m)| m.model.eq_ignore_ascii_case(model))
                    .map(|(i, _)| i)
                    .collect();
                if matched.is_empty() { (0..self.monitors.len()).collect() } else { matched }
            }
        }
    }

    fn poll_schedule(&mut self) {
        if !self.schedule_config.enabled || self.monitors.is_empty() {
            return;
        }
        let (hour, minute) = schedule::local_time_hm();
        let entry = schedule::active_entry(&self.schedule_config, hour, minute).cloned();
        let entry_id = entry.as_ref().map(|e| format!("{} ({})", e.name, e.time_label()));
        if entry_id == self.last_schedule_entry {
            return;
        }
        self.last_schedule_entry = entry_id.clone();

        if let Some(entry) = entry {
            let targets = self.schedule_targets();
            for index in targets {
                if let Some(profile) = &entry.target_profile {
                    self.apply_profile(index, profile);
                } else if let Some(level) = entry.target_brightness {
                    self.write(index, "brightness", &level.to_string(), false);
                    if let Some(m) = self.monitors.get_mut(index)
                        && let Some(f) = m.feature("brightness")
                    {
                        self.reload_feature(index, &f);
                    }
                }
            }
        }
        self.emit(WorkerEvent::ScheduleUpdated {
            config: self.schedule_config.clone(),
            active_entry: entry_id,
        });
    }

    fn restore_idle_brightness(&mut self) {
        let Some(saved) = self.idle_saved_brightness.take() else { return };
        for (index, level) in saved {
            if let Some(m) = self.monitors.get_mut(index) {
                let _ = m.set_vcp(0x10, level);
                if let Some(f) = m.feature("brightness") {
                    self.reload_feature(index, &f);
                }
            }
        }
    }

    fn poll_idle_dim(&mut self) {
        if self.idle_dim_minutes == 0 || self.monitors.is_empty() {
            self.restore_idle_brightness();
            return;
        }
        let Some(idle) = crate::idle::idle_duration() else { return };
        let threshold = Duration::from_secs(u64::from(self.idle_dim_minutes) * 60);
        if idle >= threshold && self.idle_saved_brightness.is_none() {
            let mut saved = Vec::new();
            let dim_to = self.idle_dim_level;
            for index in 0..self.monitors.len() {
                if let Some(m) = self.monitors.get_mut(index)
                    && let Ok(vcp) = m.get_vcp(0x10)
                    && vcp.current > dim_to
                    && m.set_vcp(0x10, dim_to).is_ok()
                {
                    saved.push((index, vcp.current));
                    if let Some(f) = m.feature("brightness") {
                        self.reload_feature(index, &f);
                    }
                }
            }
            if !saved.is_empty() {
                self.idle_saved_brightness = Some(saved);
            }
        } else if idle < Duration::from_secs(5) && self.idle_saved_brightness.is_some() {
            self.restore_idle_brightness();
        }
    }

    fn select_cli_monitors(&self, selector: Option<&str>) -> Result<Vec<usize>, String> {
        if self.monitors.is_empty() {
            return Err("no DDC/CI monitors found".into());
        }
        let Some(s) = selector else {
            return Ok(vec![0]);
        };
        if s.eq_ignore_ascii_case("all") {
            return Ok((0..self.monitors.len()).collect());
        }
        if let Ok(i) = s.parse::<usize>() {
            return if i < self.monitors.len() { Ok(vec![i]) } else { Err(format!("no monitor {i}, see 'list'")) };
        }
        let s = s.to_lowercase();
        let found: Vec<usize> = (0..self.monitors.len())
            .filter(|&i| {
                let m = &self.monitors[i];
                let serial = m.edid.as_ref().and_then(|e| e.serial.as_deref()).unwrap_or_default();
                m.model.to_lowercase().contains(&s)
                    || [m.id.as_str(), m.connector.as_deref().unwrap_or_default(), serial]
                        .iter()
                        .any(|v| v.to_lowercase() == s)
            })
            .collect();
        if found.is_empty() { Err(format!("no monitor matches '{s}', see 'list'")) } else { Ok(found) }
    }

    fn handle_daemon_cli(&mut self, req: DaemonRequest) -> DaemonReply {
        let display = match &req {
            DaemonRequest::Get { display, .. }
            | DaemonRequest::Set { display, .. }
            | DaemonRequest::ApplyProfile { display, .. } => display.as_deref(),
        };
        let indices = match self.select_cli_monitors(display) {
            Ok(i) => i,
            Err(e) => return DaemonReply { ok: false, items: Vec::new(), error: Some(e) },
        };

        let mut items = Vec::with_capacity(indices.len());
        match req {
            DaemonRequest::Get { feature, .. } => {
                for index in indices {
                    let Some(m) = self.monitors.get_mut(index) else { continue };
                    let Some(f) = m.feature(&feature) else {
                        return DaemonReply {
                            ok: false,
                            items: Vec::new(),
                            error: Some(format!("unknown feature '{feature}', see 'features --all'")),
                        };
                    };
                    match m.read(&f) {
                        Ok(r) => items.push(DaemonItem {
                            model: m.model.clone(),
                            id: m.id.clone(),
                            text: r.text,
                            key: Some(f.key.to_string()),
                            label: Some(f.label.to_string()),
                            code: Some(format!("0x{:02X}", f.code)),
                            current: Some(r.current),
                            max: Some(r.max),
                            unavailable: Some(r.unavailable),
                            on: r.on,
                            selected: r.selected,
                        }),
                        Err(e) => return DaemonReply { ok: false, items: Vec::new(), error: Some(e) },
                    }
                }
            }
            DaemonRequest::Set { feature, value, force, .. } => {
                for index in indices {
                    let Some(m) = self.monitors.get_mut(index) else { continue };
                    let Some(f) = m.feature(&feature) else {
                        return DaemonReply {
                            ok: false,
                            items: Vec::new(),
                            error: Some(format!("unknown feature '{feature}', see 'features --all'")),
                        };
                    };
                    if let Err(e) = m.write(&f, &value, force) {
                        return DaemonReply { ok: false, items: Vec::new(), error: Some(e) };
                    }
                    match f.key {
                        "mode" => self.reload_after_mode(index, &f, &value, None),
                        "color-temp" => self.reload_after_color_temp(index, None),
                        "reset" => {
                            thread::sleep(Duration::from_millis(300));
                            self.load_monitor(index);
                        }
                        _ if f.kind != Kind::Action => {
                            self.reload_feature(index, &f);
                        }
                        _ => {}
                    }
                }
            }
            DaemonRequest::ApplyProfile { name, .. } => {
                let profile = match profiles::load_profile(&name) {
                    Ok(p) => p,
                    Err(e) => return DaemonReply { ok: false, items: Vec::new(), error: Some(e) },
                };
                for index in indices {
                    let Some(m) = self.monitors.get_mut(index) else { continue };
                    match profiles::apply_profile(m, &profile) {
                        Ok(count) => {
                            let model = m.model.clone();
                            let id = m.id.clone();
                            self.load_monitor(index);
                            items.push(DaemonItem {
                                model,
                                id,
                                text: format!("applied profile '{}' ({count} settings)", profile.name),
                                key: None,
                                label: None,
                                code: None,
                                current: None,
                                max: None,
                                unavailable: None,
                                on: None,
                                selected: None,
                            });
                        }
                        Err(e) => return DaemonReply { ok: false, items: Vec::new(), error: Some(e) },
                    }
                }
            }
        }
        DaemonReply { ok: true, items, error: None }
    }

    fn generate_report(&mut self, index: usize) {
        let Some(monitor) = self.monitors.get_mut(index) else { return };
        let markdown = asusdisplay::report::generate_device_report(monitor);
        self.emit(WorkerEvent::ReportGenerated { markdown });
    }

    fn check_firmware(&mut self, index: usize) {
        let Some(monitor) = self.monitors.get_mut(index) else { return };
        match firmware::check_monitor(monitor) {
            Ok(result) => {
                if result.up_to_date {
                    self.emit_status(format!("{} firmware is up to date", result.model), false);
                } else {
                    self.emit_status(format!("Firmware update available for {}", result.model), false);
                }
                self.emit(WorkerEvent::FirmwareChecked { index, result });
            }
            Err(e) => self.emit_status(format!("Firmware check failed: {e}"), true),
        }
    }

    fn fetch_color_report(&self, index: usize) {
        let Some(m) = self.monitors.get(index) else { return };
        let Some(serial) = m.edid.as_ref().and_then(|e| e.serial.as_deref()) else {
            self.emit_status("Monitor serial number missing from EDID", true);
            return;
        };
        match color_report::fetch_factory_report(serial) {
            Ok(report) => {
                self.emit_status(format!("Loaded factory report for {}", report.model), false);
                self.emit(WorkerEvent::ColorReportLoaded { index, report });
            }
            Err(e) => self.emit_status(format!("Color report unavailable: {e}"), true),
        }
    }

    fn refresh_dial(&mut self) {
        let mut devs = dial::find();
        let info = devs.first_mut().and_then(|d| d.info().ok());
        self.emit(WorkerEvent::DialUpdated { info });
    }

    fn emit_lightbar_snapshot(&self, active_preset: Option<String>) {
        let snapshot = (self.lightbar_count > 0).then(|| LightBarSnapshot {
            state: self.lightbar_state.clone(),
            count: self.lightbar_count,
            presets: self.lightbar_presets.clone(),
            auto_config: self.lightbar_auto.clone(),
            active_preset,
        });
        self.emit(WorkerEvent::LightBarLoaded { snapshot });
    }

    fn refresh_lightbar(&mut self) {
        let mut bars = lightbar::find();
        self.lightbar_count = bars.len();
        if let Some(first) = bars.first_mut() {
            self.lightbar_state = first.read_hw_state();
            self.lightbar_presets = lightbar::load_presets_for(self.lightbar_state.serial.as_deref());
        }
        self.emit_lightbar_snapshot(None);
    }

    fn apply_lightbar_front(&mut self) {
        let mut bars = lightbar::find();
        self.lightbar_count = bars.len();
        if bars.is_empty() {
            self.emit_lightbar_snapshot(None);
            self.emit_status("Light bar not found", true);
            return;
        }
        let s = &self.lightbar_state;
        let mut err = None;
        for bar in &mut bars {
            let res = if s.front_on && s.brightness > 0 {
                bar.set_white(s.brightness, s.kelvin)
            } else {
                bar.set_front_off()
            };
            if let Err(e) = res {
                err = Some(e);
            }
        }
        if let Some(e) = err {
            self.emit_status(format!("Light bar front update failed: {e}"), true);
        } else {
            self.emit_lightbar_snapshot(None);
        }
    }

    fn apply_lightbar_rgb(&mut self) {
        let mut bars = lightbar::find();
        self.lightbar_count = bars.len();
        if bars.is_empty() {
            self.emit_lightbar_snapshot(None);
            self.emit_status("Light bar not found", true);
            return;
        }
        let s = &self.lightbar_state;
        let mut err = None;
        for bar in &mut bars {
            let res = if s.rgb_on {
                bar.set_rgb(s.effect, s.r, s.g, s.b)
            } else {
                bar.set_rgb_off()
            };
            if let Err(e) = res {
                err = Some(e);
            }
        }
        if let Some(e) = err {
            self.emit_status(format!("Light bar RGB update failed: {e}"), true);
        } else {
            self.emit_lightbar_snapshot(None);
        }
    }

    fn apply_lightbar_both(&mut self, active_preset: Option<String>) {
        let mut bars = lightbar::find();
        self.lightbar_count = bars.len();
        if bars.is_empty() {
            self.emit_lightbar_snapshot(None);
            return;
        }
        let s = &self.lightbar_state;
        for bar in &mut bars {
            let _ = if s.front_on && s.brightness > 0 {
                bar.set_white(s.brightness, s.kelvin)
            } else {
                bar.set_front_off()
            };
            let _ = if s.rgb_on {
                bar.set_rgb(s.effect, s.r, s.g, s.b)
            } else {
                bar.set_rgb_off()
            };
        }
        self.emit_lightbar_snapshot(active_preset);
    }

    fn apply_lightbar_preset(&mut self, name: &str) {
        let Some(p) = self.lightbar_presets.iter().find(|p| p.name.eq_ignore_ascii_case(name)).cloned() else {
            return;
        };
        self.lightbar_state.front_on = p.front_on;
        self.lightbar_state.brightness = p.brightness;
        self.lightbar_state.kelvin = p.kelvin;
        self.lightbar_state.rgb_on = p.rgb_on;
        self.lightbar_state.effect = p.effect;
        self.lightbar_state.r = p.r;
        self.lightbar_state.g = p.g;
        self.lightbar_state.b = p.b;
        self.apply_lightbar_both(Some(p.name));
    }

    fn appsync_targets(&self, rule_monitor: Option<&str>) -> Vec<usize> {
        if self.monitors.is_empty() {
            return Vec::new();
        }
        let selector = rule_monitor.or(self.appsync_config.target_monitor.as_deref());
        match selector {
            Some("all") => (0..self.monitors.len()).collect(),
            Some(model) => {
                let matched: Vec<usize> = self
                    .monitors
                    .iter()
                    .enumerate()
                    .filter(|(_, m)| m.model.eq_ignore_ascii_case(model))
                    .map(|(i, _)| i)
                    .collect();
                if matched.is_empty() {
                    vec![self.active_monitor.min(self.monitors.len() - 1)]
                } else {
                    matched
                }
            }
            None => vec![self.active_monitor.min(self.monitors.len() - 1)],
        }
    }

    fn poll_appsync(&mut self) {
        if !self.appsync_config.enabled || self.monitors.is_empty() {
            return;
        }
        let (fg, fg_mon, procs) = appsync::running_apps_with_monitor();
        let matched = appsync::match_active_rule_with_foreground(&self.appsync_config, fg.as_deref(), &procs).cloned();
        let matched_name = matched.as_ref().map(|r| r.name.clone());
        if matched_name == self.last_matched_rule {
            return;
        }
        self.last_matched_rule = matched_name.clone();

        let rule_mon = matched.as_ref().and_then(|r| r.monitor.as_deref());
        let mut targets = self.appsync_targets(rule_mon);
        if self.appsync_config.only_when_on_monitor && let Some(fg_dev) = fg_mon {
            let base_fg = fg_dev.split('#').next().unwrap_or(&fg_dev);
            targets.retain(|&i| {
                self.monitors[i]
                    .id
                    .split('#')
                    .next()
                    .unwrap_or(&self.monitors[i].id)
                    .eq_ignore_ascii_case(base_fg)
            });
        }
        match matched {
            Some(rule) => {
                for index in targets {
                    if let Some(profile) = &rule.target_profile {
                        self.apply_profile(index, profile);
                    } else if let Some(mode) = rule.target_mode {
                        self.write(index, "mode", &mode.to_string(), false);
                    }
                }
            }
            None => {
                if let Some(mode) = self.appsync_config.default_mode {
                    let mode_str = mode.to_string();
                    for index in targets {
                        self.write(index, "mode", &mode_str, false);
                    }
                }
            }
        }
        self.emit(WorkerEvent::AppSyncUpdated { config: self.appsync_config.clone(), active_rule: matched_name });
    }

    fn poll_lightbar_automation(&mut self) {
        if self.lightbar_count == 0 {
            return;
        }
        // Auto-Off following monitor screen standby (VCP 0xD6 == 4 or 5).
        if self.lightbar_auto.auto_off == LightBarAutoOff::FollowScreenOff && !self.monitors.is_empty() {
            let screen_off = self.monitors.iter_mut().all(|m| m.get_vcp(0xD6).is_ok_and(|v| matches!(v.current, 4 | 5)));
            if screen_off != self.lightbar_screen_off {
                self.lightbar_screen_off = screen_off;
                if screen_off {
                    for mut bar in lightbar::find() {
                        let _ = bar.off();
                    }
                } else {
                    self.apply_lightbar_both(None);
                }
            }
        }
        if self.lightbar_screen_off {
            return;
        }

        match self.lightbar_auto.mode {
            LightBarAutoMode::None => {}
            LightBarAutoMode::Schedule => {
                let (h, m) = schedule::local_time_hm();
                if let Some(slot) = lightbar::active_schedule_preset(&self.lightbar_auto, h, m) {
                    let preset = slot.preset_name.clone();
                    if self.lightbar_last_auto.as_deref() != Some(&preset) {
                        self.lightbar_last_auto = Some(preset.clone());
                        self.apply_lightbar_preset(&preset);
                    }
                }
            }
            LightBarAutoMode::AppSync => {
                let (fg, procs) = appsync::running_apps();
                let mut hit = None;
                for rule in self.lightbar_auto.app_rules.iter().filter(|r| r.enabled) {
                    let needle = rule.process_match.trim().to_ascii_lowercase();
                    if needle.is_empty() { continue; }
                    if fg.as_deref().is_some_and(|p| p.contains(&needle)) || procs.iter().any(|p| p.contains(&needle)) {
                        hit = Some(rule.preset_name.clone());
                        break;
                    }
                }
                if let Some(preset) = hit
                    && self.lightbar_last_auto.as_deref() != Some(&preset)
                {
                    self.lightbar_last_auto = Some(preset.clone());
                    self.apply_lightbar_preset(&preset);
                }
            }
        }
    }

    fn poll_zenscreen(&mut self) {
        let cfg = &self.zenscreen_cfg;
        if !(cfg.battery_mode || cfg.optimized_charging || cfg.balanced_laptop_battery || cfg.stop_pd_out) {
            return;
        }
        let host = zenscreen::host_power_status();
        for idx in 0..self.monitors.len() {
            if self.monitors[idx].product_line() != ProductLine::Portable {
                continue;
            }
            let mon = &mut self.monitors[idx];
            let batt = mon.get_vcp(0xD5).ok().map(|v| v.current).filter(|&v| v <= 100);
            let pd_in = mon.get_vcp(0xD8).ok().map(|v| v.current);
            let cur_b = mon.get_vcp(0x10).ok().map(|v| v.current);
            let pd_in_caps = mon
                .capabilities()
                .ok()
                .and_then(|c| c.vcp.get(&0xD8).cloned())
                .unwrap_or_default();
            let id = mon.id.clone();
            let rt = self.zenscreen_ctrl.runtime_mut(&id);
            let actions = zenscreen::evaluate_battery_step(cfg, rt, batt, pd_in, &pd_in_caps, cur_b, host);
            for act in actions {
                match act {
                    ZenScreenAction::SetBrightness(v) => { let _ = self.monitors[idx].set_vcp(0x10, v); }
                    ZenScreenAction::SetPdIn(v) => { let _ = self.monitors[idx].set_vcp(0xD8, v); }
                    ZenScreenAction::SetPdOut(v) => { let _ = self.monitors[idx].set_vcp(0xD9, v); }
                }
            }
        }
    }

    fn poll_auto_rotate(&mut self) {
        if !self.auto_rotate_enabled {
            return;
        }
        for idx in 0..self.monitors.len() {
            let (id, conn, line) = {
                let m = &self.monitors[idx];
                (m.id.clone(), m.connector.clone(), m.product_line())
            };
            if !matches!(line, ProductLine::Portable | ProductLine::ProArt) {
                continue;
            }
            let Ok(vcp) = self.monitors[idx].get_vcp(0xAA) else { continue };
            let Some(deg) = os_controls::vcp_aa_to_degrees(vcp.current) else { continue };
            if self.last_orientations.get(&idx) == Some(&deg) {
                continue;
            }
            self.last_orientations.insert(idx, deg);
            if os_controls::rotate_display(&id, conn.as_deref(), deg).is_ok() {
                self.emit_status(format!("Auto-rotated display to {deg}°"), false);
            }
        }
    }

    fn poll_dial_linux(&mut self) {
        #[cfg(target_os = "linux")]
        {
            for mut dev in dial::find() {
                for ev in dev.poll_events() {
                    let dial::DialEvent::OsdOperate(op) = ev;
                    let idx = self.active_monitor.min(self.monitors.len().saturating_sub(1));
                    self.osd_operate(idx, op);
                }
            }
        }
    }
}

fn mode_matches(f: &Feature, reading: &Reading, input: &str) -> bool {
    let input = input.trim();
    if reading.selected.as_deref().is_some_and(|s| s.eq_ignore_ascii_case(input)) {
        return true;
    }
    if input.eq_ignore_ascii_case("srgb") && reading.selected.as_deref() == Some("srgb-cal") {
        return true;
    }
    asusdisplay::parse_number(input)
        .and_then(|n| u16::try_from(n).ok())
        .is_some_and(|raw| (reading.current & f.mask) == (raw & f.mask))
}

fn check_interrupt(
    index: usize,
    cmd_rx: &mpsc::Receiver<WorkerCommand>,
    pending: &mut VecDeque<WorkerCommand>,
) -> bool {
    coalesce(cmd_rx, pending);
    pending.iter().any(|c| match c {
        WorkerCommand::Shutdown | WorkerCommand::Discover { .. } => true,
        WorkerCommand::Write { index: i, key, .. }
            if *i == index && matches!(*key, "mode" | "color-temp" | "reset") =>
        {
            true
        }
        WorkerCommand::ApplyProfile { index: i, .. } if *i == index => true,
        _ => false,
    })
}

fn has_pending_write(index: usize, key: &str, pending: &VecDeque<WorkerCommand>) -> bool {
    pending.iter().any(|c| match c {
        WorkerCommand::Write { index: i, key: k, .. } => *i == index && *k == key,
        WorkerCommand::StepBrightness { index: i, .. } => *i == index && key == "brightness",
        _ => false,
    })
}

fn coalesce(rx: &mpsc::Receiver<WorkerCommand>, pending: &mut VecDeque<WorkerCommand>) {
    pending.extend(rx.try_iter());
    let mut out: VecDeque<WorkerCommand> = VecDeque::with_capacity(pending.len());
    for cmd in pending.drain(..) {
        if let WorkerCommand::Write { index, key, .. } = &cmd
            && let Some(pos) = out.iter().position(|c| matches!(c, WorkerCommand::Write { index: i, key: k, .. } if i == index && k == key))
        {
            out.remove(pos);
        }
        out.push_back(cmd);
    }
    *pending = out;
}

pub fn spawn_worker(
    sleep_multiplier: f64,
    auto_rotate: bool,
    mode_sync: bool,
    idle_dim_minutes: u16,
    idle_dim_level: u16,
    appsync_poll_ms: u64,
    auto_check_updates: bool,
) -> (WorkerHandle, async_channel::Receiver<WorkerEvent>) {
    let (cmd_tx, cmd_rx) = mpsc::channel::<WorkerCommand>();
    let (ev_tx, ev_rx) = async_channel::unbounded::<WorkerEvent>();

    let _ = thread::Builder::new().name("asusdisplay-worker".into()).spawn(move || {
        let mut state = WorkerState::new(
            ev_tx,
            sleep_multiplier,
            auto_rotate,
            mode_sync,
            idle_dim_minutes,
            idle_dim_level,
            appsync_poll_ms,
            auto_check_updates,
        );
        state.send_initial_state();

        let mut pending: VecDeque<WorkerCommand> = VecDeque::new();
        let mut last_appsync = Instant::now();
        let mut last_schedule = Instant::now();
        let mut last_idle_check = Instant::now();
        let mut last_rotate = Instant::now();
        let mut last_display_check = Instant::now();
        let mut last_peripheral_poll = Instant::now();
        let mut last_update_check = Instant::now();

        loop {
            coalesce(&cmd_rx, &mut pending);
            let cmd = match pending.pop_front() {
                Some(cmd) => Some(cmd),
                None if state.prewarm_next() => None,
                None => match cmd_rx.recv_timeout(Duration::from_millis(250)) {
                    Ok(c) => {
                        pending.push_back(c);
                        continue;
                    }
                    Err(mpsc::RecvTimeoutError::Timeout) => None,
                    Err(mpsc::RecvTimeoutError::Disconnected) => break,
                },
            };

            if let Some(cmd) = cmd {
                match cmd {
                    WorkerCommand::Discover { fresh } => {
                        state.retried.clear();
                        state.discover(fresh);
                    }
                    WorkerCommand::LoadMonitor { index } => {
                        if !state.loaded.contains(&index) {
                            state.load_monitor(index);
                        }
                    }
                    WorkerCommand::Write { index, key, input, force } => {
                        state.write_with_interrupt(index, key, &input, force, Some((&cmd_rx, &mut pending)));
                    }
                    WorkerCommand::StepBrightness { index, mut delta } => {
                        pending.retain(|c| match c {
                            WorkerCommand::StepBrightness { index: i, delta: d } if *i == index => {
                                delta = delta.saturating_add(*d);
                                false
                            }
                            _ => true,
                        });
                        state.step_brightness(index, delta);
                    }
                    WorkerCommand::ExecuteHotkey { action, target_under_cursor } => {
                        state.execute_hotkey(action, target_under_cursor);
                    }
                    WorkerCommand::OsdOperate { index, op } => state.osd_operate(index, op),
                    WorkerCommand::CompareHold { index, active } => state.compare_hold(index, active),
                    WorkerCommand::CommitCompareBaseline { index } => state.commit_compare_baseline(index),
                    WorkerCommand::SetModeSync { enabled } => state.mode_sync = enabled,
                    WorkerCommand::SaveProfile { index, name } => state.save_profile(index, name),
                    WorkerCommand::ApplyProfile { index, name } => state.apply_profile(index, &name),
                    WorkerCommand::DeleteProfile { name } => state.delete_profile(&name),
                    WorkerCommand::ExportProfile { name, path, dwc_format } => state.export_profile(&name, path, dwc_format),
                    WorkerCommand::ImportProfile { path } => state.import_profile(path),
                    WorkerCommand::SaveAppSyncConfig { config } => state.save_appsync_config(config),
                    WorkerCommand::RefreshInstalledApps => {
                        state.emit(WorkerEvent::InstalledAppsUpdated { apps: appsync::discover_installed_apps() });
                    }
                    WorkerCommand::SaveScheduleConfig { config } => state.save_schedule_config(config),
                    WorkerCommand::SetSleepMultiplier { multiplier } => {
                        state.sleep_multiplier = if multiplier.is_finite() && multiplier > 0.0 { multiplier } else { 1.0 };
                        state.discover(false);
                    }
                    WorkerCommand::SetIdleDim { minutes, level } => {
                        state.idle_dim_minutes = minutes;
                        state.idle_dim_level = level.min(100);
                        if minutes == 0 {
                            state.restore_idle_brightness();
                        }
                    }
                    WorkerCommand::SetAppSyncPollMs { poll_ms } => {
                        state.appsync_poll_ms = poll_ms.clamp(500, 60_000);
                    }
                    WorkerCommand::DaemonCli { req, reply_tx } => {
                        let reply = state.handle_daemon_cli(req);
                        let _ = reply_tx.send(reply);
                    }
                    WorkerCommand::SetActiveMonitor { index } => state.active_monitor = index,
                    WorkerCommand::SetAutoRotate { enabled } => {
                        state.auto_rotate_enabled = enabled;
                        state.last_orientations.clear();
                    }
                    WorkerCommand::GenerateReport { index } => state.generate_report(index),
                    WorkerCommand::CheckFirmware { index } => state.check_firmware(index),
                    WorkerCommand::DownloadFirmware { url, dest_dir } => match firmware::download_update(&url, &dest_dir) {
                        Ok(p) => state.emit_status(format!("Downloaded firmware to {}", p.display()), false),
                        Err(e) => state.emit_status(format!("Firmware download failed: {e}"), true),
                    },
                    WorkerCommand::FetchColorReport { index } => state.fetch_color_report(index),
                    WorkerCommand::SaveColorReportHtml { report, path } => match color_report::save_html_report(&report, &path) {
                        Ok(()) => state.emit_status(format!("Saved color report to {}", path.display()), false),
                        Err(e) => state.emit_status(format!("Failed to save report: {e}"), true),
                    },
                    WorkerCommand::RefreshIccProfiles => {
                        state.emit(WorkerEvent::IccProfilesUpdated { profiles: icc::list_installed_profiles() });
                    }
                    WorkerCommand::InstallIccProfile { path } => match icc::install_icc_profile(&path) {
                        Ok(dest) => {
                            state.emit(WorkerEvent::IccProfilesUpdated { profiles: icc::list_installed_profiles() });
                            state.emit_status(format!("Installed ICC profile {}", dest.display()), false);
                        }
                        Err(e) => state.emit_status(format!("ICC install failed: {e}"), true),
                    },
                    WorkerCommand::LaunchProArtCalibration { index } => {
                        if let Some(m) = state.monitors.get(index) {
                            let sn = m.edid.as_ref().and_then(|e| e.serial.as_deref());
                            match icc::launch_proart_calibration(&m.model, sn, None) {
                                Ok(msg) => state.emit_status(msg, false),
                                Err(e) => state.emit_status(e, true),
                            }
                        }
                    }
                    WorkerCommand::RefreshDial => state.refresh_dial(),
                    WorkerCommand::SetDialMode { mode } => {
                        if let Some(mut d) = dial::find().into_iter().next() {
                            if let Err(e) = d.set_mode(mode) {
                                state.emit_status(format!("Dial mode change failed: {e}"), true);
                            } else {
                                if mode == DialMode::CaliContrO
                                    && let Some(m) = state.monitors.get_mut(state.active_monitor)
                                {
                                    let _ = dial::claim_monitor_dial(m);
                                }
                                state.refresh_dial();
                            }
                        }
                    }
                    WorkerCommand::SetDialVibration { on } => {
                        if let Some(mut d) = dial::find().into_iter().next() {
                            if let Err(e) = d.set_vibration(on) {
                                state.emit_status(format!("Dial haptic toggle failed: {e}"), true);
                            } else {
                                state.refresh_dial();
                            }
                        }
                    }
                    WorkerCommand::RefreshOsInfo => state.emit_os_info(),
                    WorkerCommand::SetOsHdr { index, enable } => {
                        if let Some(m) = state.monitors.get(index) {
                            match os_controls::set_hdr(&m.id, enable) {
                                Ok(()) => state.emit_os_info(),
                                Err(e) => state.emit_status(e, true),
                            }
                        }
                    }
                    WorkerCommand::RotateDisplay { index, degrees } => {
                        if let Some(m) = state.monitors.get(index) {
                            match os_controls::rotate_display(&m.id, m.connector.as_deref(), degrees) {
                                Ok(()) => state.emit_os_info(),
                                Err(e) => state.emit_status(e, true),
                            }
                        }
                    }
                    WorkerCommand::SetTaskbarAutoHide { enable } => match os_controls::set_taskbar_autohide(enable) {
                        Ok(()) => state.emit_os_info(),
                        Err(e) => state.emit_status(e, true),
                    },
                    WorkerCommand::SetOsThemes { system_light, app_light } => {
                        let r1 = os_controls::set_system_light_theme(system_light);
                        let r2 = os_controls::set_app_light_theme(app_light);
                        if let Err(e) = r1.and(r2) {
                            state.emit_status(e, true);
                        } else {
                            state.emit_os_info();
                        }
                    }
                    WorkerCommand::SaveMultiFrameConfig { config } => {
                        match multiframe::save_config(&config) {
                            Ok(()) => {
                                state.multiframe_cfg = config.clone();
                                state.emit(WorkerEvent::MultiFrameUpdated { config });
                            }
                            Err(e) => state.emit_status(format!("Couldn't save MultiFrame: {e}"), true),
                        }
                    }
                    WorkerCommand::SnapActiveZone { display_idx, layout, zone } => {
                        let displays = os_controls::query_displays();
                        if let Some(d) = displays.get(display_idx) {
                            match multiframe::snap_active_zone(d.work_area, layout, zone) {
                                Ok(_) => state.emit_status(format!("Snapped window to {} zone {}", multiframe::layout_name(layout), zone + 1), false),
                                Err(e) => state.emit_status(e, true),
                            }
                        }
                    }
                    WorkerCommand::SaveZenScreenConfig { config } => {
                        match zenscreen::save_config(&config) {
                            Ok(()) => {
                                state.zenscreen_cfg = config.clone();
                                state.emit(WorkerEvent::ZenScreenUpdated { config });
                                state.poll_zenscreen();
                            }
                            Err(e) => state.emit_status(format!("Couldn't save ZenScreen settings: {e}"), true),
                        }
                    }
                    WorkerCommand::RefreshLightBar => state.refresh_lightbar(),
                    WorkerCommand::SetLightBarPower { on } => {
                        state.lightbar_state.front_on = on;
                        state.lightbar_state.rgb_on = on && state.lightbar_state.rgb_on;
                        state.apply_lightbar_both(None);
                    }
                    WorkerCommand::SetLightBarBrightness { level } => {
                        state.lightbar_state.front_on = level > 0;
                        state.lightbar_state.brightness = level.min(100);
                        state.apply_lightbar_front();
                    }
                    WorkerCommand::SetLightBarFront { on, brightness, kelvin } => {
                        state.lightbar_state.front_on = on && brightness > 0;
                        state.lightbar_state.brightness = brightness.min(100);
                        state.lightbar_state.kelvin = kelvin.clamp(2700, 6500);
                        state.apply_lightbar_front();
                    }
                    WorkerCommand::SetLightBarRgb { on, effect, r, g, b } => {
                        state.lightbar_state.rgb_on = on;
                        state.lightbar_state.effect = effect;
                        state.lightbar_state.r = r;
                        state.lightbar_state.g = g;
                        state.lightbar_state.b = b;
                        state.apply_lightbar_rgb();
                    }
                    WorkerCommand::ApplyLightBarPreset { name } => state.apply_lightbar_preset(&name),
                    WorkerCommand::SaveLightBarPreset { name } => {
                        let s = &state.lightbar_state;
                        if let Some(p) = state.lightbar_presets.iter_mut().find(|p| p.name.eq_ignore_ascii_case(&name)) {
                            p.front_on = s.front_on;
                            p.brightness = s.brightness;
                            p.kelvin = s.kelvin;
                            p.rgb_on = s.rgb_on;
                            p.effect = s.effect;
                            p.r = s.r;
                            p.g = s.g;
                            p.b = s.b;
                        }
                        if let Err(e) = lightbar::save_presets_for(s.serial.as_deref(), &state.lightbar_presets) {
                            state.emit_status(format!("Couldn't save preset: {e}"), true);
                        } else {
                            state.emit_lightbar_snapshot(Some(name.clone()));
                            state.emit_status(format!("Updated Light Bar preset \"{name}\""), false);
                        }
                    }
                    WorkerCommand::ResetLightBarPreset { name } => {
                        if let Some(def) = lightbar::default_presets().into_iter().find(|p| p.name.eq_ignore_ascii_case(&name))
                            && let Some(p) = state.lightbar_presets.iter_mut().find(|p| p.name.eq_ignore_ascii_case(&name))
                        {
                            *p = def;
                            let _ = lightbar::save_presets_for(state.lightbar_state.serial.as_deref(), &state.lightbar_presets);
                            state.apply_lightbar_preset(&name);
                        }
                    }
                    WorkerCommand::SaveLightBarAutoConfig { config } => {
                        match lightbar::save_auto_config(&config) {
                            Ok(()) => {
                                state.lightbar_auto = config;
                                state.lightbar_last_auto = None;
                                state.emit_lightbar_snapshot(None);
                            }
                            Err(e) => state.emit_status(format!("Couldn't save Light Bar automation: {e}"), true),
                        }
                    }
                    WorkerCommand::CheckForUpdate { manual } => {
                        last_update_check = Instant::now();
                        state.spawn_update_check(manual, None);
                    }
                    WorkerCommand::ApplyUpdate { info } => state.spawn_update_apply(info),
                    WorkerCommand::SetAutoCheckUpdates { enabled } => state.auto_check_updates = enabled,
                    WorkerCommand::Shutdown => {
                        state.restore_idle_brightness();
                        break;
                    }
                }
            }

            let appsync_interval = Duration::from_millis(state.appsync_poll_ms.clamp(500, 60_000));
            if last_appsync.elapsed() >= appsync_interval {
                last_appsync = Instant::now();
                state.poll_appsync();
            }
            if last_schedule.elapsed() >= Duration::from_secs(15) {
                last_schedule = Instant::now();
                state.poll_schedule();
            }
            if state.idle_dim_minutes > 0 && last_idle_check.elapsed() >= Duration::from_secs(2) {
                last_idle_check = Instant::now();
                state.poll_idle_dim();
            }
            if cfg!(windows) && pending.is_empty() && last_display_check.elapsed() >= Duration::from_secs(5) {
                last_display_check = Instant::now();
                state.check_displays();
            }
            if last_rotate.elapsed() >= Duration::from_secs(3) {
                last_rotate = Instant::now();
                state.poll_auto_rotate();
            }
            if last_peripheral_poll.elapsed() >= Duration::from_secs(5) {
                last_peripheral_poll = Instant::now();
                state.poll_lightbar_automation();
                state.poll_zenscreen();
            }
            if state.auto_check_updates && last_update_check.elapsed() >= Duration::from_secs(6 * 3600) {
                last_update_check = Instant::now();
                state.spawn_update_check(false, None);
            }
            state.poll_dial_linux();
        }
    });

    (WorkerHandle { cmd_tx }, ev_rx)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn choice(raw: u16, name: &str) -> Choice {
        Choice { raw, name: name.into(), label: name.into() }
    }

    #[test]
    fn declared_choices_filter() {
        let all = [choice(0, "off"), choice(1, "red-dot"), choice(7, "blue-dot"), choice(0x0F00, "dp1-b"), choice(0x05FF, "srgb")];
        let names = |d: &[u16]| declared_choices(&all, Some(d)).into_iter().map(|c| c.name).collect::<Vec<_>>();
        assert_eq!(names(&[1, 7]), ["red-dot", "blue-dot"]);
        assert_eq!(names(&[0x0F]), ["dp1-b"]);
        assert_eq!(names(&[0x05]), ["srgb"]);
        assert_eq!(declared_choices(&all, Some(&[0x42])).len(), all.len());
        assert_eq!(declared_choices(&all, None).len(), all.len());
    }

    #[test]
    fn coalesce_keeps_last_write_per_setting() {
        let (tx, rx) = mpsc::channel();
        let w = |key, input: &str| WorkerCommand::Write { index: 0, key, input: input.into(), force: false };
        for cmd in [w("brightness", "10"), w("contrast", "5"), w("brightness", "40"), WorkerCommand::RefreshLightBar] {
            tx.send(cmd).unwrap();
        }
        let mut pending = VecDeque::new();
        coalesce(&rx, &mut pending);
        let got: Vec<String> = pending
            .iter()
            .map(|c| match c {
                WorkerCommand::Write { key, input, .. } => format!("{key}={input}"),
                _ => "other".into(),
            })
            .collect();
        assert_eq!(got, ["contrast=5", "brightness=40", "other"]);
    }

    #[test]
    fn interrupt_preempts_stale_reloads_and_tracks_pending_writes() {
        let (tx, rx) = mpsc::channel();
        let mut pending = VecDeque::new();

        tx.send(WorkerCommand::Write { index: 0, key: "brightness", input: "65".into(), force: false }).unwrap();
        assert!(!check_interrupt(0, &rx, &mut pending));
        assert!(has_pending_write(0, "brightness", &pending));
        assert!(!has_pending_write(0, "contrast", &pending));

        tx.send(WorkerCommand::Write { index: 0, key: "mode", input: "fps".into(), force: false }).unwrap();
        assert!(check_interrupt(0, &rx, &mut pending));
        assert!(!check_interrupt(1, &rx, &mut pending));
    }
}
