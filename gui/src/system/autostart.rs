//! Launch-at-login registration (Win32 Registry API on Windows, XDG `.desktop` entry on Linux).

#[cfg(any(target_os = "linux", test))]
fn escape_desktop_exec(path: &str) -> String {
    let pct = path.replace('%', "%%");
    if !pct.chars().any(|c| matches!(c, ' ' | '\t' | '\n' | '"' | '\'' | '\\' | '>' | '<' | '~' | '|' | '&' | ';' | '$' | '*' | '?' | '#' | '(' | ')' | '`')) {
        return pct;
    }
    let mut out = String::with_capacity(pct.len() + 8);
    out.push('"');
    for ch in pct.chars() {
        match ch { '\\' => out.push_str(r"\\\\"), '"' => out.push_str(r#"\""#), '$' => out.push_str(r"\$"), '`' => out.push_str(r"\`"), _ => out.push(ch) }
    }
    out.push('"');
    out
}

#[cfg(target_os = "linux")]
mod platform {
    use std::fs;
    use std::io::ErrorKind;
    use std::path::PathBuf;
    use super::escape_desktop_exec;

    fn autostart_file() -> Result<PathBuf, String> {
        let cfg = std::env::var_os("XDG_CONFIG_HOME").filter(|v| !v.is_empty()).map(PathBuf::from)
            .or_else(|| std::env::var_os("HOME").map(|h| PathBuf::from(h).join(".config")))
            .ok_or_else(|| "HOME is not set".to_string())?;
        Ok(cfg.join("autostart").join("asusdisplay.desktop"))
    }
    pub fn is_autostart_enabled() -> bool { autostart_file().is_ok_and(|p| p.exists()) }

    pub fn set_autostart_enabled(enabled: bool) -> Result<(), String> {
        let file = autostart_file()?;
        if !enabled {
            return match fs::remove_file(&file) {
                Ok(()) => Ok(()), Err(e) if e.kind() == ErrorKind::NotFound => Ok(()), Err(e) => Err(format!("failed to remove autostart entry: {e}")),
            };
        }
        let exe = std::env::var_os("APPIMAGE").filter(|v| !v.is_empty()).map(PathBuf::from).map(Ok)
            .unwrap_or_else(std::env::current_exe).map_err(|e| format!("failed to locate executable: {e}"))?;
        let entry = format!(
            "[Desktop Entry]\nType=Application\nName=AsusDisplay\nComment=ASUS Monitor DDC/CI Control Daemon\nExec={} --tray\nIcon=asusdisplay\nTerminal=false\nCategories=Utility;HardwareSettings;Settings;\nStartupNotify=false\n",
            escape_desktop_exec(&exe.display().to_string())
        );
        if let Some(p) = file.parent() { fs::create_dir_all(p).map_err(|e| format!("failed to create autostart dir: {e}"))?; }
        fs::write(&file, entry).map_err(|e| format!("failed to write autostart entry: {e}"))
    }
}

#[cfg(windows)]
mod platform {
    use std::ptr::null_mut;
    use windows_sys::Win32::Foundation::{ERROR_FILE_NOT_FOUND, ERROR_SUCCESS};
    use windows_sys::Win32::System::Registry::*;

    const RUN_SUBKEY: &str = r"Software\Microsoft\Windows\CurrentVersion\Run";
    const VALUE_NAME: &str = "AsusDisplay";
    fn wide(s: &str) -> Vec<u16> { s.encode_utf16().chain([0]).collect() }

    pub fn is_autostart_enabled() -> bool {
        let (sub, val, mut sz) = (wide(RUN_SUBKEY), wide(VALUE_NAME), 0u32);
        unsafe { RegGetValueW(HKEY_CURRENT_USER, sub.as_ptr(), val.as_ptr(), RRF_RT_REG_SZ, null_mut(), null_mut(), &mut sz) == ERROR_SUCCESS }
    }

    pub fn set_autostart_enabled(enabled: bool) -> Result<(), String> {
        let (sub, val, mut hkey): (_, _, HKEY) = (wide(RUN_SUBKEY), wide(VALUE_NAME), null_mut());
        unsafe {
            let mut rc = RegOpenKeyExW(HKEY_CURRENT_USER, sub.as_ptr(), 0, KEY_SET_VALUE, &mut hkey);
            if !enabled && rc == ERROR_FILE_NOT_FOUND { return Ok(()); }
            if enabled && rc != ERROR_SUCCESS { rc = RegCreateKeyW(HKEY_CURRENT_USER, sub.as_ptr(), &mut hkey); }
            if rc != ERROR_SUCCESS { return Err(format!("RegOpenKeyExW failed ({rc})")); }
            let res = if enabled {
                std::env::current_exe().map_err(|e| format!("failed to locate executable: {e}")).and_then(|exe| {
                    let data = wide(&format!("\"{}\" --tray", exe.display()));
                    let r = RegSetValueExW(hkey, val.as_ptr(), 0, REG_SZ, data.as_ptr().cast(), (data.len() * 2) as u32);
                    (r == ERROR_SUCCESS).then_some(()).ok_or_else(|| format!("RegSetValueExW failed ({r})"))
                })
            } else {
                let r = RegDeleteValueW(hkey, val.as_ptr());
                (r == ERROR_SUCCESS || r == ERROR_FILE_NOT_FOUND).then_some(()).ok_or_else(|| format!("RegDeleteValueW failed ({r})"))
            };
            RegCloseKey(hkey);
            res
        }
    }
}

pub fn is_autostart_enabled() -> bool { platform::is_autostart_enabled() }
pub fn set_autostart_enabled(enabled: bool) -> Result<(), String> { platform::set_autostart_enabled(enabled) }

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn desktop_exec_escapes_special_characters() {
        assert_eq!(escape_desktop_exec("/usr/bin/asusdisplay-gui"), "/usr/bin/asusdisplay-gui");
        assert_eq!(escape_desktop_exec("/opt/My Apps/asusdisplay"), "\"/opt/My Apps/asusdisplay\"");
        assert_eq!(escape_desktop_exec(r#"/tmp/100%$a"b\c"#), r#""/tmp/100%%\$a\"b\\\\c""#);
    }
}
