//! Cached USB HID peripherals (Light Bar, CaliContrO Dial), firmware, color reports, ICC, OS controls, and updater.

use std::{path::Path, thread, time::Duration};
use asusdisplay::{color_report, dial::{self, DialMode}, firmware, icc, lightbar, multiframe, os_controls::{self, DisplayOsInfo}, updater::{self, ApplyOutcome, UpdateInfo}};
use crate::worker::{WorkerState, monitor_ops::display_signature, protocol::{LightBarCmd, LightBarSnapshot, OsCmd, ProArtCmd, UpdateCmd, WorkerEvent}};

#[derive(Clone, Copy)]
enum LbTarget { Front, Rgb, Both }

impl WorkerState {
    fn emit_res(&self, res: asusdisplay::Result<String>, pfx: &str) { match res { Ok(m) => self.emit_status(m, false), Err(e) => self.emit_status(if pfx.is_empty() { e } else { format!("{pfx}: {e}") }, true) } }
    fn finish_os(&mut self, res: asusdisplay::Result<()>) { match res { Ok(()) => self.emit_os_info(), Err(e) => self.emit_status(e, true) } }

    pub(crate) fn handle_lightbar_cmd(&mut self, cmd: LightBarCmd) {
        use LightBarCmd as L;
        let s = &mut self.lightbar_state;
        match cmd {
            L::Refresh => self.refresh_lightbar(),
            L::SetPower { on } => { (s.front_on, s.rgb_on) = (on, on && s.rgb_on); self.apply_lightbar(LbTarget::Both, None); }
            L::SetBrightness { level } => { (s.front_on, s.brightness) = (level > 0, level.min(100)); self.apply_lightbar(LbTarget::Front, None); }
            L::SetFront { on, brightness, kelvin } => { (s.front_on, s.brightness, s.kelvin) = (on && brightness > 0, brightness.min(100), kelvin.clamp(2700, 6500)); self.apply_lightbar(LbTarget::Front, None); }
            L::SetRgb { on, effect, r, g, b } => { (s.rgb_on, s.effect, s.r, s.g, s.b) = (on, effect, r, g, b); self.apply_lightbar(LbTarget::Rgb, None); }
            L::ApplyPreset { name } => self.apply_lightbar_preset(&name),
            L::SavePreset { name } => {
                let (zones, serial) = (self.lightbar_state.zones, self.lightbar_state.serial.clone());
                if let Some(p) = self.lightbar_presets.iter_mut().find(|p| p.name.eq_ignore_ascii_case(&name)) { p.zones = zones; }
                match lightbar::save_presets_for(serial.as_deref(), &self.lightbar_presets) { Ok(()) => { self.emit_lightbar_snapshot(Some(name.clone())); self.emit_status(format!("Updated Light Bar preset \"{name}\""), false); } Err(e) => self.emit_status(format!("Couldn't save preset: {e}"), true) }
            }
            L::ResetPreset { name } => if let Some(def) = lightbar::default_presets().into_iter().find(|p| p.name.eq_ignore_ascii_case(&name)) && let Some(p) = self.lightbar_presets.iter_mut().find(|p| p.name.eq_ignore_ascii_case(&name)) {
                *p = def; let _ = lightbar::save_presets_for(self.lightbar_state.serial.as_deref(), &self.lightbar_presets); self.apply_lightbar_preset(&name);
            },
        }
    }

    pub(crate) fn handle_proart_cmd(&mut self, cmd: ProArtCmd) {
        use ProArtCmd as P;
        match cmd {
            P::FetchColorReport { index } => if let Some(m) = self.monitors.get(index) {
                let Some(sn) = m.edid.as_ref().and_then(|e| e.serial.as_deref()) else { return self.emit_status("Monitor serial number missing from EDID", true); };
                match color_report::fetch_factory_report(sn) { Ok(report) => { self.emit_status(format!("Loaded factory report for {}", report.model), false); self.emit(WorkerEvent::ColorReportLoaded { index, report }); } Err(e) => self.emit_status(format!("Color report unavailable: {e}"), true) }
            },
            P::SaveColorReportHtml { report, path } => self.emit_res(color_report::save_html_report(&report, &path).map(|()| format!("Saved color report to {}", path.display())), "Failed to save report"),
            P::RefreshIccProfiles => self.emit(WorkerEvent::IccProfilesUpdated { profiles: icc::list_installed_profiles() }),
            P::InstallIccProfile { path } => match icc::install_icc_profile(&path) { Ok(d) => { self.emit(WorkerEvent::IccProfilesUpdated { profiles: icc::list_installed_profiles() }); self.emit_status(format!("Installed ICC profile {}", d.display()), false); } Err(e) => self.emit_status(format!("ICC install failed: {e}"), true) },
            P::LaunchCalibration { index } => if let Some(m) = self.monitors.get(index) { self.emit_res(icc::launch_proart_calibration(&m.model, m.edid.as_ref().and_then(|e| e.serial.as_deref()), None), ""); },
            P::RefreshDial => self.refresh_dial(),
            P::SetDialMode { mode } => if self.with_dial("Dial mode change failed", |d| d.set_mode(mode)) && mode == DialMode::CaliContrO && let Some(m) = self.monitors.get_mut(self.active_monitor) { let _ = dial::claim_monitor_dial(m); },
            P::SetDialVibration { on } => { let _ = self.with_dial("Dial haptic toggle failed", |d| d.set_vibration(on)); }
        }
    }

