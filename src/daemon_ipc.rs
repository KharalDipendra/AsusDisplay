use std::fs;
use std::io::{BufRead, BufReader, Write};
use std::net::{SocketAddr, TcpStream};
use std::path::PathBuf;
use std::time::Duration;

use serde::{Deserialize, Serialize};

pub fn addr_path() -> PathBuf {
    crate::config_dir().join("daemon.addr")
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
#[serde(tag = "cmd", rename_all = "snake_case")]
pub enum DaemonRequest {
    Get {
        display: Option<String>,
        feature: String,
    },
    Set {
        display: Option<String>,
        feature: String,
        value: String,
        force: bool,
    },
    ApplyProfile {
        display: Option<String>,
        name: String,
    },
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct DaemonItem {
    pub model: String,
    pub id: String,
    pub text: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub key: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub label: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub code: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub current: Option<u16>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub max: Option<u16>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub unavailable: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub on: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub selected: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct DaemonReply {
    pub ok: bool,
    #[serde(default)]
    pub items: Vec<DaemonItem>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub error: Option<String>,
}

/// Sends a CLI command to a running `asusdisplay-gui` daemon over loopback IPC.
/// Returns `None` if no daemon is running or the connection fails, allowing direct DDC fallback.
pub fn try_send(req: &DaemonRequest) -> Option<DaemonReply> {
    let contents = fs::read_to_string(addr_path()).ok()?;
    let addr = contents.trim().parse::<SocketAddr>().ok()?;
    let mut stream = TcpStream::connect_timeout(&addr, Duration::from_millis(120)).ok()?;
    let _ = stream.set_write_timeout(Some(Duration::from_millis(500)));
    let _ = stream.set_read_timeout(Some(Duration::from_secs(5)));

    let payload = serde_json::to_string(req).ok()?;
    writeln!(stream, "CLI {payload}").ok()?;
    stream.flush().ok()?;

    let mut line = String::new();
    let mut reader = BufReader::new(stream);
    reader.read_line(&mut line).ok()?;
    serde_json::from_str(line.trim()).ok()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn request_and_reply_round_trip() {
        let req = DaemonRequest::Set {
            display: Some("all".into()),
            feature: "brightness".into(),
            value: "+5".into(),
            force: false,
        };
        let encoded = serde_json::to_string(&req).unwrap();
        let decoded: DaemonRequest = serde_json::from_str(&encoded).unwrap();
        assert_eq!(decoded, req);

        let reply = DaemonReply {
            ok: true,
            items: vec![DaemonItem {
                model: "XG27ACDMS".into(),
                id: r"\\.\DISPLAY1".into(),
                text: "75 / 100".into(),
                key: Some("brightness".into()),
                label: Some("Brightness".into()),
                code: Some("0x10".into()),
                current: Some(75),
                max: Some(100),
                unavailable: Some(false),
                on: None,
                selected: None,
            }],
            error: None,
        };
        let encoded = serde_json::to_string(&reply).unwrap();
        let decoded: DaemonReply = serde_json::from_str(&encoded).unwrap();
        assert_eq!(decoded, reply);
    }
}
