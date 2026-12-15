//! Zero-dependency cross-platform auto-updater backed by GitHub Releases.

use std::cmp::Ordering;
use std::ffi::OsStr;
use std::fmt::Write as _;
use std::fs;
use std::path::Path;

use serde::{Deserialize, Serialize};

use crate::{Result, http};

const RELEASES_LATEST_URL: &str = "https://api.github.com/repos/KharalDipendra/AsusDisplay/releases/latest";
const RELEASES_PAGE_URL: &str = "https://github.com/KharalDipendra/AsusDisplay/releases/latest";
const API_TIMEOUT_SECS: u32 = 10;
const DOWNLOAD_TIMEOUT_SECS: u32 = 120;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum InstallKind {
    WindowsInstaller,
    WindowsPortable,
    LinuxAppImage,
    LinuxDeb,
    LinuxTarball,
    ExternalPackageManager,
}

impl InstallKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::WindowsInstaller => "Windows Installer",
            Self::WindowsPortable => "Windows Portable",
            Self::LinuxAppImage => "Linux AppImage",
            Self::LinuxDeb => "Debian/Ubuntu (.deb)",
            Self::LinuxTarball => "Linux Tarball",
            Self::ExternalPackageManager => "External Package Manager",
        }
    }

    pub fn can_self_update(self) -> bool {
        !matches!(self, Self::ExternalPackageManager)
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct UpdateInfo {
    pub current_version: String,
    pub latest_version: String,
    pub tag: String,
    pub release_url: String,
    pub notes: String,
    pub update_available: bool,
    pub install_kind: InstallKind,
    pub asset_name: Option<String>,
    pub asset_url: Option<String>,
    pub asset_size: Option<u64>,
    pub sha256sums_url: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ApplyOutcome {
    /// Update was staged/applied and the new version or installer was launched; caller should quit cleanly.
    Restarting(String),
    /// Cannot self-update automatically (e.g. NixOS/AUR); show message and optionally open URL.
    ManualRequired { message: String, url: String },
}

#[derive(Debug, Deserialize)]
struct GithubRelease {
    tag_name: String,
    #[serde(default)]
    html_url: String,
    #[serde(default)]
    body: Option<String>,
    #[serde(default)]
    assets: Vec<GithubAsset>,
}

#[derive(Debug, Deserialize)]
struct GithubAsset {
    name: String,
    browser_download_url: String,
    #[serde(default)]
    size: u64,
}

struct Semver<'a> {
    core: [u64; 3],
    pre: Option<&'a str>,
}

fn parse_semver(raw: &str) -> Option<Semver<'_>> {
    let trimmed = raw.trim().trim_start_matches(['v', 'V']);
    let without_build = trimmed.split('+').next()?;
    let (core, pre) = match without_build.split_once('-') {
        Some((c, p)) if !p.is_empty() => (c, Some(p)),
        _ => (without_build, None),
    };
    let mut parts = core.split('.');
    let major = parts.next()?.parse::<u64>().ok()?;
    let minor = match parts.next() {
        Some(s) => s.parse::<u64>().ok()?,
        None => 0,
    };
    let patch = match parts.next() {
        Some(s) => s.parse::<u64>().ok()?,
        None => 0,
    };
    if parts.next().is_some() {
        return None;
    }
    Some(Semver { core: [major, minor, patch], pre })
}

fn cmp_prerelease(a: &str, b: &str) -> Ordering {
    for (pa, pb) in a.split('.').zip(b.split('.')) {
        let ord = match (pa.parse::<u64>(), pb.parse::<u64>()) {
            (Ok(na), Ok(nb)) => na.cmp(&nb),
            (Ok(_), Err(_)) => Ordering::Less,
            (Err(_), Ok(_)) => Ordering::Greater,
            (Err(_), Err(_)) => pa.cmp(pb),
        };
        if ord != Ordering::Equal {
            return ord;
        }
    }
    a.split('.').count().cmp(&b.split('.').count())
}

pub fn is_newer(current: &str, latest: &str) -> bool {
    let (Some(cur), Some(lat)) = (parse_semver(current), parse_semver(latest)) else {
        return false;
    };
    match lat.core.cmp(&cur.core) {
        Ordering::Greater => true,
        Ordering::Less => false,
        Ordering::Equal => match (cur.pre, lat.pre) {
            (Some(_), None) => true,
            (None, _) => false,
            (Some(c), Some(l)) => cmp_prerelease(l, c) == Ordering::Greater,
        },
    }
}

fn detect_install_kind() -> InstallKind {
    #[cfg(windows)]
    {
        if let Ok(exe) = std::env::current_exe()
            && let Some(dir) = exe.parent()
            && dir.join("unins000.exe").is_file()
        {
            return InstallKind::WindowsInstaller;
        }
        InstallKind::WindowsPortable
    }

    #[cfg(target_os = "linux")]
    {
        use std::process::Command;

        if std::env::var_os("APPIMAGE").is_some_and(|v| !v.is_empty()) {
            return InstallKind::LinuxAppImage;
        }
        if std::env::current_exe().ok().is_some_and(|p| p.starts_with("/nix/store")) {
            return InstallKind::ExternalPackageManager;
        }
        if let Ok(out) = Command::new("dpkg-query")
            .args(["-W", "-f=${Status}", "asusdisplay"])
            .output()
            && out.status.success()
            && String::from_utf8_lossy(&out.stdout).contains("install ok installed")
        {
            return InstallKind::LinuxDeb;
        }
        if let Ok(out) = Command::new("pacman").args(["-Qq", "asusdisplay"]).output()
            && out.status.success()
        {
            return InstallKind::ExternalPackageManager;
        }
        InstallKind::LinuxTarball
    }

    #[cfg(not(any(windows, target_os = "linux")))]
    {
        InstallKind::ExternalPackageManager
    }
}

