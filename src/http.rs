//! Minimal cross-platform HTTPS client with zero external HTTP crate dependencies.
//! Uses WinHTTP on Windows and `curl` on Linux.

use std::path::Path;

use crate::Result;

#[cfg(any(windows, target_os = "linux"))]
const USER_AGENT: &str = concat!("AsusDisplay/", env!("CARGO_PKG_VERSION"));

#[cfg(any(windows, test))]
#[derive(Debug, Clone, PartialEq, Eq)]
pub(crate) struct ParsedUrl {
    pub https: bool,
    pub host: String,
    pub port: u16,
    pub path: String,
}

#[cfg(any(windows, test))]
pub(crate) fn parse_url(url: &str) -> Result<ParsedUrl> {
    let (https, rest) = if let Some(r) = url.strip_prefix("https://") {
        (true, r)
    } else if let Some(r) = url.strip_prefix("http://") {
        (false, r)
    } else {
        return Err(format!("unsupported URL scheme: {url}"));
    };
    let (authority, path) = match rest.find('/') {
        Some(idx) => (&rest[..idx], &rest[idx..]),
        None => (rest, "/"),
    };
    if authority.is_empty() {
        return Err(format!("missing host in URL: {url}"));
    }
    let default_port = if https { 443 } else { 80 };
    let (host, port) = match authority.rsplit_once(':') {
        Some((h, p)) if !h.contains(']') || authority.contains("]:") => {
            let port = p.parse::<u16>().map_err(|_| format!("invalid port in URL: {url}"))?;
            (h.trim_matches(['[', ']']).to_string(), port)
        }
        _ => (authority.trim_matches(['[', ']']).to_string(), default_port),
    };
    Ok(ParsedUrl {
        https,
        host,
        port,
        path: path.to_string(),
    })
}

pub fn head_ok(url: &str, timeout_secs: u32) -> bool {
    platform::request("HEAD", url, None, &[], timeout_secs)
        .map(|(status, _)| status == 200)
        .unwrap_or(false)
}

pub fn get_text(url: &str, timeout_secs: u32) -> Result<String> {
    get_text_with_headers(url, &[], timeout_secs)
}

pub fn get_text_with_headers(url: &str, headers: &[(&str, &str)], timeout_secs: u32) -> Result<String> {
    let (status, bytes) = platform::request("GET", url, None, headers, timeout_secs)?;
    if !(200..300).contains(&status) {
        return Err(format!("HTTP {status} for {url}"));
    }
    String::from_utf8(bytes).map_err(|e| format!("invalid UTF-8 response: {e}"))
}

pub fn post_json(url: &str, body: &str, headers: &[(&str, &str)], timeout_secs: u32) -> Result<String> {
    let mut hdrs = vec![("Content-Type", "application/json")];
    hdrs.extend_from_slice(headers);
    let (status, bytes) = platform::request("POST", url, Some(body.as_bytes()), &hdrs, timeout_secs)?;
    if !(200..300).contains(&status) {
        let preview = String::from_utf8_lossy(&bytes);
        return Err(format!("HTTP {status}: {}", preview.trim()));
    }
    String::from_utf8(bytes).map_err(|e| format!("invalid UTF-8 response: {e}"))
}

pub fn download_file(url: &str, dest: &Path, timeout_secs: u32) -> Result<()> {
    let (status, bytes) = platform::request("GET", url, None, &[], timeout_secs)?;
    if !(200..300).contains(&status) {
        return Err(format!("HTTP {status} downloading {url}"));
    }
    if let Some(parent) = dest.parent().filter(|p| !p.as_os_str().is_empty()) {
        std::fs::create_dir_all(parent).map_err(|e| format!("{}: {e}", parent.display()))?;
    }
    std::fs::write(dest, &bytes).map_err(|e| format!("{}: {e}", dest.display()))
}

#[cfg(windows)]
mod platform {
    use std::ffi::c_void;
    use std::ptr::{null, null_mut};

    use windows_sys::Win32::Networking::WinHttp::*;

    use super::{USER_AGENT, parse_url};
    use crate::Result;

    fn wide(s: &str) -> Vec<u16> {
        s.encode_utf16().chain([0]).collect()
    }

    struct Handle(*mut c_void);
    impl Drop for Handle {
        fn drop(&mut self) {
            if !self.0.is_null() {
                // SAFETY: valid HINTERNET handle closed once.
                unsafe { WinHttpCloseHandle(self.0) };
            }
        }
    }