    pub(crate) fn handle_os_cmd(&mut self, cmd: OsCmd) {
        use OsCmd as O;
        match cmd {
            O::RefreshInfo => self.emit_os_info(),
            O::SetHdr { index, enable } => if let Some(m) = self.monitors.get(index) { match os_controls::set_hdr(&m.id, enable) { Ok(()) => { self.emit_os_info(); if self.loaded.contains(&index) { thread::sleep(Duration::from_millis(250)); self.load_monitor(index); } } Err(e) => self.emit_status(e, true) } },
            O::RotateDisplay { index, degrees } => if let Some(m) = self.monitors.get(index) { let r = os_controls::rotate_display(&m.id, m.connector.as_deref(), degrees); self.finish_os(r); },
            O::SetTaskbarAutoHide { enable } => self.finish_os(os_controls::set_taskbar_autohide(enable)),
            O::SetThemes { system_light, app_light } => self.finish_os(os_controls::set_os_theme(system_light, app_light)),
            O::SnapActiveZone { display_idx, layout, zone } => if let Some(d) = os_controls::query_displays().get(display_idx) { self.emit_res(multiframe::snap_active_zone(d.work_area, layout, zone).map(|_| format!("Snapped window to {} zone {}", multiframe::layout_name(layout), zone + 1)), ""); },
        }
    }

    pub(crate) fn handle_update_cmd(&mut self, cmd: UpdateCmd) { match cmd { UpdateCmd::Check { manual } => self.spawn_update_check(manual, None), UpdateCmd::Apply { info } => self.spawn_update_apply(*info), UpdateCmd::SetAutoCheck { enabled } => self.auto_check_updates = enabled } }
    pub(crate) fn emit_os_info(&mut self) { self.emit_os_info_from(os_controls::query_displays()); }
    pub(crate) fn emit_os_info_from(&mut self, displays: Vec<DisplayOsInfo>) { self.display_sig = display_signature(&displays); self.os_displays = displays.clone(); self.emit(WorkerEvent::OsInfoUpdated { displays, themes: os_controls::get_os_themes(), taskbar_autohide: os_controls::get_taskbar_autohide().ok() }); }

