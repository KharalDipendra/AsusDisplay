//! Control ASUS monitors over DDC/CI on Linux and Windows (standard MCCS + ASUS `0xDC`/`0xE0`–`0xFF`).

#[cfg(not(any(target_os = "linux", windows)))]
compile_error!("asusdisplay only supports Linux (i2c-dev) and Windows (dxva2)");

pub mod automation;
pub mod device;
pub mod platform;
pub mod protocol;
pub mod transport;
pub mod update;

pub use automation::{appsync, hotkeys as hotkeys_config, profiles, schedule};
pub use device::monitor::{Monitor, Reading, Support};
pub use device::{color_report, dial, firmware, lightbar, zenscreen};
pub use platform::{config_dir, daemon_ipc, icc, os_controls, report};
pub use protocol::caps::{Capabilities, clear_cache as clear_caps_cache};
pub use protocol::catalog::{Choice, Feature, Kind, ProductLine, UsageTimeUnit};
pub use protocol::edid::Edid;
pub use protocol::registry::{Category, MonitorRegistry, ProfileMatch, ProfileTrust};
pub use protocol::{Result, Vcp, parse_number};
pub use transport::{Ddc, Options, discovery_hint, http};
pub use update as updater;

/// Drops secondary expanded-mode clone endpoints for ZenScreen Duo `MQ149CD`
/// (`0xF2`: high byte `2`, `!= 0x0205`, low byte `!= 254` unavailable).
pub fn dedup_mq149cd(monitors: &mut Vec<Monitor>) {
    let mut seen_primary = false;
    monitors.retain_mut(|m| {
        if !m.profile_match().has_clone_outputs() { return true; }
        if let Ok(v) = m.get_vcp(0xF2) && (v.current >> 8) == 2 && v.current != 0x0205 && (v.current & 0xFF) != 254 {
            if seen_primary { return false; }
            seen_primary = true;
        }
        true
    });
}

/// Every monitor that answers DDC/CI, ASUS first (skipping ZenScreen Duo `MQ149CD` secondary clone).
pub fn enumerate(options: &Options) -> Vec<Monitor> {
    let mut monitors: Vec<Monitor> = transport::enumerate_displays(options).into_iter().map(|d| {
        let mut m = Monitor::new(d.ddc, d.id, d.connector, d.edid, d.os_name);
        m.set_use_cache(!options.no_cache);
        m
    }).collect();
    dedup_mq149cd(&mut monitors);
    monitors.sort_by(|a, b| {
        (!a.is_asus()).cmp(&!b.is_asus())
            .then_with(|| a.id.bytes().map(|c| c.to_ascii_lowercase()).cmp(b.id.bytes().map(|c| c.to_ascii_lowercase())))
    });
    monitors
}
