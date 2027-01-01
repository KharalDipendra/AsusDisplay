//! DDC/CI monitor discovery, feature read/write, batch `0xFD` toggles, hotkeys, compare mode, profiles, and daemon CLI.

use std::{collections::{HashMap, VecDeque}, path::PathBuf, sync::mpsc::Receiver, thread, time::Duration};
use asusdisplay::{
    Feature, Kind, Monitor, ProductLine, Reading, Vcp, os_controls, profiles,
    daemon_ipc::{DaemonItem, DaemonMonitorInfo, DaemonMonitorStatus, DaemonReply, DaemonRequest},
    hotkeys_config::HotkeyAction, protocol::sanitize_sleep_multiplier,
};
use crate::state::daemon::same_display_id;
use crate::worker::{WorkerState, check_interrupt, has_pending_write, mode_matches, protocol::{BaselineValue, FeatureState, MonitorCmd, MonitorInfo, ProfileCmd, WorkerCommand, WorkerEvent, declared_choices}};

fn is_syncable_picture_key(k: &str) -> bool {
    matches!(k, "mode" | "color-space" | "brightness" | "contrast" | "sharpness" | "saturation" | "hue" | "color-temp" | "red" | "green" | "blue" | "gamma" | "blue-light" | "shadow-boost" | "dynamic-dimming" | "ascr" | "od" | "offset-red" | "offset-green" | "offset-blue" | "signal" | "backlight" | "input-range" | "rest-reminder" | "reset")
}
pub(crate) fn display_signature(displays: &[os_controls::DisplayOsInfo]) -> Vec<(String, u32, u32)> { displays.iter().map(|d| (d.id.clone(), d.width, d.height)).collect() }
fn declared(m: &mut Monitor, code: u8) -> Option<Vec<u16>> { m.capabilities().ok().and_then(|c| c.values(code).map(|s| s.to_vec())) }

fn daemon_feat_item(m: &Monitor, f: &Feature, text: String, with_group: bool, error: Option<String>) -> DaemonItem {
    DaemonItem { model: m.model.clone(), id: m.id.clone(), text, key: Some(f.key.into()), label: Some(f.label.into()), group: with_group.then(|| f.group.into()), code: Some(format!("0x{:02X}", f.code)), error, ..Default::default() }
}
fn daemon_item(m: &Monitor, f: &Feature, r: Reading) -> DaemonItem {
    let mut item = daemon_feat_item(m, f, r.text, true, None);
    (item.current, item.max, item.unavailable, item.on, item.selected) = (Some(r.current), Some(r.max), Some(r.unavailable), r.on, r.selected);
    item
}

impl WorkerState {
    pub(crate) fn handle_monitor_cmd(&mut self, cmd: MonitorCmd, rx: &Receiver<WorkerCommand>, pending: &mut VecDeque<WorkerCommand>) {
        use MonitorCmd as M;
        match cmd {
            M::Discover { fresh } => { self.retried.clear(); self.discover(fresh); }
            M::Load { index } => if !self.loaded.contains(&index) { self.load_monitor(index); },
            M::SetActive { index } => self.active_monitor = index,
            M::Write { index, key, input, force } => if let Some(b) = self.take_toggle_batch(index, key, &input, force, pending) { self.write_toggle_batch(index, &b); } else { self.write_with_interrupt(index, key, &input, force, false, Some((rx, pending))); },
            M::WriteAutoKeep { index, key, input, force } => self.write_and_keep(index, key, &input, force),
            M::StepBrightness { index, mut delta } => {
                while let Some(WorkerCommand::Monitor(M::StepBrightness { index: i, delta: d })) = pending.front() { if *i != index { break; } delta = delta.saturating_add(*d); pending.pop_front(); }
                self.step_feature(index, "brightness", delta, true);
            }
            M::ExecuteHotkey { action, target_under_cursor } => self.execute_hotkey(action, target_under_cursor),
            M::OsdOperate { index, op } => { self.osd_operate(index, op); }
            M::CompareHold { index, active } => self.compare_hold(index, active),
            M::CommitCompareBaseline { index } => self.commit_compare_baseline(index, true),
            M::RevertCompareBaseline { index } => self.revert_compare_baseline(index),
            M::RevertAllAndShutdown => self.revert_all_and_shutdown(),
            M::SetModeSync { enabled } => self.mode_sync = enabled,
            M::SetSleepMultiplier { multiplier } => { self.sleep_multiplier = sanitize_sleep_multiplier(multiplier); self.discover(false); }
            M::SetIdleDim { minutes, level } => { (self.idle_dim_minutes, self.idle_dim_level) = (minutes, level.min(100)); if minutes == 0 { self.restore_idle_brightness(); } }
            M::SetAutoRotate { enabled } => { self.auto_rotate_enabled = enabled; self.last_orientations.clear(); }
            M::GenerateReport { index } => if let Some(m) = self.monitors.get_mut(index) { let markdown = asusdisplay::report::generate_device_report(m); self.emit(WorkerEvent::ReportGenerated { markdown }); },
            M::CheckFirmware { index } => self.check_firmware(index),
            M::DownloadFirmware { url, dest_dir } => self.download_firmware(&url, &dest_dir),
        }
    }

    fn emit_profiles(&self) { self.emit(WorkerEvent::ProfilesUpdated { profiles: profiles::list_profiles() }); }

    pub(crate) fn handle_profile_cmd(&mut self, cmd: ProfileCmd) {
        use ProfileCmd as P;
        match cmd {
            P::Save { index, name } => if let Some(m) = self.monitors.get_mut(index) { match profiles::capture_profile(m, &name).and_then(|p| profiles::save_profile_to_disk(&p)) { Ok(_) => { self.emit_profiles(); self.emit_status(format!("Saved profile \"{name}\""), false); } Err(e) => self.emit_status(format!("Couldn't save profile: {e}"), true) } },
            P::Apply { index, name, auto_keep } => self.apply_profile(index, &name, auto_keep),
            P::Delete { name } => match profiles::delete_profile(&name) { Ok(()) => self.emit_profiles(), Err(e) => self.emit_status(format!("Couldn't delete profile: {e}"), true) },
            P::Restore { profile } => match profiles::save_profile_to_disk(&profile) { Ok(_) => self.emit_profiles(), Err(e) => self.emit_status(format!("Couldn't restore profile: {e}"), true) },
            P::Export { name, path, dwc_format } => self.export_profile(&name, path, dwc_format),
            P::Import { path } => match profiles::import_profile(&path) { Ok(p) => { self.emit_profiles(); self.emit_status(format!("Imported profile \"{}\"", p.name), false); } Err(e) => self.emit_status(format!("Import failed: {e}"), true) },
        }
    }