fn select_asset<'a>(
    assets: &'a [GithubAsset],
    install_kind: InstallKind,
    tag: &str,
    ver: &str,
) -> Option<&'a GithubAsset> {
    let (exact, suffix) = match install_kind {
        InstallKind::WindowsInstaller => (format!("AsusDisplay-{ver}-Setup-x86_64.exe"), "-Setup-x86_64.exe"),
        InstallKind::WindowsPortable => (format!("asusdisplay-{tag}-windows-x86_64.zip"), "-windows-x86_64.zip"),
        InstallKind::LinuxAppImage => (format!("AsusDisplay-{ver}-x86_64.AppImage"), ".AppImage"),
        InstallKind::LinuxDeb => (format!("asusdisplay_{ver}_amd64.deb"), "_amd64.deb"),
        InstallKind::LinuxTarball => (format!("asusdisplay-{tag}-linux-x86_64.tar.gz"), "-linux-x86_64.tar.gz"),
        InstallKind::ExternalPackageManager => return None,
    };
    assets
        .iter()
        .find(|a| a.name == exact)
        .or_else(|| assets.iter().find(|a| a.name.ends_with(suffix)))
}

fn parse_release_info(json: &str, current_version: &str, install_kind: InstallKind) -> Result<UpdateInfo> {
    let release: GithubRelease =
        serde_json::from_str(json).map_err(|e| format!("invalid GitHub release JSON: {e}"))?;
    let tag = release.tag_name.trim().to_string();
    if tag.is_empty() {
        return Err("GitHub release missing tag_name".into());
    }
    let latest_version = tag.trim_start_matches(['v', 'V']).to_string();
    let release_url = if release.html_url.is_empty() {
        RELEASES_PAGE_URL.to_string()
    } else {
        release.html_url
    };
    let notes = release.body.unwrap_or_default();
    let update_available = is_newer(current_version, &latest_version);
    let selected = select_asset(&release.assets, install_kind, &tag, &latest_version);
    let sha256sums_url = release
        .assets
        .iter()
        .find(|a| a.name.eq_ignore_ascii_case("SHA256SUMS.txt"))
        .map(|a| a.browser_download_url.clone());

    Ok(UpdateInfo {
        current_version: current_version.to_string(),
        latest_version,
        tag,
        release_url,
        notes,
        update_available,
        install_kind,
        asset_name: selected.map(|a| a.name.clone()),
        asset_url: selected.map(|a| a.browser_download_url.clone()),
        asset_size: selected.map(|a| a.size),
        sha256sums_url,
    })
}

pub fn check_for_update() -> Result<UpdateInfo> {
    let json = http::get_text_with_headers(
        RELEASES_LATEST_URL,
        &[("Accept", "application/vnd.github+json")],
        API_TIMEOUT_SECS,
    )?;
    parse_release_info(&json, env!("CARGO_PKG_VERSION"), detect_install_kind())
}

/// FIPS 180-4 SHA-256 digest rendered as lowercase hex.
fn sha256_hex(bytes: &[u8]) -> String {
    const H0: [u32; 8] = [
        0x6a09_e667, 0xbb67_ae85, 0x3c6e_f372, 0xa54f_f53a,
        0x510e_527f, 0x9b05_688c, 0x1f83_d9ab, 0x5be0_cd19,
    ];
    const K: [u32; 64] = [
        0x428a_2f98, 0x7137_4491, 0xb5c0_fbcf, 0xe9b5_dba5, 0x3956_c25b, 0x59f1_11f1, 0x923f_82a4, 0xab1c_5ed5,
        0xd807_aa98, 0x1283_5b01, 0x2431_85be, 0x550c_7dc3, 0x72be_5d74, 0x80de_b1fe, 0x9bdc_06a7, 0xc19b_f174,
        0xe49b_69c1, 0xefbe_4786, 0x0fc1_9dc6, 0x240c_a1cc, 0x2de9_2c6f, 0x4a74_84aa, 0x5cb0_a9dc, 0x76f9_88da,
        0x983e_5152, 0xa831_c66d, 0xb003_27c8, 0xbf59_7fc7, 0xc6e0_0bf3, 0xd5a7_9147, 0x06ca_6351, 0x1429_2967,
        0x27b7_0a85, 0x2e1b_2138, 0x4d2c_6dfc, 0x5338_0d13, 0x650a_7354, 0x766a_0abb, 0x81c2_c92e, 0x9272_2c85,
        0xa2bf_e8a1, 0xa81a_664b, 0xc24b_8b70, 0xc76c_51a3, 0xd192_e819, 0xd699_0624, 0xf40e_3585, 0x106a_a070,
        0x19a4_c116, 0x1e37_6c08, 0x2748_774c, 0x34b0_bcb5, 0x391c_0cb3, 0x4ed8_aa4a, 0x5b9c_ca4f, 0x682e_6ff3,
        0x748f_82ee, 0x78a5_636f, 0x84c8_7814, 0x8cc7_0208, 0x90be_fffa, 0xa450_6ceb, 0xbef9_a3f7, 0xc671_78f2,
    ];

    fn compress(state: &mut [u32; 8], block: &[u8; 64]) {
        let mut w = [0u32; 64];
        let (words, _) = block.as_chunks::<4>();
        for (slot, &word) in w.iter_mut().zip(words) {
            *slot = u32::from_be_bytes(word);
        }
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16].wrapping_add(s0).wrapping_add(w[i - 7]).wrapping_add(s1);
        }
        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut h] = *state;
        for (&k, &wi) in K.iter().zip(&w) {
            let s1 = e.rotate_right(6) ^ e.rotate_right(11) ^ e.rotate_right(25);
            let ch = (e & f) ^ ((!e) & g);
            let t1 = h.wrapping_add(s1).wrapping_add(ch).wrapping_add(k).wrapping_add(wi);
            let s0 = a.rotate_right(2) ^ a.rotate_right(13) ^ a.rotate_right(22);
            let maj = (a & b) ^ (a & c) ^ (b & c);
            let t2 = s0.wrapping_add(maj);

            h = g;
            g = f;
            f = e;
            e = d.wrapping_add(t1);
            d = c;
            c = b;
            b = a;
            a = t1.wrapping_add(t2);
        }
        for (s, v) in state.iter_mut().zip([a, b, c, d, e, f, g, h]) {
            *s = s.wrapping_add(v);
        }
    }

    let mut state = H0;
    let (blocks, rem) = bytes.as_chunks::<64>();
    for block in blocks {
        compress(&mut state, block);
    }

    let bit_len = (bytes.len() as u64).wrapping_mul(8);
    let mut tail = [0u8; 128];
    tail[..rem.len()].copy_from_slice(rem);
    tail[rem.len()] = 0x80;
    if rem.len() < 56 {
        tail[56..64].copy_from_slice(&bit_len.to_be_bytes());
        let (tail_blocks, _) = tail.as_chunks::<64>();
        compress(&mut state, &tail_blocks[0]);
    } else {
        tail[120..128].copy_from_slice(&bit_len.to_be_bytes());
        let (tail_blocks, _) = tail.as_chunks::<64>();
        compress(&mut state, &tail_blocks[0]);
        compress(&mut state, &tail_blocks[1]);
    }

    let mut out = String::with_capacity(64);
    for word in state {
        let _ = write!(out, "{word:08x}");
    }
    out
}