    pub(crate) fn check_firmware(&mut self, index: usize) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        match firmware::check_monitor(m) { Ok(r) => { self.emit_status(if r.up_to_date { format!("{} firmware is up to date", r.model) } else { format!("Firmware update available for {}", r.model) }, false); self.emit(WorkerEvent::FirmwareChecked { index, result: r }); } Err(e) => self.emit_status(format!("Firmware check failed: {e}"), true) }
    }
    pub(crate) fn download_firmware(&self, url: &str, dest_dir: &Path) { self.emit_res(firmware::download_update(url, dest_dir).map(|p| format!("Downloaded firmware to {}", p.display())), "Firmware download failed"); }

    pub(crate) fn emit_lightbar_snapshot(&self, active_preset: Option<String>) {
        let count = self.lightbar_devs.len();
        self.emit(WorkerEvent::LightBarLoaded { snapshot: (count > 0).then(|| LightBarSnapshot { state: self.lightbar_state.clone(), count, presets: self.lightbar_presets.clone(), auto_config: self.lightbar_auto.clone(), active_preset }) });
    }
    fn sync_lightbar_from_devs(&mut self) { if let Some(first) = self.lightbar_devs.first_mut() { self.lightbar_state = first.read_hw_state(); self.lightbar_presets = lightbar::load_presets_for(self.lightbar_state.serial.as_deref()); } self.emit_lightbar_snapshot(None); }
    pub(crate) fn refresh_lightbar(&mut self) { self.lightbar_devs = lightbar::find(); self.sync_lightbar_from_devs(); }

    fn apply_lightbar(&mut self, target: LbTarget, active_preset: Option<String>) {
        if self.lightbar_devs.is_empty() { self.lightbar_devs = lightbar::find(); }
        if self.lightbar_devs.is_empty() { self.emit_lightbar_snapshot(None); return self.emit_status("Light bar not found", true); }
        let z = self.lightbar_state.zones;
        let write_all = |devs: &mut [lightbar::LightBar]| devs.iter_mut().try_for_each(|bar| match target {
            LbTarget::Front => if z.front_on && z.brightness > 0 { bar.set_white(z.brightness, z.kelvin) } else { bar.set_front_off() },
            LbTarget::Rgb => if z.rgb_on { bar.set_rgb(z.effect, z.r, z.g, z.b) } else { bar.set_rgb_off() },
            LbTarget::Both => bar.apply_zones(&z),
        });
        if write_all(&mut self.lightbar_devs).is_err() {
            self.lightbar_devs = lightbar::find();
            if self.lightbar_devs.is_empty() { self.emit_lightbar_snapshot(None); return self.emit_status("Light bar disconnected", true); }
            if let Err(e) = write_all(&mut self.lightbar_devs) { self.lightbar_devs.clear(); self.emit_lightbar_snapshot(None); return self.emit_status(format!("Light bar update failed: {e}"), true); }
        }
        self.emit_lightbar_snapshot(active_preset);
    }

    pub(crate) fn apply_lightbar_both(&mut self, preset: Option<String>) { self.apply_lightbar(LbTarget::Both, preset); }
    pub(crate) fn apply_lightbar_preset(&mut self, name: &str) { if let Some(p) = self.lightbar_presets.iter().find(|p| p.name.eq_ignore_ascii_case(name)).cloned() { self.lightbar_state.zones = p.zones; self.apply_lightbar(LbTarget::Both, Some(p.name)); } }

    pub(crate) fn refresh_dial(&mut self) { self.dial_dev = dial::find().into_iter().next(); let info = self.dial_dev.as_mut().and_then(|d| d.info().ok()); if info.is_none() { self.dial_dev = None; } self.emit(WorkerEvent::DialUpdated { info }); }

    fn with_dial(&mut self, label: &str, mut op: impl FnMut(&mut dial::DialDevice) -> asusdisplay::Result<()>) -> bool {
        if self.dial_dev.is_none() { self.dial_dev = dial::find().into_iter().next(); }
        let Some(dev) = self.dial_dev.as_mut() else { return false };
        if op(dev).is_err() {
            self.dial_dev = dial::find().into_iter().next();
            let Some(fresh) = self.dial_dev.as_mut() else { self.emit(WorkerEvent::DialUpdated { info: None }); return false; };
            if let Err(e) = op(fresh) { self.dial_dev = None; self.emit(WorkerEvent::DialUpdated { info: None }); self.emit_status(format!("{label}: {e}"), true); return false; }
        }
        let info = self.dial_dev.as_mut().and_then(|d| d.info().ok()); self.emit(WorkerEvent::DialUpdated { info }); true
    }

    pub(crate) fn poll_peripheral_reconnect(&mut self) {
        if self.lightbar_devs.is_empty() { let found = lightbar::find(); if !found.is_empty() { self.lightbar_devs = found; self.sync_lightbar_from_devs(); } }
        if self.dial_dev.is_none() && let Some(mut dev) = dial::find().into_iter().next() && let Ok(info) = dev.info() { self.dial_dev = Some(dev); self.emit(WorkerEvent::DialUpdated { info: Some(info) }); }
    }

    pub(crate) fn poll_dial_linux(&mut self) {
        #[cfg(target_os = "linux")]
        {
            let mut ops = Vec::new();
            if let Some(dev) = self.dial_dev.as_mut() { while let Some(dial::DialEvent::OsdOperate(op)) = dev.poll_event() { ops.push(op); } }
            if !ops.is_empty() && !self.monitors.is_empty() { let idx = self.active_monitor.min(self.monitors.len() - 1); for op in ops { self.osd_operate(idx, op); } }
        }
    }

    fn spawn_updater(&self, f: impl FnOnce(async_channel::Sender<WorkerEvent>) + Send + 'static) -> std::io::Result<()> {
        let tx = self.ev_tx.clone(); thread::Builder::new().name("asusdisplay-updater".into()).spawn(move || f(tx)).map(|_| ())
    }

    pub(crate) fn spawn_update_check(&self, manual: bool, delay: Option<Duration>) {
        let res = self.spawn_updater(move |tx| {
            if let Some(d) = delay { thread::sleep(d); }
            match updater::check_for_update() {
                Ok(info) => { let _ = tx.try_send(WorkerEvent::UpdateChecked { info, manual }); }
                Err(e) if manual => { let _ = tx.try_send(WorkerEvent::StatusMessage { message: format!("Update check failed: {e}"), is_error: true }); }
                Err(_) => {}
            }
        });
        if let Err(e) = res && manual { self.emit_status(format!("Update check failed: {e}"), true); }
    }

    fn spawn_update_apply(&self, info: UpdateInfo) {
        self.emit(WorkerEvent::UpdateApplying { status: format!("Downloading {}…", info.tag) });
        let res = self.spawn_updater(move |tx| {
            let ev = match updater::download_and_apply(&info, true, false) {
                Ok(ApplyOutcome::Restarting(message)) => WorkerEvent::UpdateRestarting { message },
                Ok(ApplyOutcome::ManualRequired { message, url }) => WorkerEvent::UpdateManualRequired { message, url },
                Err(error) => WorkerEvent::UpdateApplyFailed { error },
            };
            let _ = tx.try_send(ev);
        });
        if let Err(e) = res { self.emit(WorkerEvent::UpdateApplyFailed { error: e.to_string() }); }
    }
}