    pub(crate) fn discover(&mut self, fresh: bool) { if fresh { asusdisplay::clear_caps_cache(); } self.set_monitors(asusdisplay::enumerate(&self.options())); }

    fn set_monitors(&mut self, monitors: Vec<Monitor>) {
        self.monitors = monitors; self.loaded.clear(); self.compare_baselines.clear(); self.compare_live.clear(); self.compare_feature_baselines.clear(); self.ez_osd_open = None;
        let info: Vec<MonitorInfo> = self.monitors.iter().map(MonitorInfo::from_monitor).collect();
        self.emit(WorkerEvent::MonitorsDiscovered { hint: info.is_empty().then(asusdisplay::discovery_hint).flatten(), monitors: info });
    }

    pub(crate) fn check_displays(&mut self) {
        let displays = os_controls::query_displays(); let sig = display_signature(&displays);
        if sig == self.display_sig && self.retried.is_empty() { return; }
        if sig != self.display_sig { self.emit_os_info_from(displays); }
        let fresh = asusdisplay::enumerate(&self.options()); let key = |m: &Monitor| (m.id.clone(), m.model.clone());
        if !fresh.iter().map(key).eq(self.monitors.iter().map(key)) { return self.set_monitors(fresh); }
        for (i, mut m) in fresh.into_iter().enumerate() { if self.retried.contains(&m.id) && m.get_vcp(0x10).is_ok() { self.retried.remove(&m.id); self.monitors[i] = m; self.loaded.remove(&i); } }
    }
    fn recover(&mut self, index: usize) { let Some(id) = self.monitors.get(index).map(|m| m.id.clone()) else { return }; if self.retried.insert(id) { self.discover(false); } else { self.emit(WorkerEvent::MonitorFailed { index, hint: asusdisplay::discovery_hint() }); } }
    pub(crate) fn os_hdr_for(&self, index: usize) -> bool { self.monitors.get(index).is_some_and(|m| self.os_displays.iter().any(|od| same_display_id(&od.id, &m.id) && od.hdr_enabled)) }
    fn read_state_cached(m: &mut Monitor, f: &Feature, cache: &mut HashMap<u8, asusdisplay::Result<Vcp>>, os_hdr: bool, mode: Option<&str>) -> FeatureState { FeatureState::from_reading(f, declared(m, f.code).as_deref(), if f.kind == Kind::Action { Err(String::new()) } else { m.read_cached(f, cache) }, os_hdr, mode) }
    fn current_mode_label(m: &mut Monitor, cache: &mut HashMap<u8, asusdisplay::Result<Vcp>>) -> Option<String> { let f = m.feature("mode")?; m.read_cached(&f, cache).ok().filter(|r| !r.unavailable).map(|r| r.text) }

    pub(crate) fn load_monitor(&mut self, index: usize) {
        let (show_unsupported, os_hdr) = (self.show_unsupported, self.os_hdr_for(index));
        let Some(m) = self.monitors.get_mut(index) else { return };
        let (defs, mut cache) = (m.features(false), HashMap::new());
        let (readable, mode_lbl) = (defs.iter().filter(|f| f.kind != Kind::Action).count(), Self::current_mode_label(m, &mut cache));
        let mut features: Vec<FeatureState> = defs.iter().map(|f| Self::read_state_cached(m, f, &mut cache, os_hdr, mode_lbl.as_deref())).filter(|s| s.supported).collect();
        let answered = features.iter().filter(|s| s.kind != Kind::Action).count();
        if show_unsupported { features.extend(m.unsupported().into_iter().map(|s| FeatureState::from_reading(&s.feature, None, Err(s.reason), os_hdr, None))); }
        let id = m.id.clone(); self.loaded.insert(index);
        if readable > 0 && answered == 0 { return self.recover(index); }
        self.retried.remove(&id);
        if let Some(pip) = features.iter().find(|f| f.key == "pip-mode" && f.current != 0) { self.last_pip_mode = pip.current; }
        let captured_baseline = if !self.compare_baselines.contains_key(&index) {
            self.compare_baselines.insert(index, self.monitors[index].capture_undo_snapshot_cached(&mut cache));
            let feat_base: HashMap<&'static str, BaselineValue> = features.iter().filter_map(|f| BaselineValue::from_feature(f).map(|v| (f.key, v))).collect();
            self.compare_feature_baselines.insert(index, feat_base.clone());
            Some(feat_base)
        } else { None };
        self.emit(WorkerEvent::MonitorLoaded { index, features });
        if let Some(baseline) = captured_baseline { self.emit(WorkerEvent::BaselineUpdated { index, baseline }); }
    }

    pub(crate) fn prewarm_next(&mut self) -> bool {
        let next = (self.active_monitor < self.monitors.len() && !self.loaded.contains(&self.active_monitor)).then_some(self.active_monitor).or_else(|| (0..self.monitors.len()).find(|i| !self.loaded.contains(i)));
        next.is_some_and(|i| { self.load_monitor(i); true })
    }
    pub(crate) fn reload_feature(&mut self, index: usize, f: &Feature) -> bool {
        let os_hdr = self.os_hdr_for(index); let Some(m) = self.monitors.get_mut(index) else { return false };
        let feature = Self::read_state_cached(m, f, &mut HashMap::new(), os_hdr, None); let ok = feature.supported;
        if ok { self.emit(WorkerEvent::FeatureUpdated { index, feature }); } ok
    }

