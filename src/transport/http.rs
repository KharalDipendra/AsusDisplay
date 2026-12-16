//! Minimal zero-dependency HTTPS client (WinHTTP on Windows, `curl` on Linux) with 64 KiB streaming.

use std::path::Path;
use crate::protocol::Result;

const USER_AGENT: &str = concat!("AsusDisplay/", env!("CARGO_PKG_VERSION"));
const STREAM_BUF_LEN: usize = 64 * 1024;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ParsedUrl { pub https: bool, pub host: String, pub port: u16, pub path: String }

fn parse_port(p: &str, url: &str) -> Result<u16> {
    if p.is_empty() || !p.bytes().all(|b| b.is_ascii_digit()) { return Err(format!("invalid port in URL: {url}")); }
    match p.parse::<u16>() { Ok(v) if v > 0 => Ok(v), _ => Err(format!("invalid port in URL: {url}")) }
}

pub fn parse_url(url: &str) -> Result<ParsedUrl> {
    if url.bytes().any(|b| b <= 0x20 || b == 0x7F) || url.chars().any(|c| c.is_control() || c.is_whitespace()) {
        return Err("URL contains invalid whitespace or control characters".into());
    }
    let (https, rest) = if let Some(r) = url.strip_prefix("https://") { (true, r) }
        else if let Some(r) = url.strip_prefix("http://") { (false, r) }
        else { return Err(format!("unsupported URL scheme: {url}")); };
    let (auth, path) = match rest.find(['/', '?', '#']) {
        Some(i) => { let t = rest[i..].split('#').next().unwrap_or(""); (&rest[..i], if t.is_empty() { "/".into() } else if t.starts_with('/') { t.into() } else { format!("/{t}") }) }
        None => (rest, "/".into()),
    };
    if auth.is_empty() || auth.contains('@') { return Err(format!("invalid or missing host in URL: {url}")); }
    let def = if https { 443 } else { 80 };
    let (host, port) = if let Some(r) = auth.strip_prefix('[') {
        let close = r.find(']').ok_or_else(|| format!("unclosed IPv6 literal in URL: {url}"))?;
        let v6 = &r[..close];
        if v6.is_empty() || !v6.bytes().all(|b| b.is_ascii_hexdigit() || matches!(b, b':' | b'.')) { return Err(format!("invalid IPv6 host in URL: {url}")); }
        let port = match &r[close + 1..] { "" => def, s => parse_port(s.strip_prefix(':').ok_or_else(|| format!("unexpected chars after IPv6: {url}"))?, url)? };
        (v6.to_string(), port)
    } else {
        if auth.contains(['[', ']']) { return Err(format!("unexpected brackets in host: {url}")); }
        match auth.split_once(':') {
            Some((h, p)) if !h.is_empty() && !p.contains(':') => (h.to_string(), parse_port(p, url)?),
            Some(_) => return Err(format!("invalid host/port in URL: {url}")),
            None => (auth.to_string(), def),
        }
    };
    if host.is_empty() { return Err(format!("missing host in URL: {url}")); }
    Ok(ParsedUrl { https, host, port, path })
}

pub fn validate_headers(headers: &[(&str, &str)]) -> Result<()> {
    for &(k, v) in headers {
        if k.is_empty() || k.bytes().any(|b| matches!(b, b'\r' | b'\n' | b'\0' | b':') || b <= 0x20 || b == 0x7F) { return Err(format!("invalid HTTP header name: {k:?}")); }
        if v.bytes().any(|b| matches!(b, b'\r' | b'\n' | b'\0')) { return Err(format!("invalid HTTP header value for {k}")); }
    }
    Ok(())
}