fn parse_sha256sum(sums_text: &str, filename: &str) -> Option<String> {
    for line in sums_text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let Some((hash, rest)) = line.split_once(char::is_whitespace) else {
            continue;
        };
        if hash.len() != 64 || !hash.bytes().all(|b| b.is_ascii_hexdigit()) {
            continue;
        }
        let name = rest.trim_start().trim_start_matches('*');
        let normalized = name.strip_prefix("./").unwrap_or(name);
        if normalized == filename {
            return Some(hash.to_ascii_lowercase());
        }
    }
    None
}

fn manual_update_hint(info: &UpdateInfo) -> String {
    #[cfg(target_os = "linux")]
    if std::env::current_exe().ok().is_some_and(|p| p.starts_with("/nix/store")) {
        return format!(
            "AsusDisplay is managed by Nix. Update via your Nix flake/profile (e.g. `nix profile upgrade`) or download {} from {}.",
            info.tag, info.release_url
        );
    }
    format!(
        "AsusDisplay is managed by an external package manager (such as Nix or AUR). Update via your package manager or download {} from {}.",
        info.tag, info.release_url
    )
}

fn verify_downloaded_checksum(asset_path: &Path, asset_name: &str, sums_url: &str) -> Result<()> {
    let sums_text = http::get_text(sums_url, API_TIMEOUT_SECS)
        .map_err(|e| format!("failed to fetch SHA256SUMS.txt: {e}"))?;
    let expected = parse_sha256sum(&sums_text, asset_name)
        .ok_or_else(|| format!("checksum for {asset_name} not found in SHA256SUMS.txt"))?;
    let bytes = fs::read(asset_path).map_err(|e| format!("failed to read {}: {e}", asset_path.display()))?;
    let actual = sha256_hex(&bytes);
    if !actual.eq_ignore_ascii_case(&expected) {
        return Err(format!(
            "SHA-256 verification failed for {asset_name}: expected {expected}, got {actual}"
        ));
    }
    Ok(())
}

pub fn download_and_apply(
    info: &UpdateInfo,
    relaunch_gui: bool,
    interactive_cli: bool,
) -> Result<ApplyOutcome> {
    if !info.install_kind.can_self_update() {
        return Ok(ApplyOutcome::ManualRequired {
            message: manual_update_hint(info),
            url: info.release_url.clone(),
        });
    }
    let (Some(asset_name), Some(asset_url)) = (info.asset_name.as_deref(), info.asset_url.as_deref()) else {
        return Ok(ApplyOutcome::ManualRequired {
            message: format!(
                "No matching {} asset found for release {}. Download it manually from {}.",
                info.install_kind.label(),
                info.tag,
                info.release_url,
            ),
            url: info.release_url.clone(),
        });
    };
    if Path::new(asset_name).file_name() != Some(OsStr::new(asset_name)) {
        return Err(format!("unsafe release asset filename: {asset_name}"));
    }

    let stage_dir = std::env::temp_dir().join(format!("asusdisplay-update-{}", std::process::id()));
    let _ = fs::remove_dir_all(&stage_dir);
    fs::create_dir_all(&stage_dir).map_err(|e| format!("cannot create {}: {e}", stage_dir.display()))?;

    let asset_path = stage_dir.join(asset_name);
    http::download_file(asset_url, &asset_path, DOWNLOAD_TIMEOUT_SECS)?;

    if let Some(sums_url) = info.sha256sums_url.as_deref()
        && let Err(e) = verify_downloaded_checksum(&asset_path, asset_name, sums_url)
    {
        let _ = fs::remove_file(&asset_path);
        return Err(e);
    }

    apply_downloaded(info, &stage_dir, &asset_path, relaunch_gui, interactive_cli)
}

