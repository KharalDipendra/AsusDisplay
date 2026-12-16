//! Loopback single-instance & CLI daemon IPC reusing `asusdisplay::daemon_ipc` helpers.

use std::fs;
use std::io::{Read, Write};
use std::net::{TcpListener, TcpStream};
use std::sync::mpsc;
use std::thread;
use std::time::Duration;

use asusdisplay::daemon_ipc::{
    DaemonReply, DaemonRequest, MAX_LINE_BYTES, addr_path, generate_token, read_bounded_line,
    read_daemon_endpoint, strip_auth, write_daemon_endpoint,
};
use async_channel::Sender;

use crate::system::tray::TrayAction;
use crate::worker::{WorkerCommand, WorkerHandle};

pub fn try_activate_existing(monitor: Option<usize>, page: Option<&str>, show: bool) -> bool {
    let Some(ep) = read_daemon_endpoint() else { return false };
    let Ok(mut stream) = TcpStream::connect_timeout(&ep.addr, Duration::from_millis(150)) else { return false };
    let _ = stream.set_read_timeout(Some(Duration::from_millis(250)));
    let _ = stream.set_write_timeout(Some(Duration::from_millis(250)));
    let body = if !show { "PING".to_string() } else {
        let mut s = "SHOW".to_string();
        if let Some(i) = monitor { s.push_str(&format!(" m={i}")); }
        if let Some(p) = page.filter(|p| !p.trim().is_empty()) { s.push_str(&format!(" p={}", p.trim())); }
        s
    };
    let line = match ep.token.as_deref() { Some(tok) => format!("AUTH {tok} {body}\n"), None => format!("{body}\n") };
    if stream.write_all(line.as_bytes()).is_err() { return false; }
    let _ = stream.flush();
    let mut buf = [0u8; 16];
    stream.read(&mut buf).is_ok_and(|n| buf[..n].starts_with(b"OK"))
}

fn parse_command(line: &str) -> Option<TrayAction> {
    let trimmed = line.trim();
    if trimmed == "SHOW" { return Some(TrayAction::ShowWindow { monitor: None, page: None }); }
    let rest = trimmed.strip_prefix("SHOW ")?.trim();
    if let Ok(idx) = rest.parse::<usize>() { return Some(TrayAction::ShowWindow { monitor: Some(idx), page: None }); }
    let (mut monitor, mut page) = (None, None);
    for tok in rest.split_whitespace() {
        if let Some(v) = tok.strip_prefix("m=") { monitor = Some(v.parse::<usize>().ok()?); }
        else { page = Some(tok.strip_prefix("p=")?.to_string()); }
    }
    (monitor.is_some() || page.is_some()).then_some(TrayAction::ShowWindow { monitor, page })
}

pub fn spawn_ipc_listener(action_tx: Sender<TrayAction>, worker: WorkerHandle) {
    let _ = fs::create_dir_all(asusdisplay::config_dir());
    let Ok(listener) = TcpListener::bind("127.0.0.1:0") else { return };
    let Ok(addr) = listener.local_addr() else { return };
    let token = generate_token();
    if write_daemon_endpoint(addr, Some(&token)).is_err() { return; }
    let _ = thread::Builder::new().name("asusdisplay-ipc".into()).spawn(move || {
        for mut stream in listener.incoming().flatten() {
            let _ = stream.set_read_timeout(Some(Duration::from_millis(500)));
            let _ = stream.set_write_timeout(Some(Duration::from_secs(22)));
            let Some(line) = read_bounded_line(&mut stream, MAX_LINE_BYTES) else { continue };
            let Some(cmd) = strip_auth(&line, Some(&token)) else { continue };
            if let Some(json_str) = cmd.strip_prefix("CLI ") {
                let reply = match serde_json::from_str::<DaemonRequest>(json_str) {
                    Ok(req) => {
                        let (wait, (reply_tx, reply_rx)) = (req.timeout(), mpsc::sync_channel::<DaemonReply>(1));
                        worker.send(WorkerCommand::DaemonCli { req, reply_tx });
                        reply_rx.recv_timeout(wait).unwrap_or_else(|_| DaemonReply::err("daemon timed out"))
                    }
                    Err(e) => DaemonReply::err(format!("invalid CLI request: {e}")),
                };
                if let Ok(encoded) = serde_json::to_string(&reply) { let _ = writeln!(stream, "{encoded}"); let _ = stream.flush(); }
            } else if cmd == "PING" {
                let _ = stream.write_all(b"OK\n"); let _ = stream.flush();
            } else if let Some(action) = parse_command(cmd) {
                let _ = stream.write_all(b"OK\n"); let _ = stream.flush();
                if action_tx.try_send(action).is_err() { break; }
            }
        }
    });
}

pub fn cleanup_ipc_file() { let _ = fs::remove_file(addr_path()); }

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_show_commands() {
        assert!(matches!(parse_command("SHOW\n"), Some(TrayAction::ShowWindow { monitor: None, page: None })));
        assert!(matches!(parse_command("SHOW 2\n"), Some(TrayAction::ShowWindow { monitor: Some(2), page: None })));
        assert!(matches!(parse_command("SHOW m=1 p=hotkeys\n"), Some(TrayAction::ShowWindow { monitor: Some(1), page: Some(ref p) }) if p == "hotkeys"));
        assert!(matches!(parse_command("SHOW m=0 p=multiframe\n"), Some(TrayAction::ShowWindow { monitor: Some(0), page: Some(ref p) }) if p == "multiframe"));
        assert!(matches!(parse_command("SHOW p=proart\n"), Some(TrayAction::ShowWindow { monitor: None, page: Some(ref p) }) if p == "proart"));
        assert!(parse_command("SHOW nope\n").is_none() && parse_command("QUIT\n").is_none());
    }
}