fn clamp_timeout(s: u32) -> u32 { s.clamp(1, 3600) }
pub fn head_exists(url: &str, t: u32) -> bool { parse_url(url).ok().and_then(|p| os::request("HEAD", &p, url, None, &[], clamp_timeout(t)).ok()).is_some_and(|(s, _)| s == 200) }
#[inline] pub fn head_ok(url: &str, t: u32) -> bool { head_exists(url, t) }
pub fn get_text(url: &str, t: u32) -> Result<String> { get_text_with_headers(url, &[], t) }
pub fn get_text_with_headers(url: &str, hdrs: &[(&str, &str)], t: u32) -> Result<String> {
    let parsed = parse_url(url)?;
    validate_headers(hdrs)?;
    let (status, bytes) = os::request("GET", &parsed, url, None, hdrs, clamp_timeout(t))?;
    if !(200..300).contains(&status) { return Err(format!("HTTP {status} for {url}")); }
    String::from_utf8(bytes).map_err(|e| format!("invalid UTF-8 response: {e}"))
}
pub fn post_json(url: &str, body: &str, headers: &[(&str, &str)], t: u32) -> Result<String> {
    let parsed = parse_url(url)?;
    let mut hdrs = Vec::with_capacity(headers.len() + 1);
    hdrs.push(("Content-Type", "application/json"));
    hdrs.extend_from_slice(headers);
    validate_headers(&hdrs)?;
    let (status, bytes) = os::request("POST", &parsed, url, Some(body.as_bytes()), &hdrs, clamp_timeout(t))?;
    if !(200..300).contains(&status) { return Err(format!("HTTP {status}: {}", String::from_utf8_lossy(&bytes).trim())); }
    String::from_utf8(bytes).map_err(|e| format!("invalid UTF-8 response: {e}"))
}
pub fn download_and_hash(url: &str, dest: &Path, t: u32, on_chunk: &mut dyn FnMut(&[u8])) -> Result<u64> {
    let parsed = parse_url(url)?;
    if let Some(p) = dest.parent().filter(|p| !p.as_os_str().is_empty()) { std::fs::create_dir_all(p).map_err(|e| format!("{}: {e}", p.display()))?; }
    let res = os::download_streaming(&parsed, url, dest, clamp_timeout(t), on_chunk);
    if res.is_err() { let _ = std::fs::remove_file(dest); }
    res
}
pub fn download_file(url: &str, dest: &Path, t: u32) -> Result<()> { download_and_hash(url, dest, t, &mut |_| {}).map(|_| ()) }

#[cfg(windows)]
mod os {
    use std::ffi::c_void;
    use std::fs::File;
    use std::io::Write;
    use std::path::Path;
    use std::ptr::{null, null_mut};
    use windows_sys::Win32::Networking::WinHttp::*;
    use super::{ParsedUrl, STREAM_BUF_LEN, USER_AGENT};
    use crate::platform::win::wide;
    use crate::protocol::Result;

    struct Handle(*mut c_void);
    impl Drop for Handle { fn drop(&mut self) { if !self.0.is_null() { unsafe { WinHttpCloseHandle(self.0) }; } } }
    struct OpenReq { _s: Handle, _c: Handle, req: Handle, status: u16 }

    fn send(method: &str, p: &ParsedUrl, body: Option<&[u8]>, hdrs: &[(&str, &str)], t: u32) -> Result<OpenReq> {
        let (ms, last) = ((t as i32) * 1000, |op| format!("{op} failed: {}", std::io::Error::last_os_error()));
        unsafe {
            let s = Handle(WinHttpOpen(wide(USER_AGENT).as_ptr(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, null(), null(), 0));
            if s.0.is_null() { return Err(last("WinHttpOpen")); }
            let _ = WinHttpSetTimeouts(s.0, ms, ms, ms, ms);
            let c = Handle(WinHttpConnect(s.0, wide(&p.host).as_ptr(), p.port, 0));
            if c.0.is_null() { return Err(last("WinHttpConnect")); }
            let req = Handle(WinHttpOpenRequest(c.0, wide(method).as_ptr(), wide(&p.path).as_ptr(), null(), null(), null(), if p.https { WINHTTP_FLAG_SECURE } else { 0 }));
            if req.0.is_null() { return Err(last("WinHttpOpenRequest")); }
            let hdr_txt: String = hdrs.iter().map(|(k, v)| format!("{k}: {v}\r\n")).collect();
            let hdr_w = (!hdr_txt.is_empty()).then(|| wide(&hdr_txt));
            let (hp, hl) = hdr_w.as_ref().map_or((null(), 0), |w| (w.as_ptr(), u32::MAX));
            let (bp, bl) = body.map_or((null(), 0), |b| (b.as_ptr().cast::<c_void>(), b.len() as u32));
            if WinHttpSendRequest(req.0, hp, hl, bp, bl, bl, 0) == 0 { return Err(last("WinHttpSendRequest")); }
            if WinHttpReceiveResponse(req.0, null_mut()) == 0 { return Err(last("WinHttpReceiveResponse")); }
            let (mut status, mut sz) = (0u32, 4u32);
            WinHttpQueryHeaders(req.0, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, null(), (&raw mut status).cast(), &mut sz, null_mut());
            Ok(OpenReq { _s: s, _c: c, req, status: status as u16 })
        }
    }
    pub fn request(method: &str, p: &ParsedUrl, _: &str, body: Option<&[u8]>, hdrs: &[(&str, &str)], t: u32) -> Result<(u16, Vec<u8>)> {
        let open = send(method, p, body, hdrs, t)?;
        let mut out = Vec::new();
        if method != "HEAD" {
            let mut buf = vec![0u8; 16384];
            loop {
                let mut rd = 0u32;
                if unsafe { WinHttpReadData(open.req.0, buf.as_mut_ptr().cast(), buf.len() as u32, &mut rd) } == 0 { return Err(format!("WinHttpReadData failed: {}", std::io::Error::last_os_error())); }
                if rd == 0 { break; }
                out.extend_from_slice(&buf[..rd as usize]);
            }
        }
        Ok((open.status, out))
    }
    pub fn download_streaming(p: &ParsedUrl, url: &str, dest: &Path, t: u32, on_chunk: &mut dyn FnMut(&[u8])) -> Result<u64> {
        let open = send("GET", p, None, &[], t)?;
        if !(200..300).contains(&open.status) { return Err(format!("HTTP {} downloading {url}", open.status)); }
        let (mut file, mut buf, mut total) = (File::create(dest).map_err(|e| format!("{}: {e}", dest.display()))?, vec![0u8; STREAM_BUF_LEN], 0u64);
        loop {
            let mut rd = 0u32;
            if unsafe { WinHttpReadData(open.req.0, buf.as_mut_ptr().cast(), buf.len() as u32, &mut rd) } == 0 { return Err(format!("WinHttpReadData failed: {}", std::io::Error::last_os_error())); }
            if rd == 0 { break; }
            let chunk = &buf[..rd as usize];
            file.write_all(chunk).map_err(|e| format!("{}: {e}", dest.display()))?;
            on_chunk(chunk);
            total += rd as u64;
        }
        file.flush().map_err(|e| format!("{}: {e}", dest.display()))?;
        Ok(total)
    }
}

#[cfg(target_os = "linux")]
mod os {
    use std::fs::File;
    use std::io::{Read, Write};
    use std::path::Path;
    use std::process::{Command, Stdio};
    use super::{ParsedUrl, STREAM_BUF_LEN, USER_AGENT};
    use crate::protocol::Result;

