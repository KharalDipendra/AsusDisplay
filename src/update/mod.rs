//! Layer 3: zero-dependency GitHub Releases auto-updater with streaming SHA-NI SHA-256 verification.

mod apply;

use std::{cmp::Ordering, ffi::OsStr, fs, path::Path, sync::OnceLock};
use serde::{Deserialize, Serialize};
use crate::{protocol::Result, transport::http};

const RELEASES_LATEST_URL: &str = "https://api.github.com/repos/KharalDipendra/AsusDisplay/releases/latest";
const RELEASES_PAGE_URL: &str = "https://github.com/KharalDipendra/AsusDisplay/releases/latest";
const API_TIMEOUT_SECS: u32 = 10;
const DOWNLOAD_TIMEOUT_SECS: u32 = 120;
const H0: [u32; 8] = [0x6a09_e667, 0xbb67_ae85, 0x3c6e_f372, 0xa54f_f53a, 0x510e_527f, 0x9b05_688c, 0x1f83_d9ab, 0x5be0_cd19];
#[rustfmt::skip]
const K: [u32; 64] = [
    0x428a_2f98,0x7137_4491,0xb5c0_fbcf,0xe9b5_dba5,0x3956_c25b,0x59f1_11f1,0x923f_82a4,0xab1c_5ed5,0xd807_aa98,0x1283_5b01,0x2431_85be,0x550c_7dc3,0x72be_5d74,0x80de_b1fe,0x9bdc_06a7,0xc19b_f174,
    0xe49b_69c1,0xefbe_4786,0x0fc1_9dc6,0x240c_a1cc,0x2de9_2c6f,0x4a74_84aa,0x5cb0_a9dc,0x76f9_88da,0x983e_5152,0xa831_c66d,0xb003_27c8,0xbf59_7fc7,0xc6e0_0bf3,0xd5a7_9147,0x06ca_6351,0x1429_2967,
    0x27b7_0a85,0x2e1b_2138,0x4d2c_6dfc,0x5338_0d13,0x650a_7354,0x766a_0abb,0x81c2_c92e,0x9272_2c85,0xa2bf_e8a1,0xa81a_664b,0xc24b_8b70,0xc76c_51a3,0xd192_e819,0xd699_0624,0xf40e_3585,0x106a_a070,
    0x19a4_c116,0x1e37_6c08,0x2748_774c,0x34b0_bcb5,0x391c_0cb3,0x4ed8_aa4a,0x5b9c_ca4f,0x682e_6ff3,0x748f_82ee,0x78a5_636f,0x84c8_7814,0x8cc7_0208,0x90be_fffa,0xa450_6ceb,0xbef9_a3f7,0xc671_78f2,
];

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize)]
#[serde(rename_all = "kebab-case")]
pub enum InstallKind { WindowsInstaller, WindowsPortable, LinuxAppImage, LinuxDeb, LinuxTarball, ExternalPackageManager }