#[cfg(windows)]
fn apply_downloaded(
    info: &UpdateInfo,
    stage_dir: &Path,
    asset_path: &Path,
    relaunch_gui: bool,
    _interactive_cli: bool,
) -> Result<ApplyOutcome> {
    match info.install_kind {
        InstallKind::WindowsInstaller => apply_windows_installer(info, stage_dir, asset_path, relaunch_gui),
        InstallKind::WindowsPortable => apply_windows_portable(info, stage_dir, asset_path, relaunch_gui),
        _ => Ok(ApplyOutcome::ManualRequired {
            message: format!(
                "Cannot automatically apply {} update on Windows. Download {} from {}.",
                info.install_kind.label(),
                info.tag,
                info.release_url,
            ),
            url: info.release_url.clone(),
        }),
    }
}

#[cfg(windows)]
fn apply_windows_installer(
    info: &UpdateInfo,
    stage_dir: &Path,
    installer_path: &Path,
    relaunch_gui: bool,
) -> Result<ApplyOutcome> {
    use std::os::windows::process::CommandExt;
    use std::process::{Command, Stdio};

    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    const CREATE_NEW_PROCESS_GROUP: u32 = 0x0000_0200;

    let install_dir = std::env::current_exe()
        .ok()
        .and_then(|p| p.parent().map(|d| d.to_path_buf()));
    let installer = batch_escape(&installer_path.to_string_lossy());
    let relaunch = match (relaunch_gui, install_dir) {
        (true, Some(dir)) => {
            let gui = batch_escape(&dir.join("asusdisplay-gui.exe").to_string_lossy());
            format!("if errorlevel 1 goto cleanup\r\nif exist \"{gui}\" start \"\" \"{gui}\"\r\n")
        }
        _ => String::new(),
    };
    let script = format!(
        "@echo off\r\n\
         setlocal\r\n\
         ping 127.0.0.1 -n 3 >nul\r\n\
         \"{installer}\" /SILENT /SUPPRESSMSGBOXES /CLOSEAPPLICATIONS /NORESTART\r\n\
         {relaunch}\
         :cleanup\r\n\
         del /F /Q \"{installer}\" >nul 2>&1\r\n\
         (goto) 2>nul & del /F /Q \"%~f0\"\r\n"
    );
    let script_path = stage_dir.join("run-installer.cmd");
    fs::write(&script_path, script)
        .map_err(|e| format!("failed to write {}: {e}", script_path.display()))?;

    Command::new("cmd.exe")
        .args(["/D", "/C"])
        .arg(&script_path)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .creation_flags(CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP)
        .spawn()
        .map_err(|e| format!("failed to launch installer helper: {e}"))?;

    Ok(ApplyOutcome::Restarting(format!(
        "Launched installer for AsusDisplay {}.",
        info.tag
    )))
}

#[cfg(windows)]
fn apply_windows_portable(
    info: &UpdateInfo,
    stage_dir: &Path,
    zip_path: &Path,
    relaunch_gui: bool,
) -> Result<ApplyOutcome> {
    use std::os::windows::process::CommandExt;
    use std::process::{Command, Stdio};

    const CREATE_NO_WINDOW: u32 = 0x0800_0000;
    const CREATE_NEW_PROCESS_GROUP: u32 = 0x0000_0200;

    let extract_dir = stage_dir.join("extracted");
    fs::create_dir_all(&extract_dir)
        .map_err(|e| format!("cannot create {}: {e}", extract_dir.display()))?;

    let ps_cmd = format!(
        "Expand-Archive -LiteralPath {} -DestinationPath {} -Force",
        ps_single_quote(&zip_path.to_string_lossy()),
        ps_single_quote(&extract_dir.to_string_lossy()),
    );
    let output = Command::new("powershell.exe")
        .args(["-NoProfile", "-NonInteractive", "-Command", &ps_cmd])
        .creation_flags(CREATE_NO_WINDOW)
        .output()
        .map_err(|e| format!("failed to run powershell.exe: {e}"))?;
    if !output.status.success() {
        let stderr = String::from_utf8_lossy(&output.stderr);
        return Err(format!("failed to extract update zip: {}", stderr.trim()));
    }

    let src_dir = find_portable_bin_dir(&extract_dir)
        .ok_or_else(|| "extracted archive does not contain AsusDisplay executables".to_string())?;
    let exe_path =
        std::env::current_exe().map_err(|e| format!("cannot locate current executable: {e}"))?;
    let install_dir = exe_path
        .parent()
        .ok_or_else(|| "cannot determine installation directory".to_string())?;

    let script = build_portable_cmd(&src_dir, install_dir, zip_path, &extract_dir, relaunch_gui);
    let script_path = stage_dir.join("apply-update.cmd");
    fs::write(&script_path, script)
        .map_err(|e| format!("failed to write {}: {e}", script_path.display()))?;

    Command::new("cmd.exe")
        .args(["/D", "/C"])
        .arg(&script_path)
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .creation_flags(CREATE_NO_WINDOW | CREATE_NEW_PROCESS_GROUP)
        .spawn()
        .map_err(|e| format!("failed to launch updater script: {e}"))?;

    Ok(ApplyOutcome::Restarting(format!(
        "Staged portable update for AsusDisplay {}.",
        info.tag
    )))
}

