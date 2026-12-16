//! Loopback IPC client & framing for CLI <-> GUI daemon communication (auth token + 64 KiB cap).

use std::collections::hash_map::RandomState;
use std::fs;
use std::hash::{BuildHasher, Hasher};
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{SocketAddr, TcpStream};
use std::path::PathBuf;
use std::time::Duration;
use serde::{Deserialize, Serialize};
use crate::protocol::Result;

pub const MAX_LINE_BYTES: u64 = 64 * 1024;
pub fn addr_path() -> PathBuf { super::config_dir().join("daemon.addr") }

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct DaemonEndpoint { pub addr: SocketAddr, pub token: Option<String> }

pub fn parse_daemon_endpoint(contents: &str) -> Option<DaemonEndpoint> {
    let mut parts = contents.split_whitespace();
    let addr: SocketAddr = parts.next()?.parse().ok()?;
    addr.ip().is_loopback().then(|| DaemonEndpoint { addr, token: parts.next().filter(|s| !s.is_empty()).map(str::to_string) })
}
pub fn read_daemon_endpoint() -> Option<DaemonEndpoint> { parse_daemon_endpoint(&fs::read_to_string(addr_path()).ok()?) }

pub fn write_daemon_endpoint(addr: SocketAddr, token: Option<&str>) -> Result<()> {
    let path = addr_path();
    let content = match token.filter(|t| !t.is_empty()) { Some(t) => format!("{addr} {t}\n"), None => format!("{addr}\n") };
    #[cfg(target_os = "linux")]
    {
        use std::os::unix::fs::{OpenOptionsExt, PermissionsExt};
        let mut f = fs::OpenOptions::new().write(true).create(true).truncate(true).mode(0o600).open(&path).map_err(|e| format!("{}: {e}", path.display()))?;
        f.write_all(content.as_bytes()).map_err(|e| format!("{}: {e}", path.display()))?;
        let _ = fs::set_permissions(&path, fs::Permissions::from_mode(0o600));
        Ok(())
    }
    #[cfg(windows)] { fs::write(&path, content).map_err(|e| format!("{}: {e}", path.display())) }
}

pub fn generate_token() -> String {
    let (mut a, mut b) = (RandomState::new().build_hasher(), RandomState::new().build_hasher());
    a.write_u32(std::process::id());
    let h1 = a.finish();
    b.write_u64(h1);
    format!("{h1:016x}{:016x}", b.finish())
}

pub fn strip_auth<'a>(line: &'a str, expected_token: Option<&str>) -> Option<&'a str> {
    let trimmed = line.trim();
    let Some(exp) = expected_token else { return Some(trimmed); };
    let (prov, cmd) = trimmed.strip_prefix("AUTH ")?.split_once(' ')?;
    (prov.len() == exp.len() && prov.bytes().zip(exp.bytes()).fold(0u8, |a, (x, y)| a | (x ^ y)) == 0).then(|| cmd.trim_start())
}

pub fn read_bounded_line<R: Read>(reader: R, max_bytes: u64) -> Option<String> {
    let mut line = String::new();
    let n = BufReader::new(reader.take(max_bytes.saturating_add(1))).read_line(&mut line).ok()?;
    (n > 0 && (n as u64) <= max_bytes).then_some(line)
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(tag = "cmd", rename_all = "snake_case")]
pub enum DaemonRequest {
    List,
    Status { display: Option<String>, #[serde(default)] all: bool },
    Get { display: Option<String>, feature: String },
    Set { display: Option<String>, feature: String, value: String, #[serde(default)] force: bool },
    ApplyProfile { display: Option<String>, name: String },
}
impl DaemonRequest {
    pub fn timeout(&self) -> Duration { match self { Self::Status { .. } | Self::ApplyProfile { .. } => Duration::from_secs(20), _ => Duration::from_secs(8) } }
}

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
pub struct DaemonItem {
    #[serde(default)] pub model: String, #[serde(default)] pub id: String, #[serde(default)] pub text: String,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub key: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub label: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub group: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub code: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub current: Option<u16>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub max: Option<u16>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub unavailable: Option<bool>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub on: Option<bool>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub selected: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub error: Option<String>,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
pub struct DaemonMonitorInfo {
    pub index: usize, pub model: String, pub id: String,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub connector: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub manufacturer: Option<String>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub serial: Option<String>,
    #[serde(default)] pub product_line: String, #[serde(default)] pub is_asus: bool, #[serde(default)] pub is_oled: bool,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
pub struct DaemonMonitorStatus {
    pub model: String, pub id: String,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub connector: Option<String>,
    #[serde(default)] pub features: Vec<DaemonItem>,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize, PartialEq, Eq)]
pub struct DaemonReply {
    pub ok: bool,
    #[serde(default, skip_serializing_if = "Vec::is_empty")] pub items: Vec<DaemonItem>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")] pub monitors: Vec<DaemonMonitorInfo>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")] pub statuses: Vec<DaemonMonitorStatus>,
    #[serde(default, skip_serializing_if = "Option::is_none")] pub error: Option<String>,
}
impl DaemonReply {
    pub fn ok(items: Vec<DaemonItem>) -> Self { Self { ok: true, items, ..Default::default() } }
    pub fn ok_monitors(monitors: Vec<DaemonMonitorInfo>) -> Self { Self { ok: true, monitors, ..Default::default() } }
    pub fn ok_statuses(statuses: Vec<DaemonMonitorStatus>) -> Self { Self { ok: true, statuses, ..Default::default() } }
    pub fn err(msg: impl Into<String>) -> Self { Self { ok: false, error: Some(msg.into()), ..Default::default() } }
}

pub fn try_send(req: &DaemonRequest) -> Option<DaemonReply> {
    let ep = read_daemon_endpoint()?;
    let mut s = TcpStream::connect_timeout(&ep.addr, Duration::from_millis(120)).ok()?;
    let _ = s.set_write_timeout(Some(Duration::from_millis(500)));
    let _ = s.set_read_timeout(Some(req.timeout()));
    let payload = serde_json::to_string(req).ok()?;
    match ep.token.as_deref() { Some(t) => writeln!(s, "AUTH {t} CLI {payload}").ok()?, None => writeln!(s, "CLI {payload}").ok()? }
    s.flush().ok()?;
    serde_json::from_str(read_bounded_line(s, MAX_LINE_BYTES)?.trim()).ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn auth_endpoint_and_bounded_read() {
        let ep = parse_daemon_endpoint("127.0.0.1:43210 deadbeef\n").unwrap();
        assert_eq!((ep.addr.port(), ep.token.as_deref()), (43210, Some("deadbeef")));
        assert!(parse_daemon_endpoint("192.168.1.5:43210 tok").is_none());
        assert_eq!((strip_auth("AUTH s PING\n", Some("s")), strip_auth("AUTH x PING\n", Some("s"))), (Some("PING"), None));
        assert!(read_bounded_line(b"ok\n".as_slice(), 16).is_some() && read_bounded_line(vec![b'a'; 100].as_slice(), 64).is_none());
    }
}
