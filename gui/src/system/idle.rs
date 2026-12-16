//! System user-inactivity detection for idle monitor dimming.

use std::time::Duration;

#[cfg(windows)]
pub fn idle_duration() -> Option<Duration> {
    use std::mem::size_of;
    use windows_sys::Win32::System::SystemInformation::GetTickCount;
    use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetLastInputInfo, LASTINPUTINFO};
    let mut info = LASTINPUTINFO { cbSize: size_of::<LASTINPUTINFO>() as u32, dwTime: 0 };
    if unsafe { GetLastInputInfo(&mut info) } == 0 { return None; }
    Some(Duration::from_millis(u64::from(unsafe { GetTickCount() }.wrapping_sub(info.dwTime))))
}

#[cfg(target_os = "linux")]
pub fn idle_duration() -> Option<Duration> {
    use std::process::Command;
    use std::sync::OnceLock;
    #[derive(Clone, Copy)]
    enum Backend { Xprintidle, ScreenSaver, Mutter, Logind, None }
    fn run(cmd: &str, args: &[&str]) -> Option<String> {
        let out = Command::new(cmd).args(args).output().ok()?;
        out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
    }
    fn mono_us() -> Option<u64> {
        let mut ts = libc::timespec { tv_sec: 0, tv_nsec: 0 };
        (unsafe { libc::clock_gettime(libc::CLOCK_MONOTONIC, &mut ts) } == 0 && ts.tv_sec >= 0)
            .then(|| (ts.tv_sec as u64).saturating_mul(1_000_000) + (ts.tv_nsec as u64) / 1_000)
    }
    fn query(b: Backend) -> Option<Duration> {
        match b {
            Backend::Xprintidle => run("xprintidle", &[])?.trim().parse::<u64>().ok().map(Duration::from_millis),
            Backend::ScreenSaver => run("gdbus", &["call", "--session", "--dest", "org.freedesktop.ScreenSaver", "--object-path", "/org/freedesktop/ScreenSaver", "--method", "org.freedesktop.ScreenSaver.GetSessionIdleTime"]).and_then(|s| parse_dbus_ms(&s)).map(Duration::from_millis),
            Backend::Mutter => run("gdbus", &["call", "--session", "--dest", "org.gnome.Mutter.IdleMonitor", "--object-path", "/org/gnome/Mutter/IdleMonitor/Core", "--method", "org.gnome.Mutter.IdleMonitor.GetIdletime"]).and_then(|s| parse_dbus_ms(&s)).map(Duration::from_millis),
            Backend::Logind => parse_logind_idle(&run("loginctl", &["show-session", "self", "-p", "IdleHint", "-p", "IdleSinceHintMonotonic"])?, mono_us()?),
            Backend::None => None,
        }
    }
    static BACKEND: OnceLock<Backend> = OnceLock::new();
    query(*BACKEND.get_or_init(|| [Backend::Xprintidle, Backend::ScreenSaver, Backend::Mutter, Backend::Logind].into_iter().find(|&c| query(c).is_some()).unwrap_or(Backend::None)))
}

#[cfg(any(target_os = "linux", test))]
fn parse_dbus_ms(output: &str) -> Option<u64> {
    let mut parts = output.trim().strip_prefix('(')?.strip_suffix(')')?.split_whitespace();
    let first = parts.next()?;
    let num = if first.chars().next().is_some_and(|c| c.is_ascii_alphabetic()) { parts.next()? } else { first };
    num.trim_end_matches(',').parse().ok()
}

#[cfg(any(target_os = "linux", test))]
fn parse_logind_idle(output: &str, now_usec: u64) -> Option<Duration> {
    if output.lines().find_map(|l| l.trim().strip_prefix("IdleHint="))? != "yes" { return Some(Duration::ZERO); }
    let since = output.lines().find_map(|l| l.trim().strip_prefix("IdleSinceHintMonotonic=")).and_then(|v| v.parse::<u64>().ok()).filter(|&u| u > 0)?;
    Some(Duration::from_micros(now_usec.saturating_sub(since)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_gdbus_and_logind_idle_replies() {
        assert_eq!((parse_dbus_ms("(uint32 45120,)\n"), parse_dbus_ms("(uint64 900000,)"), parse_dbus_ms("(uint32,)"), parse_dbus_ms("()")), (Some(45_120), Some(900_000), None, None));
        assert_eq!(parse_logind_idle("IdleHint=no\nIdleSinceHintMonotonic=0\n", 5_000_000), Some(Duration::ZERO));
        assert_eq!(parse_logind_idle("IdleHint=yes\nIdleSinceHintMonotonic=2000000\n", 5_500_000), Some(Duration::from_millis(3_500)));
    }
}
