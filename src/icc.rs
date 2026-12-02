//! Cross-platform ICC profile management and Windows ProArt Calibration launcher.

use std::fs;
use std::path::{Path, PathBuf};

use crate::Result;

pub fn icc_directories() -> Vec<PathBuf> {
    #[cfg(windows)]
    {
        let root = std::env::var_os("SystemRoot")
            .map(PathBuf::from)
            .unwrap_or_else(|| PathBuf::from(r"C:\Windows"));
        vec![root.join(r"System32\spool\drivers\color")]
    }
    #[cfg(target_os = "linux")]
    {
        let mut dirs = Vec::new();
        if let Some(home) = std::env::var_os("HOME").filter(|s| !s.is_empty()) {
            dirs.push(PathBuf::from(home).join(".local/share/icc"));
        }
        dirs.push(PathBuf::from("/usr/share/color/icc"));
        dirs
    }
    #[cfg(not(any(windows, target_os = "linux")))]
    {
        Vec::new()
    }
}

pub fn list_installed_profiles() -> Vec<PathBuf> {
    let mut out = Vec::new();
    for dir in icc_directories() {
        let Ok(entries) = fs::read_dir(&dir) else { continue };
        for entry in entries.flatten() {
            let p = entry.path();
            if p.is_file()
                && p.extension()
                    .and_then(|e| e.to_str())
                    .is_some_and(|ext| ext.eq_ignore_ascii_case("icc") || ext.eq_ignore_ascii_case("icm"))
            {
                out.push(p);
            }
        }
    }
    out.sort();
    out
}

pub fn install_icc_profile(src: &Path) -> Result<PathBuf> {
    if !src.is_file() {
        return Err(format!("ICC profile not found: {}", src.display()));
    }
    let name = src
        .file_name()
        .ok_or_else(|| "invalid ICC profile filename".to_string())?;

    #[cfg(windows)]
    {
        use std::ptr::null;
        use windows_sys::Win32::UI::ColorSystem::InstallColorProfileW;

        let wide: Vec<u16> = src.to_string_lossy().encode_utf16().chain([0]).collect();
        // SAFETY: `wide` is NUL-terminated UTF-16 path; null machine installs locally.
        if unsafe { InstallColorProfileW(null(), wide.as_ptr()) } == 0 {
            return Err(format!("InstallColorProfileW failed: {}", std::io::Error::last_os_error()));
        }
        let target = icc_directories().into_iter().next().unwrap_or_default().join(name);
        Ok(if target.exists() { target } else { src.to_path_buf() })
    }

    #[cfg(target_os = "linux")]
    {
        let dir = icc_directories()
            .into_iter()
            .next()
            .ok_or_else(|| "couldn't determine user ICC directory".to_string())?;
        fs::create_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;
        let dest = dir.join(name);
        fs::copy(src, &dest).map_err(|e| format!("{}: {e}", dest.display()))?;
        let _ = std::process::Command::new("colormgr")
            .args(["import-profile", &dest.to_string_lossy()])
            .output();
        Ok(dest)
    }

    #[cfg(not(any(windows, target_os = "linux")))]
    {
        let _ = name;
        Err("ICC installation is only supported on Linux and Windows".into())
    }
}

/// Launches external ASUS ProArt Calibration / CaliContrO tool on Windows when installed.
pub fn launch_proart_calibration(model: &str, serial: Option<&str>, preset: Option<&str>) -> Result<String> {
    #[cfg(windows)]
    {
        let calicontrol = PathBuf::from(r"C:\Program Files (x86)\ASUS\ProArtCaliContrO\ProArtCaliContrO.exe");
        if calicontrol.is_file() {
            let mut cmd = std::process::Command::new(&calicontrol);
            cmd.arg("-m").arg(model);
            if let Some(sn) = serial {
                cmd.arg("-s").arg(sn);
            }
            if let Some(p) = preset {
                cmd.arg("-g").arg(p);
            }
            cmd.spawn().map_err(|e| format!("failed to launch ProArtCaliContrO: {e}"))?;
            return Ok("Launched ASUS ProArt CaliContrO".into());
        }

        if let Some(exe) = find_proart_cal_from_registry() {
            std::process::Command::new(&exe)
                .spawn()
                .map_err(|e| format!("failed to launch {}: {e}", exe.display()))?;
            return Ok("Launched ASUS ProArt Calibration".into());
        }
        Err("ASUS ProArt Calibration / CaliContrO is not installed on this PC".into())
    }
    #[cfg(not(windows))]
    {
        let _ = (model, serial, preset);
        Err("ASUS ProArt Calibration external binary is Windows-only; use DisplayCAL / ArgyllCMS on Linux".into())
    }
}

#[cfg(windows)]
fn find_proart_cal_from_registry() -> Option<PathBuf> {
    use std::ptr::null_mut;
    use windows_sys::Win32::System::Registry::{HKEY_LOCAL_MACHINE, RRF_RT_REG_SZ, RegGetValueW};

    let key: Vec<u16> = r"SOFTWARE\ASUS\AsusProArtCalibration".encode_utf16().chain([0]).collect();
    let val: Vec<u16> = "InstallPath".encode_utf16().chain([0]).collect();
    let mut buf = [0u16; 512];
    let mut size = (buf.len() * 2) as u32;
    // SAFETY: NUL-terminated strings and valid buffer size.
    let status = unsafe {
        RegGetValueW(
            HKEY_LOCAL_MACHINE,
            key.as_ptr(),
            val.as_ptr(),
            RRF_RT_REG_SZ,
            null_mut(),
            buf.as_mut_ptr().cast(),
            &mut size,
        )
    };
    if status != 0 {
        return None;
    }
    let len = buf.iter().position(|&c| c == 0).unwrap_or(buf.len());
    let dir = String::from_utf16_lossy(&buf[..len]);
    let exe = PathBuf::from(dir).join("ProArtCalibration.exe");
    exe.is_file().then_some(exe)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn icc_dirs_not_empty() {
        assert!(!icc_directories().is_empty());
    }
}
