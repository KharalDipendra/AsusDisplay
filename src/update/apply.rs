//! Platform-specific update staging and installation (Windows & Linux only).

use std::{path::{Path, PathBuf}, time::{SystemTime, UNIX_EPOCH}};
use super::{ApplyOutcome, InstallKind, UpdateInfo, manual};
use crate::protocol::Result;

fn alloc_unique_dir(base: &Path, create: impl Fn(&Path) -> std::io::Result<()>) -> Result<PathBuf> {
    let (nanos, pid) = (SystemTime::now().duration_since(UNIX_EPOCH).map_or(0, |d| d.as_nanos()), std::process::id());
    for attempt in 0..16u32 {
        let dir = base.join(format!("upd-{pid}-{nanos:x}-{attempt}"));
        match create(&dir) { Ok(()) => return Ok(dir), Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {} Err(e) => return Err(format!("cannot create {}: {e}", dir.display())) }
    }
    Err("unable to allocate unique staging directory".into())
}

pub(super) fn manual_update_hint(info: &UpdateInfo) -> String {
    #[cfg(target_os = "linux")]
    if std::env::current_exe().ok().is_some_and(|p| p.starts_with("/nix/store")) {
        return format!("AsusDisplay is managed by Nix. Update via your Nix flake/profile (e.g. `nix profile upgrade`) or download {} from {}.", info.tag, info.release_url);
    }
    format!("AsusDisplay is managed by an external package manager (such as Nix or AUR). Update via your package manager or download {} from {}.", info.tag, info.release_url)
}

pub(super) fn create_stage_dir() -> Result<PathBuf> { os::create_stage_dir() }
pub(super) fn apply_downloaded(info: &UpdateInfo, stage_dir: &Path, asset_path: &Path, relaunch_gui: bool, interactive_cli: bool) -> Result<ApplyOutcome> {
    os::apply_downloaded(info, stage_dir, asset_path, relaunch_gui, interactive_cli)
}

#[cfg(windows)]
mod os {
    use std::{ffi::OsStr, fs, os::windows::process::CommandExt, path::{Path, PathBuf}, process::{Command, Stdio}};
    use super::{ApplyOutcome, InstallKind, Result, UpdateInfo, alloc_unique_dir, manual};

    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    const CREATE_NEW_PROCESS_GROUP: u32 = 0x0000_0200;
    const INSTALLER_CMD: &str = "@echo off\r\nsetlocal\r\nping 127.0.0.1 -n 3 >nul\r\n\"%ASUS_UPD_EXE%\" /SILENT /SUPPRESSMSGBOXES /CLOSEAPPLICATIONS /NORESTART\r\nif errorlevel 1 goto cleanup\r\nif defined ASUS_UPD_DIR if exist \"%ASUS_UPD_DIR%\\asusdisplay-gui.exe\" start \"\" \"%ASUS_UPD_DIR%\\asusdisplay-gui.exe\"\r\n:cleanup\r\ndel /F /Q \"%ASUS_UPD_EXE%\" >nul 2>&1\r\n(goto) 2>nul & del /F /Q \"%~f0\"\r\n";
    const PORTABLE_CMD: &str = "@echo off\r\nsetlocal\r\nping 127.0.0.1 -n 3 >nul\r\ncall :copy_retry asusdisplay.exe\r\ncall :copy_retry asusdisplay-gui.exe\r\nif defined ASUS_UPD_EXE if exist \"%ASUS_UPD_EXE%\" start \"\" \"%ASUS_UPD_EXE%\"\r\ndel /F /Q \"%ASUS_UPD_ZIP%\" >nul 2>&1\r\nrd /S /Q \"%ASUS_UPD_EXT%\" >nul 2>&1\r\n(goto) 2>nul & del /F /Q \"%~f0\"\r\n\r\n:copy_retry\r\nif not exist \"%ASUS_UPD_SRC%\\%~1\" exit /b 0\r\nfor /L %%I in (1,1,10) do (\r\n  copy /Y \"%ASUS_UPD_SRC%\\%~1\" \"%ASUS_UPD_DIR%\\%~1\" >nul 2>&1 && exit /b 0\r\n  ping 127.0.0.1 -n 2 >nul\r\n)\r\nexit /b 1\r\n";

    pub fn create_stage_dir() -> Result<PathBuf> {
        let base = std::env::temp_dir().join("asusdisplay-upd");
        fs::create_dir_all(&base).map_err(|e| format!("cannot create {}: {e}", base.display()))?;
        alloc_unique_dir(&base, |d| fs::create_dir(d))
    }