    pub fn request(
        method: &str,
        url: &str,
        body: Option<&[u8]>,
        headers: &[(&str, &str)],
        timeout_secs: u32,
    ) -> Result<(u16, Vec<u8>)> {
        let parsed = parse_url(url)?;
        let timeout_ms = (timeout_secs.max(1) as i32).saturating_mul(1000);

        // SAFETY: WinHTTP calls use null-terminated UTF-16 strings and properly checked handles.
        unsafe {
            let ua = wide(USER_AGENT);
            let session = Handle(WinHttpOpen(ua.as_ptr(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, null(), null(), 0));
            if session.0.is_null() {
                return Err(format!("WinHttpOpen failed: {}", std::io::Error::last_os_error()));
            }
            let _ = WinHttpSetTimeouts(session.0, timeout_ms, timeout_ms, timeout_ms, timeout_ms);

            let host = wide(&parsed.host);
            let conn = Handle(WinHttpConnect(session.0, host.as_ptr(), parsed.port, 0));
            if conn.0.is_null() {
                return Err(format!("WinHttpConnect failed: {}", std::io::Error::last_os_error()));
            }

            let verb = wide(method);
            let path = wide(&parsed.path);
            let flags = if parsed.https { WINHTTP_FLAG_SECURE } else { 0 };
            let req = Handle(WinHttpOpenRequest(conn.0, verb.as_ptr(), path.as_ptr(), null(), null(), null(), flags));
            if req.0.is_null() {
                return Err(format!("WinHttpOpenRequest failed: {}", std::io::Error::last_os_error()));
            }

            let hdr_text: String = headers.iter().map(|(k, v)| format!("{k}: {v}\r\n")).collect();
            let hdr_w = (!hdr_text.is_empty()).then(|| wide(&hdr_text));
            let hdr_ptr = hdr_w.as_ref().map_or(null(), |w| w.as_ptr());
            let hdr_len = if hdr_ptr.is_null() { 0 } else { u32::MAX };
            let (body_ptr, body_len) = match body {
                Some(b) => (b.as_ptr().cast::<c_void>(), b.len() as u32),
                None => (null(), 0),
            };

            if WinHttpSendRequest(req.0, hdr_ptr, hdr_len, body_ptr, body_len, body_len, 0) == 0 {
                return Err(format!("WinHttpSendRequest failed: {}", std::io::Error::last_os_error()));
            }
            if WinHttpReceiveResponse(req.0, null_mut()) == 0 {
                return Err(format!("WinHttpReceiveResponse failed: {}", std::io::Error::last_os_error()));
            }

            let mut status: u32 = 0;
            let mut status_len = size_of::<u32>() as u32;
            WinHttpQueryHeaders(
                req.0,
                WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                null(),
                (&raw mut status).cast(),
                &mut status_len,
                null_mut(),
            );

            let mut out = Vec::new();
            if method != "HEAD" {
                let mut buf = vec![0u8; 16384];
                loop {
                    let mut read = 0u32;
                    if WinHttpReadData(req.0, buf.as_mut_ptr().cast(), buf.len() as u32, &mut read) == 0 {
                        return Err(format!("WinHttpReadData failed: {}", std::io::Error::last_os_error()));
                    }
                    if read == 0 {
                        break;
                    }
                    out.extend_from_slice(&buf[..read as usize]);
                }
            }
            Ok((status as u16, out))
        }
    }
}

#[cfg(target_os = "linux")]
mod platform {
    use std::io::Write;
    use std::process::{Command, Stdio};

    use super::USER_AGENT;
    use crate::Result;

    pub fn request(
        method: &str,
        url: &str,
        body: Option<&[u8]>,
        headers: &[(&str, &str)],
        timeout_secs: u32,
    ) -> Result<(u16, Vec<u8>)> {
        let marker = "\n__HTTP_STATUS__:";
        let mut cmd = Command::new("curl");
        cmd.arg("-sS")
            .arg("-L")
            .arg("-A")
            .arg(USER_AGENT)
            .arg("--max-time")
            .arg(timeout_secs.max(1).to_string());
        if method == "HEAD" {
            cmd.arg("-I");
        } else {
            cmd.arg("-X").arg(method);
        }
        for (k, v) in headers {
            cmd.arg("-H").arg(format!("{k}: {v}"));
        }
        cmd.arg("-w").arg(format!("{marker}%{{http_code}}"));
        if body.is_some() {
            cmd.arg("--data-binary").arg("@-").stdin(Stdio::piped());
        }
        cmd.arg(url).stdout(Stdio::piped()).stderr(Stdio::piped());

        let mut child = cmd.spawn().map_err(|e| format!("failed to run curl: {e}"))?;
        if let Some(data) = body
            && let Some(mut stdin) = child.stdin.take()
        {
            stdin.write_all(data).map_err(|e| format!("curl stdin: {e}"))?;
        }
        let out = child.wait_with_output().map_err(|e| format!("curl wait: {e}"))?;
        if !out.status.success() && out.stdout.is_empty() {
            return Err(String::from_utf8_lossy(&out.stderr).trim().to_string());
        }
        let marker_bytes = marker.as_bytes();
        let pos = out
            .stdout
            .windows(marker_bytes.len())
            .rposition(|w| w == marker_bytes)
            .ok_or_else(|| "missing status marker from curl".to_string())?;
        let payload = if method == "HEAD" { Vec::new() } else { out.stdout[..pos].to_vec() };
        let status_str = std::str::from_utf8(&out.stdout[pos + marker_bytes.len()..]).unwrap_or("0").trim();
        let status = status_str.parse::<u16>().unwrap_or(0);
        Ok((status, payload))
    }
}

#[cfg(not(any(windows, target_os = "linux")))]
mod platform {
    use crate::Result;

    pub fn request(_: &str, _: &str, _: Option<&[u8]>, _: &[(&str, &str)], _: u32) -> Result<(u16, Vec<u8>)> {
        Err("HTTP client not supported on this OS".into())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_http_and_https_urls() {
        let u = parse_url("https://dlcdnets.asus.com/pub/ASUS/LCD%20Monitors/PA32UCXR/test.zip").unwrap();
        assert!(u.https);
        assert_eq!(u.host, "dlcdnets.asus.com");
        assert_eq!(u.port, 443);
        assert_eq!(u.path, "/pub/ASUS/LCD%20Monitors/PA32UCXR/test.zip");

        let custom = parse_url("http://127.0.0.1:8080/api?x=1").unwrap();
        assert!(!custom.https);
        assert_eq!(custom.host, "127.0.0.1");
        assert_eq!(custom.port, 8080);
        assert_eq!(custom.path, "/api?x=1");
    }
}