    pub fn request(method: &str, _: &ParsedUrl, url: &str, body: Option<&[u8]>, hdrs: &[(&str, &str)], t: u32) -> Result<(u16, Vec<u8>)> {
        let marker = "\n__HTTP_STATUS__:";
        let mut cmd = Command::new("curl");
        cmd.args(["-sS", "-L", "-A", USER_AGENT, "--max-time"]).arg(t.to_string());
        if method == "HEAD" { cmd.arg("-I"); } else { cmd.args(["-X", method]); }
        for (k, v) in hdrs { cmd.arg("-H").arg(format!("{k}: {v}")); }
        cmd.arg("-w").arg(format!("{marker}%{{http_code}}"));
        if body.is_some() { cmd.args(["--data-binary", "@-"]).stdin(Stdio::piped()); }
        let mut child = cmd.arg("--").arg(url).stdout(Stdio::piped()).stderr(Stdio::piped()).spawn().map_err(|e| format!("failed to run curl: {e}"))?;
        if let Some(d) = body && let Some(mut s) = child.stdin.take() { s.write_all(d).map_err(|e| format!("curl stdin: {e}"))?; }
        let out = child.wait_with_output().map_err(|e| format!("curl wait: {e}"))?;
        if !out.status.success() && out.stdout.is_empty() { return Err(String::from_utf8_lossy(&out.stderr).trim().into()); }
        let mb = marker.as_bytes();
        let pos = out.stdout.windows(mb.len()).rposition(|w| w == mb).ok_or("missing status marker from curl")?;
        let status = std::str::from_utf8(&out.stdout[pos + mb.len()..]).unwrap_or("0").trim().parse().unwrap_or(0);
        Ok((status, if method == "HEAD" { Vec::new() } else { out.stdout[..pos].to_vec() }))
    }
    pub fn download_streaming(_: &ParsedUrl, url: &str, dest: &Path, t: u32, on_chunk: &mut dyn FnMut(&[u8])) -> Result<u64> {
        let mut child = Command::new("curl").args(["-sS", "-L", "-f", "-A", USER_AGENT, "--max-time"]).arg(t.to_string()).arg("--").arg(url).stdout(Stdio::piped()).stderr(Stdio::piped()).spawn().map_err(|e| format!("failed to run curl: {e}"))?;
        let mut stdout = child.stdout.take().ok_or("curl stdout unavailable")?;
        let (mut file, mut buf, mut total) = (File::create(dest).map_err(|e| format!("{}: {e}", dest.display()))?, vec![0u8; STREAM_BUF_LEN], 0u64);
        loop {
            let n = stdout.read(&mut buf).map_err(|e| format!("curl read: {e}"))?;
            if n == 0 { break; }
            let chunk = &buf[..n];
            file.write_all(chunk).map_err(|e| format!("{}: {e}", dest.display()))?;
            on_chunk(chunk);
            total += n as u64;
        }
        file.flush().map_err(|e| format!("{}: {e}", dest.display()))?;
        let out = child.wait_with_output().map_err(|e| format!("curl wait: {e}"))?;
        if !out.status.success() { let m = String::from_utf8_lossy(&out.stderr).trim().to_string(); return Err(if m.is_empty() { format!("curl failed downloading {url}") } else { m }); }
        Ok(total)
    }
}