#[cfg(windows)]
fn ps_single_quote(s: &str) -> String {
    format!("'{}'", s.replace('\'', "''"))
}

#[cfg(windows)]
fn batch_escape(s: &str) -> String {
    s.replace('%', "%%")
}

#[cfg(windows)]
fn find_portable_bin_dir(extract_dir: &Path) -> Option<std::path::PathBuf> {
    let has_bin = |d: &Path| {
        d.join("asusdisplay.exe").is_file() || d.join("asusdisplay-gui.exe").is_file()
    };
    if has_bin(extract_dir) {
        return Some(extract_dir.to_path_buf());
    }
    let entries = fs::read_dir(extract_dir).ok()?;
    for entry in entries.flatten() {
        let path = entry.path();
        if path.is_dir() && has_bin(&path) {
            return Some(path);
        }
    }
    None
}

#[cfg(windows)]
fn build_portable_cmd(
    src_dir: &Path,
    install_dir: &Path,
    zip_path: &Path,
    extract_dir: &Path,
    relaunch_gui: bool,
) -> String {
    let src = batch_escape(&src_dir.to_string_lossy());
    let dst = batch_escape(&install_dir.to_string_lossy());
    let zip = batch_escape(&zip_path.to_string_lossy());
    let ext = batch_escape(&extract_dir.to_string_lossy());
    let relaunch = if relaunch_gui {
        format!("if exist \"{dst}\\asusdisplay-gui.exe\" start \"\" \"{dst}\\asusdisplay-gui.exe\"\r\n")
    } else {
        String::new()
    };
    format!(
        "@echo off\r\n\
         setlocal\r\n\
         ping 127.0.0.1 -n 3 >nul\r\n\
         call :copy_retry \"{src}\\asusdisplay.exe\" \"{dst}\\asusdisplay.exe\"\r\n\
         call :copy_retry \"{src}\\asusdisplay-gui.exe\" \"{dst}\\asusdisplay-gui.exe\"\r\n\
         {relaunch}\
         del /F /Q \"{zip}\" >nul 2>&1\r\n\
         rd /S /Q \"{ext}\" >nul 2>&1\r\n\
         (goto) 2>nul & del /F /Q \"%~f0\"\r\n\
         \r\n\
         :copy_retry\r\n\
         if not exist \"%~1\" exit /b 0\r\n\
         for /L %%I in (1,1,10) do (\r\n\
           copy /Y \"%~1\" \"%~2\" >nul 2>&1 && exit /b 0\r\n\
           ping 127.0.0.1 -n 2 >nul\r\n\
         )\r\n\
         exit /b 1\r\n"
    )
}

#[cfg(target_os = "linux")]
fn apply_downloaded(
    info: &UpdateInfo,
    stage_dir: &Path,
    asset_path: &Path,
    relaunch_gui: bool,
    interactive_cli: bool,
) -> Result<ApplyOutcome> {
    match info.install_kind {
        InstallKind::LinuxAppImage => apply_linux_appimage(info, asset_path, relaunch_gui),
        InstallKind::LinuxDeb => apply_linux_deb(info, stage_dir, asset_path, relaunch_gui, interactive_cli),
        InstallKind::LinuxTarball => apply_linux_tarball(info, stage_dir, asset_path, relaunch_gui, interactive_cli),
        _ => Ok(ApplyOutcome::ManualRequired {
            message: format!(
                "Cannot automatically apply {} update on Linux. Download {} from {}.",
                info.install_kind.label(),
                info.tag,
                info.release_url,
            ),
            url: info.release_url.clone(),
        }),
    }
}

#[cfg(target_os = "linux")]
fn apply_linux_appimage(
    info: &UpdateInfo,
    downloaded_path: &Path,
    relaunch_gui: bool,
) -> Result<ApplyOutcome> {
    use std::os::unix::fs::PermissionsExt;
    use std::path::PathBuf;

    let appimage = std::env::var_os("APPIMAGE")
        .filter(|v| !v.is_empty())
        .ok_or_else(|| "APPIMAGE environment variable is not set".to_string())?;
    let appimage_path = PathBuf::from(appimage);
    let parent = match appimage_path.parent() {
        Some(p) if !p.as_os_str().is_empty() => p,
        _ => Path::new("."),
    };
    let file_name = appimage_path
        .file_name()
        .ok_or_else(|| "invalid APPIMAGE path".to_string())?
        .to_string_lossy();
    let tmp_path = parent.join(format!(".{file_name}.update.tmp"));

    fs::copy(downloaded_path, &tmp_path)
        .map_err(|e| format!("failed to stage AppImage to {}: {e}", tmp_path.display()))?;
    if let Err(e) = fs::set_permissions(&tmp_path, fs::Permissions::from_mode(0o755)) {
        let _ = fs::remove_file(&tmp_path);
        return Err(format!("failed to chmod {}: {e}", tmp_path.display()));
    }
    if let Err(e) = fs::rename(&tmp_path, &appimage_path) {
        let _ = fs::remove_file(&tmp_path);
        return Err(format!("failed to replace {}: {e}", appimage_path.display()));
    }
    let _ = fs::remove_dir_all(downloaded_path.parent().unwrap_or(downloaded_path));

    if relaunch_gui {
        spawn_linux_relaunch(&appimage_path, true);
    }

    Ok(ApplyOutcome::Restarting(format!(
        "Updated AppImage to AsusDisplay {}.",
        info.tag
    )))
}