impl InstallKind {
    pub fn label(self) -> &'static str {
        match self {
            Self::WindowsInstaller => "Windows Installer", Self::WindowsPortable => "Windows Portable",
            Self::LinuxAppImage => "Linux AppImage", Self::LinuxDeb => "Debian/Ubuntu (.deb)",
            Self::LinuxTarball => "Linux Tarball", Self::ExternalPackageManager => "External Package Manager",
        }
    }
    pub fn can_self_update(self) -> bool { !matches!(self, Self::ExternalPackageManager) }
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct UpdateInfo {
    pub current_version: String, pub latest_version: String, pub tag: String, pub release_url: String, pub notes: String,
    pub update_available: bool, pub install_kind: InstallKind,
    pub asset_name: Option<String>, pub asset_url: Option<String>, pub asset_size: Option<u64>, pub sha256sums_url: Option<String>,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum ApplyOutcome { Restarting(String), ManualRequired { message: String, url: String } }

#[derive(Debug, Deserialize)]
struct GithubRelease { tag_name: String, #[serde(default)] html_url: String, #[serde(default)] body: Option<String>, #[serde(default)] assets: Vec<GithubAsset> }
#[derive(Debug, Deserialize)]
struct GithubAsset { name: String, browser_download_url: String, #[serde(default)] size: u64 }

/// Streaming FIPS 180-4 SHA-256 hasher with runtime-dispatched x86_64 SHA-NI hardware acceleration.
#[derive(Clone)]
pub struct Sha256 { state: [u32; 8], buf: [u8; 64], buf_len: usize, total_len: u64 }
impl Default for Sha256 { fn default() -> Self { Self::new() } }

impl Sha256 {
    pub fn new() -> Self { Self { state: H0, buf: [0; 64], buf_len: 0, total_len: 0 } }
    fn update_with(&mut self, mut data: &[u8], compress: fn(&mut [u32; 8], &[[u8; 64]])) {
        self.total_len = self.total_len.wrapping_add(data.len() as u64);
        if self.buf_len > 0 {
            let take = (64 - self.buf_len).min(data.len());
            self.buf[self.buf_len..self.buf_len + take].copy_from_slice(&data[..take]);
            self.buf_len += take; data = &data[take..];
            if self.buf_len == 64 { let b = self.buf; compress(&mut self.state, std::slice::from_ref(&b)); self.buf_len = 0; }
        }
        let (blocks, rem) = data.as_chunks::<64>();
        if !blocks.is_empty() { compress(&mut self.state, blocks); }
        if !rem.is_empty() { self.buf[..rem.len()].copy_from_slice(rem); self.buf_len = rem.len(); }
    }
    fn finalize_with(mut self, compress: fn(&mut [u32; 8], &[[u8; 64]])) -> [u8; 32] {
        let (bit_len, mut tail) = (self.total_len.wrapping_mul(8), [0u8; 128]);
        tail[..self.buf_len].copy_from_slice(&self.buf[..self.buf_len]);
        tail[self.buf_len] = 0x80;
        let n = if self.buf_len < 56 { tail[56..64].copy_from_slice(&bit_len.to_be_bytes()); 1 } else { tail[120..128].copy_from_slice(&bit_len.to_be_bytes()); 2 };
        compress(&mut self.state, &tail.as_chunks::<64>().0[..n]);
        let mut out = [0u8; 32];
        for (slot, word) in out.chunks_exact_mut(4).zip(self.state) { slot.copy_from_slice(&word.to_be_bytes()); }
        out
    }
    pub fn update(&mut self, data: &[u8]) { self.update_with(data, compress_blocks); }
    pub fn finalize_bytes(self) -> [u8; 32] { self.finalize_with(compress_blocks) }
    pub fn finalize_hex(self) -> String { digest_to_hex(&self.finalize_bytes()) }
}

fn digest_to_hex(digest: &[u8; 32]) -> String {
    const HEX: &[u8; 16] = b"0123456789abcdef";
    let mut out = [0u8; 64];
    for (i, &b) in digest.iter().enumerate() { out[2 * i] = HEX[(b >> 4) as usize]; out[2 * i + 1] = HEX[(b & 0x0F) as usize]; }
    String::from_utf8(out.to_vec()).unwrap_or_default()
}

pub fn sha256_hex(bytes: &[u8]) -> String { let mut h = Sha256::new(); h.update(bytes); h.finalize_hex() }

#[inline]
fn compress_blocks(state: &mut [u32; 8], blocks: &[[u8; 64]]) {
    #[cfg(target_arch = "x86_64")]
    if std::is_x86_feature_detected!("sha") && std::is_x86_feature_detected!("sse4.1") && std::is_x86_feature_detected!("ssse3") {
        // SAFETY: runtime feature detection verified SHA-NI, SSE4.1, and SSSE3.
        unsafe { compress_blocks_sha_ni(state, blocks) };
        return;
    }
    compress_blocks_scalar(state, blocks);
}

#[cfg(target_arch = "x86_64")]
#[target_feature(enable = "sha,sse4.1,ssse3")]
unsafe fn compress_blocks_sha_ni(state: &mut [u32; 8], blocks: &[[u8; 64]]) {
    use std::arch::x86_64::*;
    // SAFETY: target_feature enables SHA-NI/SSE4.1/SSSE3; block & K pointers are in-bounds.
    unsafe {
        let shuf = _mm_set_epi64x(0x0c0d_0e0f_0809_0a0b, 0x0405_0607_0001_0203);
        let mut abef = _mm_set_epi32(state[0] as i32, state[1] as i32, state[4] as i32, state[5] as i32);
        let mut cdgh = _mm_set_epi32(state[2] as i32, state[3] as i32, state[6] as i32, state[7] as i32);
        macro_rules! r4 { ($m:expr, $k:expr) => {{ let wk = _mm_add_epi32($m, _mm_loadu_si128(K.as_ptr().add($k).cast())); cdgh = _mm_sha256rnds2_epu32(cdgh, abef, wk); abef = _mm_sha256rnds2_epu32(abef, cdgh, _mm_shuffle_epi32(wk, 0x0E)); }}; }
        macro_rules! msg { ($m0:expr,$m1:expr,$m2:expr,$m3:expr) => {{ $m0 = _mm_sha256msg2_epu32(_mm_add_epi32(_mm_sha256msg1_epu32($m0, $m1), _mm_alignr_epi8($m3, $m2, 4)), $m3); }}; }
        for block in blocks {
            let (abef_s, cdgh_s, p) = (abef, cdgh, block.as_ptr());
            let mut m0 = _mm_shuffle_epi8(_mm_loadu_si128(p.cast()), shuf); r4!(m0, 0);
            let mut m1 = _mm_shuffle_epi8(_mm_loadu_si128(p.add(16).cast()), shuf); r4!(m1, 4);
            let mut m2 = _mm_shuffle_epi8(_mm_loadu_si128(p.add(32).cast()), shuf); r4!(m2, 8);
            let mut m3 = _mm_shuffle_epi8(_mm_loadu_si128(p.add(48).cast()), shuf); r4!(m3, 12);
            for k in [16usize, 32, 48] {
                msg!(m0,m1,m2,m3); r4!(m0, k); msg!(m1,m2,m3,m0); r4!(m1, k + 4);
                msg!(m2,m3,m0,m1); r4!(m2, k + 8); msg!(m3,m0,m1,m2); r4!(m3, k + 12);
            }
            abef = _mm_add_epi32(abef, abef_s); cdgh = _mm_add_epi32(cdgh, cdgh_s);
        }
        let (mut ta, mut tc) = ([0u32; 4], [0u32; 4]);
        _mm_storeu_si128(ta.as_mut_ptr().cast(), abef); _mm_storeu_si128(tc.as_mut_ptr().cast(), cdgh);
        *state = [ta[3], ta[2], tc[3], tc[2], ta[1], ta[0], tc[1], tc[0]];
    }
}

fn compress_blocks_scalar(state: &mut [u32; 8], blocks: &[[u8; 64]]) {
    for block in blocks {
        let mut w = [0u32; 64];
        for (slot, &word) in w.iter_mut().zip(block.as_chunks::<4>().0) { *slot = u32::from_be_bytes(word); }
        for i in 16..64 {
            let s0 = w[i - 15].rotate_right(7) ^ w[i - 15].rotate_right(18) ^ (w[i - 15] >> 3);
            let s1 = w[i - 2].rotate_right(17) ^ w[i - 2].rotate_right(19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16].wrapping_add(s0).wrapping_add(w[i - 7]).wrapping_add(s1);
        }
        let [mut a, mut b, mut c, mut d, mut e, mut f, mut g, mut h] = *state;
        macro_rules! r { ($a:ident,$b:ident,$c:ident,$d:ident,$e:ident,$f:ident,$g:ident,$h:ident,$i:expr) => {{
            let t1 = $h.wrapping_add($e.rotate_right(6) ^ $e.rotate_right(11) ^ $e.rotate_right(25)).wrapping_add(($e & $f) ^ ((!$e) & $g)).wrapping_add(K[$i]).wrapping_add(w[$i]);
            $d = $d.wrapping_add(t1); $h = t1.wrapping_add(($a.rotate_right(2) ^ $a.rotate_right(13) ^ $a.rotate_right(22)).wrapping_add(($a & $b) ^ ($a & $c) ^ ($b & $c)));
        }}; }
        for i in (0..64).step_by(8) {
            r!(a,b,c,d,e,f,g,h,i);   r!(h,a,b,c,d,e,f,g,i+1); r!(g,h,a,b,c,d,e,f,i+2); r!(f,g,h,a,b,c,d,e,i+3);
            r!(e,f,g,h,a,b,c,d,i+4); r!(d,e,f,g,h,a,b,c,i+5); r!(c,d,e,f,g,h,a,b,i+6); r!(b,c,d,e,f,g,h,a,i+7);
        }
        for (s, v) in state.iter_mut().zip([a, b, c, d, e, f, g, h]) { *s = s.wrapping_add(v); }
    }
}

fn digits_u64(s: &str) -> Option<u64> { (!s.is_empty() && s.bytes().all(|b| b.is_ascii_digit())).then(|| s.parse().ok()).flatten() }

fn parse_semver(raw: &str) -> Option<([u64; 3], Option<&str>)> {
    let t = raw.trim();
    let wb = t.strip_prefix(['v', 'V']).unwrap_or(t).split('+').next()?;
    let (core, pre) = match wb.split_once('-') { Some((c, p)) if !p.is_empty() => (c, Some(p)), _ => (wb, None) };
    let mut parts = core.split('.');
    let major = digits_u64(parts.next()?)?;
    let minor = parts.next().map_or(Some(0), digits_u64)?;
    let patch = parts.next().map_or(Some(0), digits_u64)?;
    parts.next().is_none().then_some(([major, minor, patch], pre))
}

fn cmp_prerelease(a: &str, b: &str) -> Ordering {
    a.split('.').zip(b.split('.')).find_map(|(pa, pb)| {
        let ord = match (digits_u64(pa), digits_u64(pb)) {
            (Some(na), Some(nb)) => na.cmp(&nb), (Some(_), None) => Ordering::Less, (None, Some(_)) => Ordering::Greater, (None, None) => pa.cmp(pb),
        };
        (ord != Ordering::Equal).then_some(ord)
    }).unwrap_or_else(|| a.split('.').count().cmp(&b.split('.').count()))
}

pub fn is_newer(current: &str, latest: &str) -> bool {
    let (Some((cc, cp)), Some((lc, lp))) = (parse_semver(current), parse_semver(latest)) else { return false };
    match lc.cmp(&cc) {
        Ordering::Greater => true, Ordering::Less => false,
        Ordering::Equal => match (cp, lp) { (Some(_), None) => true, (None, _) => false, (Some(c), Some(l)) => cmp_prerelease(l, c) == Ordering::Greater },
    }
}

pub fn is_allowed_release_url(url: &str) -> bool {
    http::parse_url(url).is_ok_and(|p| p.https && p.port == 443
        && ["github.com", "objects.githubusercontent.com", "release-assets.githubusercontent.com"].iter().any(|h| p.host.eq_ignore_ascii_case(h)))
}

fn detect_install_kind() -> InstallKind {
    static KIND: OnceLock<InstallKind> = OnceLock::new();
    *KIND.get_or_init(|| {
        #[cfg(windows)]
        { if std::env::current_exe().ok().and_then(|p| p.parent().map(|d| d.join("unins000.exe").is_file())).unwrap_or(false) { InstallKind::WindowsInstaller } else { InstallKind::WindowsPortable } }
        #[cfg(target_os = "linux")]
        {
            use crate::platform::unix::run_cmd;
            if std::env::var_os("APPIMAGE").is_some_and(|v| !v.is_empty()) { return InstallKind::LinuxAppImage; }
            if std::env::current_exe().ok().is_some_and(|p| p.starts_with("/nix/store")) { return InstallKind::ExternalPackageManager; }
            if run_cmd("dpkg-query", &["-W", "-f=${Status}", "asusdisplay"]).is_some_and(|s| s.contains("install ok installed")) { return InstallKind::LinuxDeb; }
            if run_cmd("pacman", &["-Qq", "asusdisplay"]).is_some() { return InstallKind::ExternalPackageManager; }
            InstallKind::LinuxTarball
        }
    })
}

fn parse_release_info(json: &str, current_version: &str, install_kind: InstallKind) -> Result<UpdateInfo> {
    let release: GithubRelease = serde_json::from_str(json).map_err(|e| format!("invalid GitHub release JSON: {e}"))?;
    let tag = release.tag_name.trim().to_string();
    if tag.is_empty() { return Err("GitHub release missing tag_name".into()); }
    let latest_version = tag.strip_prefix(['v', 'V']).unwrap_or(&tag).to_string();
    let selected = match install_kind {
        InstallKind::WindowsInstaller => Some((format!("AsusDisplay-{latest_version}-Setup-x86_64.exe"), "-Setup-x86_64.exe")),
        InstallKind::WindowsPortable => Some((format!("asusdisplay-{tag}-windows-x86_64.zip"), "-windows-x86_64.zip")),
        InstallKind::LinuxAppImage => Some((format!("AsusDisplay-{latest_version}-x86_64.AppImage"), ".AppImage")),
        InstallKind::LinuxDeb => Some((format!("asusdisplay_{latest_version}_amd64.deb"), "_amd64.deb")),
        InstallKind::LinuxTarball => Some((format!("asusdisplay-{tag}-linux-x86_64.tar.gz"), "-linux-x86_64.tar.gz")),
        InstallKind::ExternalPackageManager => None,
    }.and_then(|(exact, sfx)| release.assets.iter().find(|a| a.name == exact).or_else(|| release.assets.iter().find(|a| a.name.ends_with(sfx))));
    Ok(UpdateInfo {
        current_version: current_version.into(), update_available: is_newer(current_version, &latest_version), latest_version, tag,
        release_url: if release.html_url.is_empty() { RELEASES_PAGE_URL.into() } else { release.html_url }, notes: release.body.unwrap_or_default(), install_kind,
        asset_name: selected.map(|a| a.name.clone()), asset_url: selected.map(|a| a.browser_download_url.clone()), asset_size: selected.map(|a| a.size),
        sha256sums_url: release.assets.iter().find(|a| a.name.eq_ignore_ascii_case("SHA256SUMS.txt")).map(|a| a.browser_download_url.clone()),
    })
}

pub fn check_for_update() -> Result<UpdateInfo> {
    parse_release_info(&http::get_text_with_headers(RELEASES_LATEST_URL, &[("Accept", "application/vnd.github+json")], API_TIMEOUT_SECS)?, env!("CARGO_PKG_VERSION"), detect_install_kind())
}

pub fn parse_sha256sum(sums_text: &str, filename: &str) -> Option<String> {
    sums_text.lines().map(str::trim).filter(|l| !l.is_empty() && !l.starts_with('#')).find_map(|line| {
        let (hash, rest) = line.split_once(char::is_whitespace)?;
        let name = rest.trim_start().trim_start_matches('*');
        (hash.len() == 64 && hash.bytes().all(|b| b.is_ascii_hexdigit()) && name.strip_prefix("./").unwrap_or(name) == filename).then(|| hash.to_ascii_lowercase())
    })
}

fn manual(info: &UpdateInfo, message: String) -> Result<ApplyOutcome> { Ok(ApplyOutcome::ManualRequired { message, url: info.release_url.clone() }) }

pub fn download_and_apply(info: &UpdateInfo, relaunch_gui: bool, interactive_cli: bool) -> Result<ApplyOutcome> {
    if !info.install_kind.can_self_update() { return manual(info, apply::manual_update_hint(info)); }
    let (Some(asset_name), Some(asset_url)) = (info.asset_name.as_deref(), info.asset_url.as_deref()) else {
        return manual(info, format!("No matching {} asset found for release {}. Download it manually from {}.", info.install_kind.label(), info.tag, info.release_url));
    };
    let Some(sums_url) = info.sha256sums_url.as_deref() else {
        return manual(info, format!("Release {} does not publish SHA256SUMS.txt; skipping unverified update. Download manually from {}.", info.tag, info.release_url));
    };
    if !is_allowed_release_url(asset_url) || !is_allowed_release_url(sums_url) { return Err("release download URL must use HTTPS on an official GitHub host".into()); }
    if matches!(asset_name, "." | "..") || Path::new(asset_name).file_name() != Some(OsStr::new(asset_name)) { return Err(format!("unsafe release asset filename: {asset_name}")); }
    let expected = parse_sha256sum(&http::get_text(sums_url, API_TIMEOUT_SECS).map_err(|e| format!("failed to fetch SHA256SUMS.txt: {e}"))?, asset_name)
        .ok_or_else(|| format!("checksum for {asset_name} not found in SHA256SUMS.txt"))?;
    let (stage_dir, mut hasher) = (apply::create_stage_dir()?, Sha256::new());
    let asset_path = stage_dir.join(asset_name);
    if let Err(e) = http::download_and_hash(asset_url, &asset_path, DOWNLOAD_TIMEOUT_SECS, &mut |c| hasher.update(c)) { let _ = fs::remove_dir_all(&stage_dir); return Err(e); }
    let actual = hasher.finalize_hex();
    if !actual.eq_ignore_ascii_case(&expected) { let _ = fs::remove_dir_all(&stage_dir); return Err(format!("SHA-256 verification failed for {asset_name}: expected {expected}, got {actual}")); }
    apply::apply_downloaded(info, &stage_dir, &asset_path, relaunch_gui, interactive_cli)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn sha_ni_matches_scalar_and_security_guards() {
        let scalar_hex = |b: &[u8]| { let mut h = Sha256::new(); h.update_with(b, compress_blocks_scalar); digest_to_hex(&h.finalize_with(compress_blocks_scalar)) };
        for &(inp, exp) in &[(&b""[..], "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), (b"abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), (b"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")] {
            assert_eq!((sha256_hex(inp).as_str(), scalar_hex(inp).as_str()), (exp, exp));
            let mut h = Sha256::new(); for c in inp.chunks(7) { h.update(c); } assert_eq!(h.finalize_hex(), exp);
        }
        let (m1, e1) = (vec![b'a'; 1_000_000], "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
        assert_eq!((sha256_hex(&m1).as_str(), scalar_hex(&m1).as_str()), (e1, e1));
        let mut info = parse_release_info(r#"{"tag_name":"v0.4.0","html_url":"https://github.com/a/b","assets":[{"name":"asusdisplay-v0.4.0-windows-x86_64.zip","browser_download_url":"https://github.com/a/b.zip","size":10}]}"#, "0.3.2", InstallKind::WindowsPortable).unwrap();
        assert!(matches!(download_and_apply(&info, false, true).unwrap(), ApplyOutcome::ManualRequired { .. }));
        info.sha256sums_url = Some("https://evil.example/SHA256SUMS.txt".into());
        assert!(download_and_apply(&info, false, true).is_err());
    }
}
