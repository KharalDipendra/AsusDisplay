use std::time::Duration;

#[cfg(windows)]
pub fn idle_duration() -> Option<Duration> {
    use std::mem::size_of;

    use windows_sys::Win32::System::SystemInformation::GetTickCount;
    use windows_sys::Win32::UI::Input::KeyboardAndMouse::{GetLastInputInfo, LASTINPUTINFO};

    let mut info = LASTINPUTINFO {
        cbSize: size_of::<LASTINPUTINFO>() as u32,
        dwTime: 0,
    };
    // SAFETY: `info` has `cbSize` properly initialized.
    if unsafe { GetLastInputInfo(&mut info) } == 0 {
        return None;
    }
    // SAFETY: `GetTickCount` has no preconditions; wrapping_sub handles 49.7-day rollover.
    let now = unsafe { GetTickCount() };
    let elapsed_ms = now.wrapping_sub(info.dwTime);
    Some(Duration::from_millis(u64::from(elapsed_ms)))
}

#[cfg(target_os = "linux")]
pub fn idle_duration() -> Option<Duration> {
    use std::process::Command;

    let run = |cmd: &str, args: &[&str]| -> Option<String> {
        let out = Command::new(cmd).args(args).output().ok()?;
        out.status.success().then(|| String::from_utf8_lossy(&out.stdout).into_owned())
    };

    if let Some(s) = run("xprintidle", &[])
        && let Ok(ms) = s.trim().parse::<u64>()
    {
        return Some(Duration::from_millis(ms));
    }
    if let Some(s) = run(
        "gdbus",
        &[
            "call",
            "--session",
            "--dest",
            "org.freedesktop.ScreenSaver",
            "--object-path",
            "/org/freedesktop/ScreenSaver",
            "--method",
            "org.freedesktop.ScreenSaver.GetSessionIdleTime",
        ],
    ) && let Some(ms) = parse_dbus_ms(&s)
    {
        return Some(Duration::from_millis(ms));
    }
    if let Some(s) = run(
        "gdbus",
        &[
            "call",
            "--session",
            "--dest",
            "org.gnome.Mutter.IdleMonitor",
            "--object-path",
            "/org/gnome/Mutter/IdleMonitor/Core",
            "--method",
            "org.gnome.Mutter.IdleMonitor.GetIdletime",
        ],
    ) && let Some(ms) = parse_dbus_ms(&s)
    {
        return Some(Duration::from_millis(ms));
    }
    // Wayland systemd-logind IdleSinceHint fallback when session is marked idle.
    if let Some(s) = run("loginctl", &["show-session", "self", "-p", "IdleHint", "-p", "IdleSinceHintMonotonic"])
        && s.lines().any(|l| l.trim() == "IdleHint=yes")
        && let Some(usec) = s.lines().find_map(|l| l.strip_prefix("IdleSinceHintMonotonic=")).and_then(|v| v.trim().parse::<u64>().ok())
        && usec > 0
    {
        return Some(Duration::from_secs(3600));
    }
    None
}

#[cfg(not(any(windows, target_os = "linux")))]
pub fn idle_duration() -> Option<Duration> {
    None
}

#[cfg(any(target_os = "linux", test))]
fn parse_dbus_ms(output: &str) -> Option<u64> {
    // Handles "(uint32 12345,)" or "(uint64 12345,)" from `gdbus call`.
    output
        .split(|c: char| !c.is_ascii_digit())
        .rfind(|s| !s.is_empty())?
        .parse()
        .ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_gdbus_idle_replies() {
        assert_eq!(parse_dbus_ms("(uint32 45120,)\n"), Some(45_120));
        assert_eq!(parse_dbus_ms("(uint64 900000,)"), Some(900_000));
        assert_eq!(parse_dbus_ms("()"), None);
    }
}