#[cfg(target_os = "linux")]
fn apply_linux_deb(
    info: &UpdateInfo,
    stage_dir: &Path,
    deb_path: &Path,
    relaunch_gui: bool,
    interactive_cli: bool,
) -> Result<ApplyOutcome> {
    use std::os::unix::fs::PermissionsExt;

    fs::set_permissions(stage_dir, fs::Permissions::from_mode(0o755))
        .map_err(|e| format!("failed to chmod {}: {e}", stage_dir.display()))?;
    fs::set_permissions(deb_path, fs::Permissions::from_mode(0o644))
        .map_err(|e| format!("failed to chmod {}: {e}", deb_path.display()))?;

    let canonical_deb = fs::canonicalize(deb_path).unwrap_or_else(|_| deb_path.to_path_buf());
    let args = [OsStr::new("install"), OsStr::new("-y"), canonical_deb.as_os_str()];
    let status = if is_effective_root() {
        run_cmd("apt-get", &args, interactive_cli).map_err(CmdErr::into_message)
    } else {
        run_elevated("apt-get", &args, interactive_cli)
    };

    if let Err(reason) = status {
        return Ok(ApplyOutcome::ManualRequired {
            message: format!(
                "Automatic .deb installation failed ({reason}). Run manually:\n  sudo apt install {}",
                canonical_deb.display()
            ),
            url: info.release_url.clone(),
        });
    }

    let _ = fs::remove_dir_all(stage_dir);
    if relaunch_gui {
        spawn_linux_relaunch(Path::new("/usr/bin/asusdisplay-gui"), false);
    }

    Ok(ApplyOutcome::Restarting(format!(
        "Installed AsusDisplay {} (.deb).",
        info.tag
    )))
}

#[cfg(target_os = "linux")]
fn apply_linux_tarball(
    info: &UpdateInfo,
    stage_dir: &Path,
    tarball_path: &Path,
    relaunch_gui: bool,
    interactive_cli: bool,
) -> Result<ApplyOutcome> {
    use std::os::unix::fs::PermissionsExt;
    use std::process::Command;

    fs::set_permissions(stage_dir, fs::Permissions::from_mode(0o755))
        .map_err(|e| format!("failed to chmod {}: {e}", stage_dir.display()))?;
    let extract_dir = stage_dir.join("extracted");
    fs::create_dir_all(&extract_dir)
        .map_err(|e| format!("cannot create {}: {e}", extract_dir.display()))?;
    fs::set_permissions(&extract_dir, fs::Permissions::from_mode(0o755))
        .map_err(|e| format!("failed to chmod {}: {e}", extract_dir.display()))?;

    let out = Command::new("tar")
        .arg("-xzf")
        .arg(tarball_path)
        .arg("-C")
        .arg(&extract_dir)
        .output()
        .map_err(|e| format!("failed to run tar: {e}"))?;
    if !out.status.success() {
        return Err(format!(
            "tar failed to extract {}: {}",
            tarball_path.display(),
            String::from_utf8_lossy(&out.stderr).trim()
        ));
    }

    let install_sh = find_install_script(&extract_dir)
        .ok_or_else(|| "extracted tarball does not contain install.sh".to_string())?;
    let canonical_sh = fs::canonicalize(&install_sh).unwrap_or(install_sh);
    let _ = fs::set_permissions(&canonical_sh, fs::Permissions::from_mode(0o755));

    let args = [canonical_sh.as_os_str()];
    let status = if is_effective_root() {
        run_cmd("sh", &args, interactive_cli).map_err(CmdErr::into_message)
    } else {
        run_elevated("sh", &args, interactive_cli)
    };

    if let Err(reason) = status {
        return Ok(ApplyOutcome::ManualRequired {
            message: format!(
                "Automatic tarball installation failed ({reason}). Run manually:\n  sudo sh {}",
                canonical_sh.display()
            ),
            url: info.release_url.clone(),
        });
    }

    let _ = fs::remove_dir_all(stage_dir);
    if relaunch_gui {
        let gui_bin = if Path::new("/usr/local/bin/asusdisplay-gui").is_file() {
            Path::new("/usr/local/bin/asusdisplay-gui")
        } else {
            Path::new("asusdisplay-gui")
        };
        spawn_linux_relaunch(gui_bin, false);
    }

    Ok(ApplyOutcome::Restarting(format!(
        "Installed AsusDisplay {} from tarball.",
        info.tag
    )))
}

/// Wait for the current process to exit (releasing its single-instance IPC socket) before launching the new GUI.
#[cfg(target_os = "linux")]
fn spawn_linux_relaunch(exe: &Path, clear_appimage_env: bool) {
    use std::process::{Command, Stdio};

    let mut cmd = Command::new("sh");
    cmd.args([
        "-c",
        "pid=\"$1\"; shift; i=0; while kill -0 \"$pid\" 2>/dev/null && [ \"$i\" -lt 50 ]; do sleep 0.2; i=$((i + 1)); done; exec \"$@\"",
        "_",
    ])
    .arg(std::process::id().to_string())
    .arg(exe)
    .stdin(Stdio::null())
    .stdout(Stdio::null())
    .stderr(Stdio::null());
    if clear_appimage_env {
        cmd.env_remove("APPDIR")
            .env_remove("APPIMAGE")
            .env_remove("ARGV0");
    }
    let _ = cmd.spawn();
}

#[cfg(target_os = "linux")]
fn find_install_script(extract_dir: &Path) -> Option<std::path::PathBuf> {
    let direct = extract_dir.join("install.sh");
    if direct.is_file() {
        return Some(direct);
    }
    let entries = fs::read_dir(extract_dir).ok()?;
    for entry in entries.flatten() {
        let candidate = entry.path().join("install.sh");
        if candidate.is_file() {
            return Some(candidate);
        }
    }
    None
}