    fn reload_subset(&mut self, index: usize, defs: &[Feature], cache: &mut HashMap<u8, asusdisplay::Result<Vcp>>, mut interrupt: Option<(&Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>) -> bool {
        let (os_hdr, mode_lbl, mut updated) = (self.os_hdr_for(index), self.monitors.get_mut(index).and_then(|m| Self::current_mode_label(m, cache)), Vec::with_capacity(defs.len()));
        for f in defs.iter().filter(|f| f.kind != Kind::Action) {
            if let Some((rx, p)) = interrupt.as_mut() { if check_interrupt(index, rx, p) { return false; } else if has_pending_write(index, f.key, p) { continue; } }
            let Some(m) = self.monitors.get_mut(index) else { return false };
            let feat = Self::read_state_cached(m, f, cache, os_hdr, mode_lbl.as_deref());
            if feat.supported { updated.push(feat); }
        }
        if !updated.is_empty() { self.emit(WorkerEvent::FeaturesUpdated { index, features: updated }); }
        true
    }

    fn refresh_after_write(&mut self, index: usize, f: &Feature, input: &str, force_slider_reload: bool, mut interrupt: Option<(&Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>) {
        match f.key {
            // Colour space re-maps the picture, and ELMB / Adaptive-Sync switch each other off: re-read what moved with them.
            "color-space" => {
                if let Some((rx, p)) = interrupt.as_mut() && check_interrupt(index, rx, p) { return; }
                let Some(m) = self.monitors.get_mut(index) else { return };
                let defs: Vec<_> = m.features(false).into_iter().filter(|x| x.key == "mode" || matches!(x.group, "Picture" | "Color" | "HDR" | "Gaming")).collect();
                self.reload_subset(index, &defs, &mut HashMap::new(), interrupt);
            }
            "elmb" | "vrr" => {
                let Some(m) = self.monitors.get_mut(index) else { return };
                let defs: Vec<_> = m.features(false).into_iter().filter(|x| matches!(x.key, "elmb" | "vrr")).collect();
                let mut cache = HashMap::new();
                // The monitor silently ignores ELMB when refresh rate or HDR disallows it: say so instead of just flipping back.
                let refused = f.key == "elmb" && asusdisplay::protocol::parse_bool(input) == Some(true)
                    && defs.iter().find(|x| x.key == "elmb").and_then(|e| m.read_cached(e, &mut cache).ok()).is_some_and(|r| r.selected.as_deref() == Some("off"));
                self.reload_subset(index, &defs, &mut cache, interrupt);
                if refused { self.emit_status("The monitor didn't turn ELMB on. It requires a supported fixed refresh rate (e.g. 120 Hz on OLEDs) and HDR off.", true); }
            }
            "mode" => {
                let mut cache = HashMap::new();
                for attempt in 0..7 {
                    if let Some((rx, p)) = interrupt.as_mut() && check_interrupt(index, rx, p) { return; }
                    cache.remove(&f.code);
                    let Some(m) = self.monitors.get_mut(index) else { return };
                    if m.read_cached(f, &mut cache).is_ok_and(|r| mode_matches(f, &r, input)) { break; }
                    if attempt < 6 { thread::sleep(Duration::from_millis(100)); }
                }
                let Some(m) = self.monitors.get_mut(index) else { return };
                let all = m.features(false);
                let (p1, p2): (Vec<_>, Vec<_>) = (all.iter().filter(|x| x.group == "Picture").cloned().collect(), all.into_iter().filter(|x| matches!(x.group, "Color" | "HDR" | "Gaming")).collect());
                if self.reload_subset(index, &p1, &mut cache, interrupt.as_mut().map(|(rx, p)| (*rx, &mut **p))) { self.reload_subset(index, &p2, &mut cache, interrupt); }
            }
            "color-temp" => {
                if let Some((rx, p)) = interrupt.as_mut() && check_interrupt(index, rx, p) { return; }
                let Some(m) = self.monitors.get_mut(index) else { return };
                let defs: Vec<_> = m.features(false).into_iter().filter(|x| matches!(x.key, "color-temp" | "red" | "green" | "blue")).collect();
                self.reload_subset(index, &defs, &mut HashMap::new(), interrupt);
            }
            "reset" => { thread::sleep(Duration::from_millis(300)); self.load_monitor(index); }
            "blue-light" => {
                // Firmware lowers brightness / blue gain with the filter (see `Monitor::raw_set` shadow invalidation).
                if let Some((rx, p)) = interrupt.as_mut() && check_interrupt(index, rx, p) { return; }
                let Some(m) = self.monitors.get_mut(index) else { return };
                // On the old layout it loads Racing's defaults, GameVisual included.
                let old = m.old_layout();
                let defs: Vec<_> = m.features(false).into_iter().filter(|x| matches!(x.key, "blue-light" | "brightness" | "blue") || (old && matches!(x.group, "Picture" | "Color" | "Gaming"))).collect();
                self.reload_subset(index, &defs, &mut HashMap::new(), interrupt);
            }
            key if !self.old_layout_linked(index, key).is_empty() => {
                let linked = self.old_layout_linked(index, key);
                let defs: Vec<_> = self.monitors[index].features(false).into_iter().filter(|x| linked.contains(&x.key)).collect();
                self.reload_subset(index, &defs, &mut HashMap::new(), interrupt);
            }
            _ if f.kind == Kind::Action || (f.kind == Kind::Continuous && !force_slider_reload) => {}
            _ if f.packed => {
                let Some(m) = self.monitors.get_mut(index) else { return };
                let defs: Vec<_> = m.features(false).into_iter().filter(|x| x.code == f.code).collect();
                self.reload_subset(index, &defs, &mut HashMap::new(), interrupt);
            }
            _ => { self.reload_feature(index, f); }
        }
    }

    fn write_toggle_batch(&mut self, index: usize, batch: &[(&'static str, u16, bool)]) {
        let bits: Vec<(u16, bool)> = batch.iter().map(|&(_, b, on)| (b, on)).collect();
        let Some(m) = self.monitors.get_mut(index) else { return };
        if let Err(e) = m.write_toggles_batch(&bits) { self.emit_status(format!("Couldn't update toggles: {e}"), true); self.recover(index); }
        else {
            let os_hdr = self.os_hdr_for(index);
            if let Some(m) = self.monitors.get_mut(index) {
                let mut cache = HashMap::new();
                let mut keys: Vec<&'static str> = batch.iter().map(|&(k, _, _)| k).collect();
                if keys.contains(&"vrr") && m.features(false).iter().any(|f| f.key == "elmb") { keys.push("elmb"); }
                let updated: Vec<_> = keys.into_iter().filter_map(|k| m.feature(k).map(|f| Self::read_state_cached(m, &f, &mut cache, os_hdr, None))).filter(|s| s.supported).collect();
                if !updated.is_empty() { self.emit(WorkerEvent::FeaturesUpdated { index, features: updated }); }
            }
        }
        for &(key, _, _) in batch { self.emit(WorkerEvent::WriteFinished { index, key }); }
    }
    fn write_single(&mut self, index: usize, key: &'static str, input: &str, force: bool, force_slider_reload: bool, interrupt: Option<(&Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>) -> bool {
        let Some(m) = self.monitors.get_mut(index) else { return false };
        let Some(f) = m.feature(key) else { self.emit(WorkerEvent::WriteFinished { index, key }); return false; };
        if let Err(e) = m.write(&f, input, force) {
            let model = m.model.clone();
            if self.reload_feature(index, &f) { self.emit_status(format!("Couldn't change {}: {e}", f.label), true); } else { self.emit_status(format!("Lost connection to {model}. Looking for monitors again…"), true); self.recover(index); }
            self.emit(WorkerEvent::WriteFinished { index, key }); return false;
        }
        if key == "pip-mode" && let Some(v) = f.choices.iter().find(|c| c.name.eq_ignore_ascii_case(input)).map(|c| c.raw).or_else(|| input.parse::<u16>().ok()).filter(|&v| v != 0) { self.last_pip_mode = v; }
        let reload_slider = force_slider_reload || (f.kind == Kind::Continuous && self.monitors.get_mut(index).is_some_and(|m| (f.code == 0x10 && (m.product_line() == ProductLine::ProArt || m.is_dock())) || f.display_scale(m.product_line(), m.new_table(), 100) > 1));
        self.refresh_after_write(index, &f, input, reload_slider, interrupt); self.emit(WorkerEvent::WriteFinished { index, key }); true
    }

    #[cfg(test)]
    pub(crate) fn write(&mut self, index: usize, key: &'static str, input: &str, force: bool) { self.write_with_interrupt(index, key, input, force, false, None); }

    /// Settings that change together on old-layout monitors. Like DisplayWidget, re-read them all: one GamePlus item can switch another off,
    /// and moves the positions and their limits. Dynamic Dimming turns ASCR off.
    fn old_layout_linked(&mut self, index: usize, key: &str) -> &'static [&'static str] {
        let linked: &[&str] = match key {
            "crosshair" | "timer" | "fps-counter" => &["crosshair", "timer", "fps-counter", "crosshair-x", "crosshair-y", "timer-x", "timer-y", "key-lock"],
            "dynamic-dimming" => &["dynamic-dimming", "ascr"],
            _ => return &[],
        };
        if self.monitors.get_mut(index).is_some_and(|m| m.old_layout()) { linked } else { &[] }
    }

    fn sync_baseline_after_write(&mut self, index: usize, key: &'static str) {
        match key {
            "blue-light" if self.monitors.get_mut(index).is_some_and(|m| m.old_layout()) => self.commit_compare_baseline(index, false),
            "mode" | "color-space" | "reset" => self.commit_compare_baseline(index, false),
            "color-temp" => for k in ["color-temp", "red", "green", "blue"] { self.sync_baseline_key(index, k); },
            "blue-light" => for k in ["blue-light", "brightness", "blue"] { self.sync_baseline_key(index, k); },
            "elmb" | "vrr" => for k in ["elmb", "vrr"] { self.sync_baseline_key(index, k); },
            _ => match self.old_layout_linked(index, key) { [] => self.sync_baseline_key(index, key), linked => for &k in linked { self.sync_baseline_key(index, k); } },
        }
    }

    pub(crate) fn write_and_keep(&mut self, index: usize, key: &'static str, input: &str, force: bool) {
        let sibs = self.sync_siblings(index, key);
        if !self.write_with_interrupt(index, key, input, force, true, None) { return; }
        let mut affected = vec![index];
        affected.extend(sibs);
        for idx in affected { self.sync_baseline_after_write(idx, key); }
    }

    fn sync_siblings(&self, index: usize, key: &str) -> Vec<usize> {
        if !(self.mode_sync && is_syncable_picture_key(key) && self.monitors.len() > 1) { return Vec::new(); }
        let Some(model) = self.monitors.get(index).map(|m| m.model.clone()) else { return Vec::new() };
        (0..self.monitors.len()).filter(|&i| i != index && self.monitors[i].model.eq_ignore_ascii_case(&model)).collect()
    }

    fn write_with_interrupt(&mut self, index: usize, key: &'static str, input: &str, force: bool, force_slider_reload: bool, interrupt: Option<(&Receiver<WorkerCommand>, &mut VecDeque<WorkerCommand>)>) -> bool {
        if !self.write_single(index, key, input, force, force_slider_reload, interrupt) { return false; }
        for sib in self.sync_siblings(index, key) {
            // The GUI only updates the active monitor's sliders optimistically, so re-read continuous features on siblings.
            let _ = self.write_single(sib, key, input, force, true, None);
        }
        true
    }

    pub(crate) fn sync_baseline_key(&mut self, index: usize, key: &'static str) {
        let os_hdr = self.os_hdr_for(index);
        let Some(m) = self.monitors.get_mut(index) else { return };
        let Some(f) = m.features(false).into_iter().find(|x| x.key == key) else { return };
        if !m.is_undoable_feature(&f) { return; }
        let mut cache = HashMap::new();
        let mode_lbl = Self::current_mode_label(m, &mut cache);
        let feat = Self::read_state_cached(m, &f, &mut cache, os_hdr, mode_lbl.as_deref());
        let Some(val) = BaselineValue::from_feature(&feat) else { return };
        if let Some(Ok(vcp)) = cache.get(&f.code) {
            let entry = self.compare_baselines.entry(index).or_default();
            if f.code == asusdisplay::protocol::catalog::TOGGLES {
                let prev = entry.get(&f.code).copied().unwrap_or(vcp.current);
                let next = if feat.on { prev | f.bit } else { prev & !f.bit };
                entry.insert(f.code, next & !asusdisplay::device::monitor::PIXEL_CLEANING_BIT);
            } else if f.packed {
                let prev = entry.get(&f.code).copied().unwrap_or(vcp.current);
                entry.insert(f.code, (prev & !f.mask) | (vcp.current & f.mask));
            } else {
                entry.insert(f.code, vcp.current);
            }
        }
        self.compare_feature_baselines.entry(index).or_default().insert(f.key, val.clone());
        self.emit(WorkerEvent::BaselineFeatureUpdated { index, key: f.key, value: val });
    }

    fn step_feature(&mut self, index: usize, key: &'static str, delta: i16, auto_keep: bool) {
        let input = format!("{delta:+}");
        if auto_keep { self.write_and_keep(index, key, &input, false); }
        else { self.write_with_interrupt(index, key, &input, false, true, None); }
    }
    fn read_feat(&mut self, i: usize, k: &str) -> Option<Reading> { let m = self.monitors.get_mut(i)?; let f = m.feature(k)?; m.read(&f).ok() }

    fn execute_hotkey(&mut self, action: HotkeyAction, under_cursor: bool) {
        use HotkeyAction as H;
        if self.monitors.is_empty() { return; }
        let idx = if under_cursor && let Some(os_id) = os_controls::monitor_id_under_cursor() && let Some(i) = self.monitors.iter().position(|m| same_display_id(&m.id, &os_id)) { i } else { self.active_monitor.min(self.monitors.len() - 1) };
        let step = match action {
            H::BrightnessUp => Some(("brightness", 5)), H::BrightnessDown => Some(("brightness", -5)), H::ContrastUp => Some(("contrast", 5)),
            H::ContrastDown => Some(("contrast", -5)), H::SaturationUp => Some(("saturation", 5)), H::SaturationDown => Some(("saturation", -5)),
            H::OverdriveUp => Some(("od", 1)), H::OverdriveDown => Some(("od", -1)), H::BlueLightUp => Some(("blue-light", 1)), H::BlueLightDown => Some(("blue-light", -1)), _ => None,
        };
        if let Some((k, d)) = step { return self.step_feature(idx, k, d, true); }
        match action {
            H::EzOsdToggle => if self.ez_osd_open == Some(idx) {
                self.osd_operate(idx, 0); self.ez_osd_open = None;
            } else {
                if let Some(prev) = self.ez_osd_open.take() { self.osd_operate(prev, 0); }
                if self.osd_operate(idx, 1) { self.ez_osd_open = Some(idx); }
            },
            H::ShadowBoostUp => self.nudge_enum(idx, "shadow-boost", 1, false), H::ShadowBoostDown => self.nudge_enum(idx, "shadow-boost", -1, false),
            H::CycleFpsCounter => self.nudge_enum(idx, "fps-counter", 1, true), H::CycleInput => self.nudge_enum(idx, "input", 1, true),
            H::ToggleAscr => if let Some(r) = self.read_feat(idx, "ascr") { self.write_and_keep(idx, "ascr", if r.on.unwrap_or(r.current != 0) { "off" } else { "on" }, false); },
            H::TogglePipPbp => if let Some(r) = self.read_feat(idx, "pip-mode") { let t = if r.current != 0 { self.last_pip_mode = r.current; 0 } else { self.last_pip_mode.max(1) }; self.write_and_keep(idx, "pip-mode", &t.to_string(), false); },
            H::ToggleKvm | H::SwitchKvmUsb => if let Some(Ok(v)) = self.monitors.get_mut(idx).map(|m| m.get_vcp(0xF3)) {
                self.write_and_keep(idx, "kvm", if matches!(action, H::ToggleKvm) { if v.current == 1 { "2" } else { "1" } } else if v.current == 2 { "3" } else { "2" }, false);
            },
            H::TogglePowerSaving => if let Some(r) = self.read_feat(idx, "power-saving") { self.write_and_keep(idx, "power-saving", if r.current == 0 { "1" } else { "0" }, false); },
            H::ToggleCrosshair => if let Some(m) = self.monitors.get_mut(idx) && let Some(f) = m.feature("crosshair") && let Ok(r) = m.read(&f) {
                let next = if r.current == 0 { declared_choices(&f, declared(m, f.code).as_deref()).into_iter().find(|c| c.raw != 0).map_or_else(|| "1".into(), |c| c.name.into_owned()) } else { "off".into() };
                self.write_and_keep(idx, "crosshair", &next, false);
            },
            _ => {}
        }
    }

    fn nudge_enum(&mut self, index: usize, key: &'static str, step: isize, wrap: bool) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        let Some(f) = m.feature(key) else { return };
        let choices = declared_choices(&f, declared(m, f.code).as_deref());
        if choices.is_empty() { return; }
        let Ok(r) = m.read(&f) else { return };
        let (pos, len) = (r.selected.as_deref().and_then(|s| choices.iter().position(|c| c.name == s)).unwrap_or(0) as isize, choices.len() as isize);
        self.write_and_keep(index, key, &choices[if wrap { (pos + step).rem_euclid(len) } else { (pos + step).clamp(0, len - 1) } as usize].name, false);
    }

    /// Sends an OSD key, only where 0xEB is confirmed as the OSD remote (not on old-layout monitors where 0xEB is the power key lock,
    /// and never on unverified monitors whose capabilities couldn't be read).
    pub(crate) fn osd_operate(&mut self, index: usize, op: u16) -> bool {
        let Some(m) = self.monitors.get_mut(index) else { return false };
        let res = if m.feature("osd").is_some_and(|f| m.support_reason(&f).is_none()) { m.set_vcp(0xEB, op) } else { Err("this monitor has no on-screen menu remote".into()) };
        if let Err(e) = &res { self.emit_status(format!("OSD command failed: {e}"), true); }
        res.is_ok()
    }

    fn compare_hold(&mut self, index: usize, active: bool) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        if active {
            if self.compare_live.contains_key(&index) { return; }
            self.compare_live.insert(index, m.capture_undo_snapshot());
            if let Some(base) = self.compare_baselines.get(&index) { let _ = m.restore_compare_snapshot(base); self.load_monitor(index); }
            self.emit(WorkerEvent::CompareStateChanged { index, comparing: true });
        } else if let Some(live) = self.compare_live.remove(&index) {
            let _ = m.restore_compare_snapshot(&live); self.load_monitor(index); self.emit(WorkerEvent::CompareStateChanged { index, comparing: false });
        }
    }

    pub(crate) fn commit_compare_baseline(&mut self, index: usize, notify_toast: bool) {
        let os_hdr = self.os_hdr_for(index);
        let Some(m) = self.monitors.get_mut(index) else { return };
        let mut cache = HashMap::new();
        let snap = m.capture_undo_snapshot_cached(&mut cache);
        let mode_lbl = Self::current_mode_label(m, &mut cache);
        let feat_base: HashMap<&'static str, BaselineValue> = m.features(false).iter()
            .filter_map(|f| {
                let st = Self::read_state_cached(m, f, &mut cache, os_hdr, mode_lbl.as_deref());
                BaselineValue::from_feature(&st).map(|v| (f.key, v))
            }).collect();
        self.compare_baselines.insert(index, snap);
        self.compare_feature_baselines.insert(index, feat_base.clone());
        self.compare_live.remove(&index);
        self.emit(WorkerEvent::BaselineUpdated { index, baseline: feat_base });
        self.emit(WorkerEvent::CompareStateChanged { index, comparing: false });
        if notify_toast { self.emit_status("Kept current settings as baseline", false); }
    }

    fn revert_compare_baseline(&mut self, index: usize) {
        let Some(base) = self.compare_baselines.get(&index).cloned() else { return };
        self.compare_live.remove(&index);
        let res = self.monitors.get_mut(index).map(|m| m.restore_compare_snapshot(&base));
        if let Some(Err(e)) = res { self.emit_status(format!("Couldn't revert settings: {e}"), true); }
        else { self.emit_status("Reverted monitor settings", false); }
        self.load_monitor(index);
        self.emit(WorkerEvent::CompareStateChanged { index, comparing: false });
    }

    fn revert_all_and_shutdown(&mut self) {
        self.restore_idle_brightness();
        let baselines: Vec<(usize, std::collections::BTreeMap<u8, u16>)> = self.compare_baselines.iter().map(|(&i, b)| (i, b.clone())).collect();
        for (index, base) in baselines {
            if let Some(m) = self.monitors.get_mut(index) { let _ = m.restore_compare_snapshot(&base); }
        }
        self.emit(WorkerEvent::ReadyToQuit);
    }

    pub(crate) fn apply_profile(&mut self, index: usize, name: &str, commit_baseline: bool) {
        let Some(m) = self.monitors.get_mut(index) else { return };
        match profiles::load_profile(name).and_then(|p| profiles::apply_profile(m, &p)) {
            Ok(_) => {
                self.emit_status(format!("Applied profile \"{name}\""), false);
                self.load_monitor(index);
                if commit_baseline { self.commit_compare_baseline(index, false); }
            }
            Err(e) => self.emit_status(format!("Couldn't apply profile \"{name}\": {e}"), true),
        }
    }
    fn export_profile(&mut self, name: &str, path: PathBuf, dwc_format: bool) {
        let active_line = self.monitors.get(self.active_monitor).map_or(ProductLine::Unknown, Monitor::product_line);
        let res = profiles::load_profile(name).and_then(|p| if dwc_format { profiles::export_dwc_profile(&p, match ProductLine::from_model(&p.model) { ProductLine::Unknown => active_line, l => l }, &path) } else { profiles::export_profile(&p, &path) });
        match res { Ok(()) => self.emit_status(format!("Exported \"{name}\" to {}", path.display()), false), Err(e) => self.emit_status(format!("Export failed: {e}"), true) }
    }

    fn cli_run(&mut self, display: Option<&str>, mut f: impl FnMut(&mut Self, usize) -> Result<DaemonItem, String>) -> DaemonReply {
        let idxs = match Monitor::select_indices(&self.monitors, display) { Ok(i) => i, Err(e) => return DaemonReply::err(e) };
        let mut items = Vec::with_capacity(idxs.len());
        for i in idxs { if i < self.monitors.len() { match f(self, i) { Ok(it) => items.push(it), Err(e) => return DaemonReply::err(e) } } }
        DaemonReply::ok(items)
    }

    /// Serves CLI `list`, `status`, `get`, `set`, and `profile apply` directly from cached handles (ZERO `enumerate()` calls).
    pub(crate) fn handle_daemon_cli(&mut self, req: DaemonRequest) -> DaemonReply {
        use DaemonRequest as R;
        let unknown = |f: &str| format!("unknown feature '{f}', see 'features --all'");
        match req {
            R::List => DaemonReply::ok_monitors(self.monitors.iter().enumerate().map(|(index, m)| DaemonMonitorInfo {
                index, model: m.model.clone(), id: m.id.clone(), connector: m.connector.clone(),
                manufacturer: m.edid.as_ref().map(|e| e.manufacturer.clone()), serial: m.edid.as_ref().and_then(|e| e.serial.clone()),
                product_line: format!("{:?}", m.product_line()), is_asus: m.is_asus(), is_oled: m.is_oled(),
            }).collect()),
            R::Status { display, all } => match Monitor::select_indices(&self.monitors, display.as_deref()) {
                Err(e) => DaemonReply::err(e),
                Ok(idxs) => DaemonReply::ok_statuses(idxs.into_iter().filter_map(|i| {
                    let (m, mut cache) = (self.monitors.get_mut(i)?, HashMap::new());
                    let features = m.features(all).into_iter().filter(|f| f.kind != Kind::Action).map(|f| match m.read_cached(&f, &mut cache) { Ok(r) => daemon_item(m, &f, r), Err(e) => daemon_feat_item(m, &f, String::new(), true, Some(e)) }).collect();
                    Some(DaemonMonitorStatus { model: m.model.clone(), id: m.id.clone(), connector: m.connector.clone(), features })
                }).collect()),
            },
            R::Get { display, feature } => self.cli_run(display.as_deref(), |s, i| { let m = &mut s.monitors[i]; let f = m.feature(&feature).ok_or_else(|| unknown(&feature))?; m.read(&f).map(|r| daemon_item(m, &f, r)) }),
            R::Set { display, feature, value, force } => self.cli_run(display.as_deref(), |s, i| {
                let f = s.monitors[i].feature(&feature).ok_or_else(|| unknown(&feature))?;
                s.monitors[i].write(&f, &value, force)?;
                let item = daemon_feat_item(&s.monitors[i], &f, value.clone(), false, None);
                s.refresh_after_write(i, &f, &value, true, None);
                s.sync_baseline_after_write(i, f.key);
                Ok(item)
            }),
            R::ApplyProfile { display, name } => match profiles::load_profile(&name) {
                Err(e) => DaemonReply::err(e),
                Ok(profile) => self.cli_run(display.as_deref(), |s, i| {
                    let n = profiles::apply_profile(&mut s.monitors[i], &profile)?;
                    let item = DaemonItem { model: s.monitors[i].model.clone(), id: s.monitors[i].id.clone(), text: format!("applied profile '{}' ({n} settings)", profile.name), ..Default::default() };
                    s.load_monitor(i);
                    s.commit_compare_baseline(i, false);
                    Ok(item)
                }),
            },
        }
    }
}

#[cfg(test)]
mod tests {
    use std::{collections::HashMap, sync::{Arc, Mutex}};
    use asusdisplay::{Ddc, Edid, Monitor, Vcp};
    use crate::state::GuiSettings;
    use crate::worker::{WorkerState, protocol::{BaselineValue, FeatureState, WorkerEvent}};

    /// Fake DDC/CI bus. `side_effects` mimics firmware that changes other VCPs when one is written.
    struct FakeDdc { values: Arc<Mutex<HashMap<u8, Vcp>>>, side_effects: Vec<(u8, u8, u16)> }
    impl Ddc for FakeDdc {
        fn get(&mut self, code: u8) -> asusdisplay::Result<Vcp> { self.values.lock().unwrap().get(&code).copied().ok_or_else(|| format!("0x{code:02X} unsupported")) }
        fn set(&mut self, code: u8, value: u16) -> asusdisplay::Result<()> {
            let mut v = self.values.lock().unwrap();
            v.get_mut(&code).ok_or_else(|| format!("0x{code:02X} unsupported"))?.current = value;
            for &(trigger, other, to) in &self.side_effects { if trigger == code && let Some(o) = v.get_mut(&other) { o.current = to; } }
            Ok(())
        }
        fn capabilities(&mut self) -> asusdisplay::Result<String> { Ok("(prot(monitor)type(LCD)model(XG27ACDMS)vcp(10 12 1A DC(04 05) E6 EB(00 01 02 03 04 05 06 07) EF FD(0029)))".into()) }
    }

    fn fake_monitor(id: &str, side_effects: Vec<(u8, u8, u16)>) -> Monitor {
        let values = [(0x10, 50, 100), (0x12, 80, 100), (0x1A, 100, 100), (0xDC, 4, 10), (0xE6, 0, 4), (0xEF, 0xB1, 0x0217), (0xFD, 0x0029, 0x0029)]
            .into_iter().map(|(c, current, max)| (c, Vcp { current, max })).collect();
        let edid = Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: None };
        let mut m = Monitor::new(Box::new(FakeDdc { values: Arc::new(Mutex::new(values)), side_effects }), id.into(), None, Some(edid), None);
        m.set_skip_sleeps(true);
        m
    }

    /// A ROG XG27UQ (issue #11). Its crosshair limit depends on which one is on: with a Dial it reports 3722.
    struct OldLayoutDdc(FakeDdc);
    impl Ddc for OldLayoutDdc {
        fn get(&mut self, code: u8) -> asusdisplay::Result<Vcp> { self.0.get(code) }
        fn set(&mut self, code: u8, value: u16) -> asusdisplay::Result<()> {
            self.0.set(code, value)?;
            let mut v = self.0.values.lock().unwrap();
            if code == 0xEC { v.get_mut(&0x95).unwrap().max = if matches!(value, 1 | 2) { 3722 } else { 3824 }; }
            // GamePlus items switch each other off, Blue Light loads Racing's defaults and Dynamic Dimming turns ASCR off.
            let changes: &[(u8, u16)] = match code { 0xEC if value != 0 => &[(0xEE, 0)], 0xEE if value != 0 => &[(0xEC, 0)], 0xF0 if value != 0 => &[(0xDC, 0x11), (0x12, 50)], 0xF3 if value != 0 => &[(0xE4, 0)], _ => &[] };
            for &(c, to) in changes { v.get_mut(&c).unwrap().current = to; }
            Ok(())
        }
        fn capabilities(&mut self) -> asusdisplay::Result<String> { Ok("(vcp(10 12 95 DC(03 0B 0D 0E 11 12 13 14) E4(00 01) EB(00 01) EC(00 01 02 03 04 05 06) EE(00 1E 28 32 3C 5A) EF(00 01 02 03) F0(00 01 02 03 04) F3(00 01)))".into()) }
    }
    fn old_layout_monitor() -> Monitor {
        let values = [(0x10, 50, 100), (0x12, 80, 100), (0x95, 1920, 3824), (0xDC, 0x0D, 0x20), (0xE4, 0, 1), (0xEB, 0, 1), (0xEC, 0, 6), (0xEE, 0, 90), (0xEF, 0, 3), (0xF0, 0, 4), (0xF3, 0, 1)].into_iter().map(|(c, current, max)| (c, Vcp { current, max })).collect();
        let edid = Edid { manufacturer: "AUS".into(), name: Some("ROG XG27UQ".into()), serial: None };
        let mut m = Monitor::new(Box::new(OldLayoutDdc(FakeDdc { values: Arc::new(Mutex::new(values)), side_effects: vec![] })), "old".into(), None, Some(edid), None);
        m.set_skip_sleeps(true);
        m
    }

    #[test]
    fn crosshair_position_limit_follows_the_selected_crosshair() {
        let (mut st, rx) = worker(vec![old_layout_monitor()]);
        st.load_monitor(0);
        updates(&rx, 0);
        for (crosshair, max) in [("red-dial", 3774), ("green-target", 3824)] {
            st.write(0, "crosshair", crosshair, false);
            let got = updates(&rx, 0);
            assert!(got.iter().any(|f| f.key == "crosshair-x" && f.max == max), "{crosshair}: slider kept the old limit");
            st.write(0, "crosshair-x", &max.to_string(), false);
            assert_eq!(st.monitors[0].get_vcp(0x95).unwrap().current, max);
        }
    }

    #[test]
    fn an_old_layout_change_refreshes_everything_it_changed() {
        let (mut st, rx) = worker(vec![old_layout_monitor()]);
        st.load_monitor(0);
        st.write(0, "timer", "30", false);
        st.write(0, "ascr", "on", false);
        updates(&rx, 0);
        let mut shown = |key: &'static str, value: &str| -> HashMap<&'static str, (u16, bool)> { st.write(0, key, value, false); updates(&rx, 0).into_iter().map(|f| (f.key, (f.current, f.is_locked()))).collect() };
        let got = shown("crosshair", "green-target");
        assert_eq!((got.get("timer"), got.get("crosshair-x")), (Some(&(0, false)), Some(&(1920, false))), "{got:?}");
        assert_eq!(shown("crosshair", "off").get("crosshair-x"), Some(&(1920, true)), "position slider stays usable with the crosshair off");
        assert_eq!(shown("dynamic-dimming", "on").get("ascr"), Some(&(0, false)));
        let got = shown("blue-light", "2");
        assert_eq!((got.get("mode"), got.get("contrast")), (Some(&(0x11, false)), Some(&(50, false))), "{got:?}");
    }

    #[test]
    fn a_kept_crosshair_change_also_keeps_what_it_switched_off() {
        let (mut st, _rx) = worker(vec![old_layout_monitor()]);
        st.monitors[0].set_vcp(0xEE, 30).unwrap();
        st.load_monitor(0);
        assert_eq!(st.compare_baselines[&0].get(&0xEE), Some(&30));
        // The hotkey: it switches the 30 min timer off, which must not show up as an unsaved change or come back with undo.
        st.execute_hotkey(asusdisplay::hotkeys_config::HotkeyAction::ToggleCrosshair, false);
        assert_eq!(st.compare_baselines[&0].get(&0xEE), Some(&0));
        assert_eq!(st.compare_feature_baselines[&0].get("timer"), Some(&BaselineValue::Enum("off".into())));
        st.revert_compare_baseline(0);
        assert_eq!((st.monitors[0].get_vcp(0xEC).unwrap().current, st.monitors[0].get_vcp(0xEE).unwrap().current), (6, 0));
    }

    #[test]
    fn osd_keys_reach_current_monitors_but_never_an_old_layout_one() {
        // 0xEB is the OSD remote on current monitors but the power key lock on the XG27UQ (issue #11).
        // Unverified monitors whose capabilities couldn't be read must also never receive 0xEB.
        struct NoCapsDdc(FakeDdc);
        impl Ddc for NoCapsDdc {
            fn get(&mut self, code: u8) -> asusdisplay::Result<Vcp> { self.0.get(code) }
            fn set(&mut self, code: u8, value: u16) -> asusdisplay::Result<()> { self.0.set(code, value) }
            fn capabilities(&mut self) -> asusdisplay::Result<String> { Err("no capabilities".into()) }
        }
        let values = [(0x10, 50, 100), (0xEB, 0, 1), (0xEF, 0xB1, 0x0217)].into_iter().map(|(c, current, max)| (c, Vcp { current, max })).collect::<HashMap<_, _>>();
        let edid = Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: None };
        let current = Monitor::new(Box::new(FakeDdc { values: Arc::new(Mutex::new(values.clone())), side_effects: vec![] }), "current".into(), None, Some(edid), None);
        let unverified_edid = Edid { manufacturer: "AUS".into(), name: Some("XG27UCS".into()), serial: None };
        let unverified = Monitor::new(Box::new(NoCapsDdc(FakeDdc { values: Arc::new(Mutex::new(values)), side_effects: vec![] })), "unverified".into(), None, Some(unverified_edid), None);
        let (mut st, _rx) = worker(vec![old_layout_monitor(), current, unverified]);
        assert!(st.osd_operate(1, 1));
        assert_eq!(st.monitors[1].get_vcp(0xEB).unwrap().current, 1);
        st.execute_hotkey(asusdisplay::hotkeys_config::HotkeyAction::EzOsdToggle, false);
        assert!(!st.osd_operate(0, 1) && st.ez_osd_open.is_none());
        assert_eq!(st.monitors[0].get_vcp(0xEB).unwrap().current, 0);
        assert!(!st.osd_operate(2, 1));
        assert_eq!(st.monitors[2].get_vcp(0xEB).unwrap().current, 0);
    }

    fn worker(monitors: Vec<Monitor>) -> (WorkerState, async_channel::Receiver<WorkerEvent>) {
        let (tx, rx) = async_channel::unbounded();
        let mut st = WorkerState::new(&GuiSettings::default(), tx);
        st.monitors = monitors;
        (st, rx)
    }

    /// Every feature update the worker sent the GUI for `index`.
    fn updates(rx: &async_channel::Receiver<WorkerEvent>, index: usize) -> Vec<FeatureState> {
        let mut out = Vec::new();
        while let Ok(ev) = rx.try_recv() {
            match ev {
                WorkerEvent::FeatureUpdated { index: i, feature } if i == index => out.push(feature),
                WorkerEvent::FeaturesUpdated { index: i, features } if i == index => out.extend(features),
                _ => {}
            }
        }
        out
    }

    #[test]
    fn mode_sync_refreshes_sibling_sliders_in_the_gui() {
        let (mut st, rx) = worker(vec![fake_monitor("a", vec![]), fake_monitor("b", vec![])]);
        st.mode_sync = true;
        st.write(0, "brightness", "30", false);
        assert_eq!(st.monitors[1].get_vcp(0x10).unwrap().current, 30, "sibling monitor itself was written");
        let sib = updates(&rx, 1);
        assert!(sib.iter().any(|f| f.key == "brightness" && f.current == 30), "GUI never told the sibling's brightness is now 30");
    }

    #[test]
    fn blue_light_write_refreshes_values_the_firmware_changed() {
        // Many ASUS monitors drop brightness / blue gain when Blue Light Filter is raised.
        let (mut st, rx) = worker(vec![fake_monitor("a", vec![(0xE6, 0x10, 20), (0xE6, 0x1A, 60)])]);
        st.write(0, "blue-light", "4", false);
        let got = updates(&rx, 0);
        assert!(got.iter().any(|f| f.key == "brightness" && f.current == 20), "brightness slider left stale after Blue Light change");
        assert!(got.iter().any(|f| f.key == "blue" && f.current == 60), "blue gain slider left stale after Blue Light change");
    }

    #[test]
    fn undo_baseline_reverts_sliders_and_0xfd_toggles_while_auto_keep_updates_baseline() {
        let (mut st, rx) = worker(vec![fake_monitor("a", vec![])]);
        st.load_monitor(0);
        // Drain initial load events and confirm baseline captured brightness=50 and vrr=true.
        let mut init_base = None;
        while let Ok(ev) = rx.try_recv() {
            if let WorkerEvent::BaselineUpdated { index: 0, baseline } = ev { init_base = Some(baseline); }
        }
        let base = init_base.expect("initial baseline emitted on load");
        assert_eq!(base.get("brightness"), Some(&BaselineValue::Continuous(50)));
        assert_eq!(base.get("vrr"), Some(&BaselineValue::Toggle(true)));

        // Auto-keep write (e.g. tray/hotkey) updates baseline for contrast without touching brightness.
        st.write_and_keep(0, "contrast", "65", false);
        assert_eq!(st.compare_feature_baselines[&0].get("contrast"), Some(&BaselineValue::Continuous(65)));
        assert_eq!(st.compare_feature_baselines[&0].get("brightness"), Some(&BaselineValue::Continuous(50)));

        // User edits brightness and disables VRR toggle (0xFD bit 0).
        st.write(0, "brightness", "25", false);
        st.write(0, "vrr", "off", false);
        assert_eq!(st.monitors[0].get_vcp(0x10).unwrap().current, 25);
        assert_eq!(st.monitors[0].get_vcp(0xFD).unwrap().current & 1, 0);

        // Revert restores brightness -> 50 and VRR -> on, while keeping auto-kept contrast -> 65.
        st.revert_compare_baseline(0);
        assert_eq!(st.monitors[0].get_vcp(0x10).unwrap().current, 50);
        assert_eq!(st.monitors[0].get_vcp(0x12).unwrap().current, 65);
        assert_eq!(st.monitors[0].get_vcp(0xFD).unwrap().current & 1, 1);
    }
}