    fn spawn_cmd(script_path: &Path, body: &str, envs: &[(&str, Option<&OsStr>)]) -> Result<()> {
        fs::write(script_path, body).map_err(|e| format!("failed to write {}: {e}", script_path.display()))?;
        let mut cmd = Command::new("cmd.exe");
        cmd.args(["/D", "/C"]).arg(script_path).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null()).creation_flags(CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP);
        for &(k, v) in envs { match v { Some(val) => { cmd.env(k, val); } None => { cmd.env_remove(k); } } }
        cmd.spawn().map_err(|e| format!("failed to launch updater helper: {e}")).map(|_| ())
    }

    pub fn apply_downloaded(info: &UpdateInfo, stage_dir: &Path, asset_path: &Path, relaunch_gui: bool, _: bool) -> Result<ApplyOutcome> {
        match info.install_kind {
            InstallKind::WindowsInstaller => {
                let dir = relaunch_gui.then(|| std::env::current_exe().ok().and_then(|p| p.parent().map(Path::to_path_buf))).flatten();
                spawn_cmd(&stage_dir.join("run-installer.cmd"), INSTALLER_CMD, &[("ASUS_UPD_EXE", Some(asset_path.as_os_str())), ("ASUS_UPD_DIR", dir.as_deref().map(Path::as_os_str))])?;
                Ok(ApplyOutcome::Restarting(format!("Launched installer for AsusDisplay {}.", info.tag)))
            }
            InstallKind::WindowsPortable => apply_portable(info, stage_dir, asset_path, relaunch_gui),
            _ => manual(info, format!("Cannot automatically apply {} update on Windows. Download {} from {}.", info.install_kind.label(), info.tag, info.release_url)),
        }
    }

    fn apply_portable(info: &UpdateInfo, stage_dir: &Path, zip_path: &Path, relaunch_gui: bool) -> Result<ApplyOutcome> {
        let extract_dir = stage_dir.join("extracted");
        fs::create_dir_all(&extract_dir).map_err(|e| format!("cannot create {}: {e}", extract_dir.display()))?;
        let out = Command::new("powershell.exe")
            .args(["-NoProfile", "-NonInteractive", "-Command", "Expand-Archive -LiteralPath $env:ASUS_UPD_ZIP -DestinationPath $env:ASUS_UPD_DIR -Force"])
            .env("ASUS_UPD_ZIP", zip_path).env("ASUS_UPD_DIR", &extract_dir).creation_flags(CREATE_NO_WINDOW).output()
            .map_err(|e| format!("failed to run powershell.exe: {e}"))?;
        if !out.status.success() { return Err(format!("failed to extract update zip: {}", String::from_utf8_lossy(&out.stderr).trim())); }
        let has_bin = |d: &Path| d.join("asusdisplay.exe").is_file() || d.join("asusdisplay-gui.exe").is_file();
        let src_dir = if has_bin(&extract_dir) { extract_dir.clone() } else {
            fs::read_dir(&extract_dir).ok().and_then(|rd| rd.flatten().find(|e| e.file_type().is_ok_and(|t| t.is_dir()) && has_bin(&e.path())).map(|e| e.path()))
                .ok_or_else(|| "extracted archive does not contain AsusDisplay executables".to_string())?
        };
        let exe = std::env::current_exe().map_err(|e| format!("cannot locate current executable: {e}"))?;
        let install_dir = exe.parent().ok_or_else(|| "cannot determine installation directory".to_string())?;
        let relaunch = relaunch_gui.then(|| install_dir.join("asusdisplay-gui.exe"));
        spawn_cmd(&stage_dir.join("apply-update.cmd"), PORTABLE_CMD, &[
            ("ASUS_UPD_ZIP", Some(zip_path.as_os_str())), ("ASUS_UPD_DIR", Some(install_dir.as_os_str())),
            ("ASUS_UPD_SRC", Some(src_dir.as_os_str())), ("ASUS_UPD_EXT", Some(extract_dir.as_os_str())), ("ASUS_UPD_EXE", relaunch.as_deref().map(Path::as_os_str)),
        ])?;
        Ok(ApplyOutcome::Restarting(format!("Staged portable update for AsusDisplay {}.", info.tag)))
    }
}