#[cfg(target_os = "linux")]
fn is_effective_root() -> bool {
    // SAFETY: geteuid is a stateless POSIX syscall with no preconditions.
    unsafe { libc::geteuid() == 0 }
}

#[cfg(target_os = "linux")]
enum CmdErr {
    NotFound(String),
    Failed(String),
}

#[cfg(target_os = "linux")]
impl CmdErr {
    fn into_message(self) -> String {
        match self {
            Self::NotFound(m) | Self::Failed(m) => m,
        }
    }
}

#[cfg(target_os = "linux")]
fn run_cmd(program: &str, args: &[&OsStr], inherit_io: bool) -> std::result::Result<(), CmdErr> {
    use std::process::{Command, Stdio};

    let mut cmd = Command::new(program);
    cmd.args(args);
    let map_spawn_err = |e: std::io::Error| {
        if e.kind() == std::io::ErrorKind::NotFound {
            CmdErr::NotFound(format!("{program} not found"))
        } else {
            CmdErr::Failed(format!("failed to run {program}: {e}"))
        }
    };

    if inherit_io {
        let status = cmd
            .stdin(Stdio::inherit())
            .stdout(Stdio::inherit())
            .stderr(Stdio::inherit())
            .status()
            .map_err(map_spawn_err)?;
        if status.success() {
            Ok(())
        } else {
            Err(CmdErr::Failed(format!("{program} exited with {status}")))
        }
    } else {
        let out = cmd.output().map_err(map_spawn_err)?;
        if out.status.success() {
            Ok(())
        } else {
            let msg = String::from_utf8_lossy(&out.stderr).trim().to_string();
            Err(CmdErr::Failed(if msg.is_empty() {
                format!("{program} exited with {}", out.status)
            } else {
                msg
            }))
        }
    }
}

#[cfg(target_os = "linux")]
fn run_elevated(program: &str, args: &[&OsStr], interactive_cli: bool) -> Result<()> {
    let run_with = |elevator: &str, extra: &[&str], inherit_io: bool| {
        let mut full: Vec<&OsStr> = Vec::with_capacity(extra.len() + 1 + args.len());
        for &flag in extra {
            full.push(OsStr::new(flag));
        }
        full.push(OsStr::new(program));
        full.extend_from_slice(args);
        run_cmd(elevator, &full, inherit_io)
    };

    if interactive_cli {
        match run_with("sudo", &[], true) {
            Ok(()) => Ok(()),
            Err(CmdErr::NotFound(_)) => run_with("pkexec", &[], false).map_err(CmdErr::into_message),
            Err(e) => Err(e.into_message()),
        }
    } else {
        match run_with("pkexec", &[], false) {
            Ok(()) => Ok(()),
            Err(CmdErr::NotFound(_)) => run_with("sudo", &["-n"], false).map_err(CmdErr::into_message),
            Err(e) => Err(e.into_message()),
        }
    }
}

