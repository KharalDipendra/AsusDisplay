//! Cross-platform ICC profile management and Windows ProArt Calibration launcher.

use std::fs;
use std::path::{Path, PathBuf};

use crate::protocol::Result;

pub fn icc_directories() -> Vec<PathBuf> {
    #[cfg(windows)]
    {
        let root = std::env::var_os("SystemRoot").map(PathBuf::from).unwrap_or_else(|| PathBuf::from(r"C:\Windows"));
        vec![root.join(r"System32\spool\drivers\color")]
    }
    #[cfg(target_os = "linux")]
    {
        let mut dirs: Vec<_> = std::env::var_os("HOME").filter(|s| !s.is_empty())
            .map(|h| PathBuf::from(h).join(".local/share/icc")).into_iter().collect();
        dirs.push(PathBuf::from("/usr/share/color/icc"));
        dirs
    }
}

pub fn list_installed_profiles() -> Vec<PathBuf> {
    let mut out = Vec::new();
    for dir in icc_directories() {
        for entry in fs::read_dir(&dir).into_iter().flatten().flatten() {
            let p = entry.path();
            if p.is_file() && p.extension().and_then(|e| e.to_str())
                .is_some_and(|e| e.eq_ignore_ascii_case("icc") || e.eq_ignore_ascii_case("icm"))
            {
                out.push(p);
            }
        }
    }
    out.sort();
    out
}

pub fn install_icc_profile(src: &Path) -> Result<PathBuf> {
    if !src.is_file() { return Err(format!("ICC profile not found: {}", src.display())); }
    let name = src.file_name().ok_or_else(|| "invalid ICC profile filename".to_string())?;
    #[cfg(windows)]
    {
        let path_w = super::win::wide(&src.to_string_lossy());
        // SAFETY: `path_w` is NUL-terminated UTF-16; null machine installs locally.
        if unsafe { windows_sys::Win32::UI::ColorSystem::InstallColorProfileW(std::ptr::null(), path_w.as_ptr()) } == 0 {
            return Err(format!("InstallColorProfileW failed: {}", std::io::Error::last_os_error()));
        }
        let target = icc_directories().into_iter().next().unwrap_or_default().join(name);
        Ok(if target.exists() { target } else { src.to_path_buf() })
    }
    #[cfg(target_os = "linux")]
    {
        let dir = icc_directories().into_iter().next().ok_or("couldn't determine user ICC directory")?;
        fs::create_dir_all(&dir).map_err(|e| format!("{}: {e}", dir.display()))?;
        let dest = dir.join(name);
        fs::copy(src, &dest).map_err(|e| format!("{}: {e}", dest.display()))?;
        let _ = super::unix::run_cmd("colormgr", &["import-profile", &dest.to_string_lossy()]);
        Ok(dest)
    }
}

pub fn launch_proart_calibration(model: &str, serial: Option<&str>, preset: Option<&str>) -> Result<String> {
    #[cfg(windows)]
    {
        let calicontrol = PathBuf::from(r"C:\Program Files (x86)\ASUS\ProArtCaliContrO\ProArtCaliContrO.exe");
        if calicontrol.is_file() {
            let mut cmd = std::process::Command::new(&calicontrol);
            cmd.arg("-m").arg(model);
            if let Some(sn) = serial { cmd.arg("-s").arg(sn); }
            if let Some(p) = preset { cmd.arg("-g").arg(p); }
            cmd.spawn().map_err(|e| format!("failed to launch ProArtCaliContrO: {e}"))?;
            return Ok("Launched ASUS ProArt CaliContrO".into());
        }
        if let Some(exe) = find_proart_cal_from_registry() {
            std::process::Command::new(&exe).spawn().map_err(|e| format!("failed to launch {}: {e}", exe.display()))?;
            return Ok("Launched ASUS ProArt Calibration".into());
        }
        Err("ASUS ProArt Calibration / CaliContrO is not installed on this PC".into())
    }
    #[cfg(target_os = "linux")]
    {
        let _ = (model, serial, preset);
        Err("ASUS ProArt Calibration external binary is Windows-only; use DisplayCAL / ArgyllCMS on Linux".into())
    }
}

#[cfg(windows)]
fn find_proart_cal_from_registry() -> Option<PathBuf> {
    use windows_sys::Win32::System::Registry::{HKEY_LOCAL_MACHINE, RRF_RT_REG_SZ, RegGetValueW};
    let (key, val) = (super::win::wide(r"SOFTWARE\ASUS\AsusProArtCalibration"), super::win::wide("InstallPath"));
    let (mut buf, mut size) = ([0u16; 512], 1024u32);
    // SAFETY: NUL-terminated UTF-16 strings and valid byte size for `buf`.
    let rc = unsafe { RegGetValueW(HKEY_LOCAL_MACHINE, key.as_ptr(), val.as_ptr(), RRF_RT_REG_SZ, std::ptr::null_mut(), buf.as_mut_ptr().cast(), &mut size) };
    (rc == 0).then(|| PathBuf::from(super::win::from_wide(&buf)).join("ProArtCalibration.exe")).filter(|p| p.is_file())
}