#[cfg(target_os = "linux")]
mod os {
    use std::{ffi::OsStr, fs, os::unix::fs::{DirBuilderExt, PermissionsExt}, path::{Path, PathBuf}, process::{Command, Stdio}};
    use super::{ApplyOutcome, InstallKind, Result, UpdateInfo, alloc_unique_dir, manual};

    pub fn create_stage_dir() -> Result<PathBuf> {
        let base = std::env::var_os("XDG_RUNTIME_DIR").filter(|v| !v.is_empty()).map(|d| PathBuf::from(d).join("asusdisplay"))
            .or_else(|| std::env::var_os("HOME").filter(|v| !v.is_empty()).map(|h| PathBuf::from(h).join(".cache/asusdisplay")))
            .ok_or_else(|| "cannot determine private staging directory (XDG_RUNTIME_DIR/HOME unset)".to_string())?;
        fs::DirBuilder::new().recursive(true).mode(0o700).create(&base).map_err(|e| format!("cannot create {}: {e}", base.display()))?;
        let _ = fs::set_permissions(&base, fs::Permissions::from_mode(0o700));
        alloc_unique_dir(&base, |d| fs::DirBuilder::new().mode(0o700).create(d))
    }

    pub fn apply_downloaded(info: &UpdateInfo, stage_dir: &Path, asset_path: &Path, relaunch_gui: bool, interactive_cli: bool) -> Result<ApplyOutcome> {
        match info.install_kind {
            InstallKind::LinuxAppImage => apply_appimage(info, stage_dir, asset_path, relaunch_gui),
            InstallKind::LinuxDeb => apply_deb(info, stage_dir, asset_path, relaunch_gui, interactive_cli),
            InstallKind::LinuxTarball => apply_tarball(info, stage_dir, asset_path, relaunch_gui, interactive_cli),
            _ => manual(info, format!("Cannot automatically apply {} update on Linux. Download {} from {}.", info.install_kind.label(), info.tag, info.release_url)),
        }
    }

    fn apply_appimage(info: &UpdateInfo, stage_dir: &Path, downloaded: &Path, relaunch_gui: bool) -> Result<ApplyOutcome> {
        let appimage = PathBuf::from(std::env::var_os("APPIMAGE").filter(|v| !v.is_empty()).ok_or_else(|| "APPIMAGE environment variable is not set".to_string())?);
        let parent = appimage.parent().filter(|p| !p.as_os_str().is_empty()).unwrap_or(Path::new("."));
        let tmp = parent.join(format!(".{}.update.tmp", appimage.file_name().ok_or_else(|| "invalid APPIMAGE path".to_string())?.to_string_lossy()));
        fs::copy(downloaded, &tmp).map_err(|e| format!("failed to stage AppImage to {}: {e}", tmp.display()))?;
        if let Err(e) = fs::set_permissions(&tmp, fs::Permissions::from_mode(0o755)).and_then(|()| fs::rename(&tmp, &appimage)) { let _ = fs::remove_file(&tmp); return Err(format!("failed to replace {}: {e}", appimage.display())); }
        let _ = fs::remove_dir_all(stage_dir);
        if relaunch_gui { spawn_relaunch(&appimage, true); }
        Ok(ApplyOutcome::Restarting(format!("Updated AppImage to AsusDisplay {}.", info.tag)))
    }

    fn apply_deb(info: &UpdateInfo, stage_dir: &Path, deb_path: &Path, relaunch_gui: bool, interactive_cli: bool) -> Result<ApplyOutcome> {
        let deb = fs::canonicalize(deb_path).unwrap_or_else(|_| deb_path.to_path_buf());
        if let Err(r) = run_privileged("apt-get", &[OsStr::new("install"), OsStr::new("-y"), deb.as_os_str()], interactive_cli) { return manual(info, format!("Automatic .deb installation failed ({r}). Run manually:\n  sudo apt install {}", deb.display())); }
        let _ = fs::remove_dir_all(stage_dir);
        if relaunch_gui { spawn_relaunch(Path::new("/usr/bin/asusdisplay-gui"), false); }
        Ok(ApplyOutcome::Restarting(format!("Installed AsusDisplay {} (.deb).", info.tag)))
    }