#[cfg(not(any(windows, target_os = "linux")))]
fn apply_downloaded(
    info: &UpdateInfo,
    _stage_dir: &Path,
    _asset_path: &Path,
    _relaunch_gui: bool,
    _interactive_cli: bool,
) -> Result<ApplyOutcome> {
    Ok(ApplyOutcome::ManualRequired {
        message: manual_update_hint(info),
        url: info.release_url.clone(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    const SAMPLE_RELEASE_JSON: &str = r####"{
        "tag_name": "v0.4.0",
        "html_url": "https://github.com/KharalDipendra/AsusDisplay/releases/tag/v0.4.0",
        "body": "### What's New\n- Auto-updater support",
        "assets": [
            {
                "name": "AsusDisplay-0.4.0-Setup-x86_64.exe",
                "browser_download_url": "https://example.invalid/AsusDisplay-0.4.0-Setup-x86_64.exe",
                "size": 12345678
            },
            {
                "name": "asusdisplay-v0.4.0-windows-x86_64.zip",
                "browser_download_url": "https://example.invalid/asusdisplay-v0.4.0-windows-x86_64.zip",
                "size": 9876543
            },
            {
                "name": "AsusDisplay-0.4.0-x86_64.AppImage",
                "browser_download_url": "https://example.invalid/AsusDisplay-0.4.0-x86_64.AppImage",
                "size": 15000000
            },
            {
                "name": "asusdisplay_0.4.0_amd64.deb",
                "browser_download_url": "https://example.invalid/asusdisplay_0.4.0_amd64.deb",
                "size": 8000000
            },
            {
                "name": "asusdisplay-v0.4.0-linux-x86_64.tar.gz",
                "browser_download_url": "https://example.invalid/asusdisplay-v0.4.0-linux-x86_64.tar.gz",
                "size": 7500000
            },
            {
                "name": "SHA256SUMS.txt",
                "browser_download_url": "https://example.invalid/SHA256SUMS.txt",
                "size": 512
            }
        ]
    }"####;

    #[test]
    fn semver_comparison() {
        assert!(is_newer("0.3.2", "0.3.3"));
        assert!(is_newer("0.3.2", "v0.3.10"));
        assert!(is_newer("v0.3.2", "0.4.0"));
        assert!(is_newer("0.3.2", "1.0.0"));
        assert!(is_newer("0.4.0-rc.1", "0.4.0"));
        assert!(is_newer("0.4.0-rc.2", "0.4.0-rc.10"));

        assert!(!is_newer("0.3.2", "0.3.2"));
        assert!(!is_newer("v0.3.2", "0.3.2"));
        assert!(!is_newer("0.3.10", "0.3.2"));
        assert!(!is_newer("0.4.0", "0.3.9"));
        assert!(!is_newer("1.0.0", "0.9.9"));
        assert!(!is_newer("0.4.0", "0.4.0-rc.1"));
        assert!(!is_newer("not-a-version", "0.4.0"));
        assert!(!is_newer("0.3.2", "not-a-version"));
    }

    #[test]
    fn sha256_nist_test_vectors() {
        assert_eq!(
            sha256_hex(b""),
            "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"
        );
        assert_eq!(
            sha256_hex(b"abc"),
            "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"
        );
        // 56 bytes exercises the two-block padding path.
        assert_eq!(
            sha256_hex(b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"),
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
        );
    }

    #[test]
    fn parses_sha256sums_formats() {
        let sums = "\
# comment line
e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  AsusDisplay-0.4.0-Setup-x86_64.exe
BA7816BF8F01CFEA414140DE5DAE2223B00361A396177A9CB410FF61F20015AD *asusdisplay-v0.4.0-windows-x86_64.zip
248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1  ./asusdisplay_0.4.0_amd64.deb
not-a-hash  broken.bin
";
        assert_eq!(
            parse_sha256sum(sums, "AsusDisplay-0.4.0-Setup-x86_64.exe").as_deref(),
            Some("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")
        );
        assert_eq!(
            parse_sha256sum(sums, "asusdisplay-v0.4.0-windows-x86_64.zip").as_deref(),
            Some("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")
        );
        assert_eq!(
            parse_sha256sum(sums, "asusdisplay_0.4.0_amd64.deb").as_deref(),
            Some("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")
        );
        assert_eq!(parse_sha256sum(sums, "broken.bin"), None);
        assert_eq!(parse_sha256sum(sums, "missing.tar.gz"), None);
    }

    #[test]
    fn parses_release_and_selects_assets_for_every_install_kind() {
        let cases = [
            (
                InstallKind::WindowsInstaller,
                Some("AsusDisplay-0.4.0-Setup-x86_64.exe"),
                Some(12345678),
            ),
            (
                InstallKind::WindowsPortable,
                Some("asusdisplay-v0.4.0-windows-x86_64.zip"),
                Some(9876543),
            ),
            (
                InstallKind::LinuxAppImage,
                Some("AsusDisplay-0.4.0-x86_64.AppImage"),
                Some(15000000),
            ),
            (
                InstallKind::LinuxDeb,
                Some("asusdisplay_0.4.0_amd64.deb"),
                Some(8000000),
            ),
            (
                InstallKind::LinuxTarball,
                Some("asusdisplay-v0.4.0-linux-x86_64.tar.gz"),
                Some(7500000),
            ),
            (InstallKind::ExternalPackageManager, None, None),
        ];

        for (kind, expected_name, expected_size) in cases {
            let info = parse_release_info(SAMPLE_RELEASE_JSON, "0.3.2", kind).unwrap();
            assert_eq!(info.current_version, "0.3.2");
            assert_eq!(info.latest_version, "0.4.0");
            assert_eq!(info.tag, "v0.4.0");
            assert!(info.update_available);
            assert_eq!(info.install_kind, kind);
            assert_eq!(info.asset_name.as_deref(), expected_name);
            assert_eq!(info.asset_size, expected_size);
            assert_eq!(
                info.sha256sums_url.as_deref(),
                Some("https://example.invalid/SHA256SUMS.txt")
            );
            assert!(!kind.label().is_empty());
            assert_eq!(
                kind.can_self_update(),
                kind != InstallKind::ExternalPackageManager
            );
        }

        // Suffix fallback and null release body.
        let suffix_json = r#"{
            "tag_name": "v0.5.0",
            "html_url": "https://example.invalid/release",
            "body": null,
            "assets": [
                {
                    "name": "CustomName-x86_64.AppImage",
                    "browser_download_url": "https://example.invalid/custom.AppImage",
                    "size": 42
                }
            ]
        }"#;
        let info = parse_release_info(suffix_json, "0.5.0", InstallKind::LinuxAppImage).unwrap();
        assert!(!info.update_available);
        assert_eq!(info.notes, "");
        assert_eq!(info.asset_name.as_deref(), Some("CustomName-x86_64.AppImage"));
    }

    #[test]
    fn external_package_manager_returns_manual_required() {
        let info = parse_release_info(SAMPLE_RELEASE_JSON, "0.3.2", InstallKind::ExternalPackageManager)
            .unwrap();
        let outcome = download_and_apply(&info, false, true).unwrap();
        assert!(matches!(outcome, ApplyOutcome::ManualRequired { .. }));

        let mut missing_asset =
            parse_release_info(SAMPLE_RELEASE_JSON, "0.3.2", InstallKind::WindowsPortable).unwrap();
        missing_asset.asset_url = None;
        let outcome = download_and_apply(&missing_asset, false, true).unwrap();
        assert!(matches!(outcome, ApplyOutcome::ManualRequired { .. }));
    }

    #[test]
    fn install_kind_serializes_as_kebab_case() {
        let json = serde_json::to_string(&InstallKind::WindowsInstaller).unwrap();
        assert_eq!(json, "\"windows-installer\"");
        let parsed: InstallKind = serde_json::from_str("\"external-package-manager\"").unwrap();
        assert_eq!(parsed, InstallKind::ExternalPackageManager);
    }
}