    fn apply_tarball(info: &UpdateInfo, stage_dir: &Path, tarball_path: &Path, relaunch_gui: bool, interactive_cli: bool) -> Result<ApplyOutcome> {
        let extract_dir = stage_dir.join("extracted");
        fs::DirBuilder::new().mode(0o700).create(&extract_dir).map_err(|e| format!("cannot create {}: {e}", extract_dir.display()))?;
        let out = Command::new("tar").arg("-xzf").arg(tarball_path).arg("-C").arg(&extract_dir).output().map_err(|e| format!("failed to run tar: {e}"))?;
        if !out.status.success() { return Err(format!("tar failed to extract {}: {}", tarball_path.display(), String::from_utf8_lossy(&out.stderr).trim())); }
        let sh = find_install_script(&extract_dir).ok_or_else(|| "extracted tarball does not contain a regular install.sh".to_string())?;
        let _ = fs::set_permissions(&sh, fs::Permissions::from_mode(0o755));
        if let Err(r) = run_privileged("sh", &[sh.as_os_str()], interactive_cli) { return manual(info, format!("Automatic tarball installation failed ({r}). Run manually:\n  sudo sh {}", sh.display())); }
        let _ = fs::remove_dir_all(stage_dir);
        if relaunch_gui { spawn_relaunch(if Path::new("/usr/local/bin/asusdisplay-gui").is_file() { Path::new("/usr/local/bin/asusdisplay-gui") } else { Path::new("asusdisplay-gui") }, false); }
        Ok(ApplyOutcome::Restarting(format!("Installed AsusDisplay {} from tarball.", info.tag)))
    }

    fn find_install_script(extract_dir: &Path) -> Option<PathBuf> {
        let base = fs::canonicalize(extract_dir).ok()?;
        let safe = |p: &Path| fs::symlink_metadata(p).ok()?.file_type().is_file().then(|| fs::canonicalize(p).ok()).flatten().filter(|c| c.starts_with(&base));
        safe(&extract_dir.join("install.sh")).or_else(|| fs::read_dir(extract_dir).ok()?.flatten().find_map(|e| if e.file_type().is_ok_and(|t| t.is_dir()) { safe(&e.path().join("install.sh")) } else { None }))
    }

    fn spawn_relaunch(exe: &Path, clear_appimage_env: bool) {
        let mut cmd = Command::new("sh");
        cmd.args(["-c", "pid=\"$1\"; shift; i=0; while kill -0 \"$pid\" 2>/dev/null && [ \"$i\" -lt 50 ]; do sleep 0.2; i=$((i + 1)); done; exec \"$@\"", "_"])
            .arg(std::process::id().to_string()).arg(exe).stdin(Stdio::null()).stdout(Stdio::null()).stderr(Stdio::null());
        if clear_appimage_env { cmd.env_remove("APPDIR").env_remove("APPIMAGE").env_remove("ARGV0"); }
        let _ = cmd.spawn();
    }

    fn run_privileged(program: &str, args: &[&OsStr], interactive_cli: bool) -> Result<()> {
        let run = |prog: &str, argv: &[&OsStr], inherit: bool| -> std::result::Result<(), (bool, String)> {
            let mut cmd = Command::new(prog); cmd.args(argv);
            let me = |e: std::io::Error| (e.kind() == std::io::ErrorKind::NotFound, format!("failed to run {prog}: {e}"));
            if inherit {
                let st = cmd.stdin(Stdio::inherit()).stdout(Stdio::inherit()).stderr(Stdio::inherit()).status().map_err(me)?;
                st.success().then_some(()).ok_or_else(|| (false, format!("{prog} exited with {st}")))
            } else {
                let out = cmd.output().map_err(me)?;
                out.status.success().then_some(()).ok_or_else(|| { let m = String::from_utf8_lossy(&out.stderr).trim().to_string(); (false, if m.is_empty() { format!("{prog} exited with {}", out.status) } else { m }) })
            }
        };
        // SAFETY: geteuid is a stateless POSIX syscall.
        if unsafe { libc::geteuid() == 0 } { return run(program, args, interactive_cli).map_err(|(_, m)| m); }
        let run_elev = |elev: &str, extra: &[&str], inherit: bool| { let mut full: Vec<&OsStr> = extra.iter().map(OsStr::new).collect(); full.push(OsStr::new(program)); full.extend_from_slice(args); run(elev, &full, inherit) };
        const EMPTY: &[&str] = &[];
        let ((p, pe, pi), (f, fe, fi)) = if interactive_cli { (("sudo", EMPTY, true), ("pkexec", EMPTY, false)) } else { (("pkexec", EMPTY, false), ("sudo", &["-n"][..], false)) };
        match run_elev(p, pe, pi) { Ok(()) => Ok(()), Err((true, _)) => run_elev(f, fe, fi).map_err(|(_, m)| m), Err((false, m)) => Err(m) }
    }
}
