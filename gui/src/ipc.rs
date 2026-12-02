use std::fs;
use std::io::{BufRead, BufReader, Read, Write};
use std::net::{SocketAddr, TcpListener, TcpStream};
use std::path::PathBuf;
use std::sync::mpsc::{self, Sender};
use std::thread;
use std::time::Duration;

use asusdisplay::daemon_ipc::{DaemonReply, DaemonRequest};

use crate::tray::TrayAction;
use crate::worker::{WorkerCommand, WorkerHandle};

fn daemon_addr_path() -> PathBuf {
    asusdisplay::daemon_ipc::addr_path()
}

/// Attempts to contact a running instance via `daemon.addr` and ask it to show its window
/// (or keep it hidden if `show` is false, returning `true` to enforce single-instance `--tray`),
/// optionally switching to a specific monitor tab or page.
pub fn try_activate_existing(monitor: Option<usize>, page: Option<&str>, show: bool) -> bool {
    let path = daemon_addr_path();
    let Ok(contents) = fs::read_to_string(&path) else {
        return false;
    };
    let Ok(addr) = contents.trim().parse::<SocketAddr>() else {
        return false;
    };
    let Ok(mut stream) = TcpStream::connect_timeout(&addr, Duration::from_millis(150)) else {
        return false;
    };
    let _ = stream.set_read_timeout(Some(Duration::from_millis(200)));
    let _ = stream.set_write_timeout(Some(Duration::from_millis(200)));

    let cmd = if !show {
        "PING\n".to_string()
    } else {
        let mut s = "SHOW".to_string();
        if let Some(idx) = monitor {
            s.push_str(&format!(" m={idx}"));
        }
        if let Some(p) = page.filter(|p| !p.trim().is_empty()) {
            s.push_str(&format!(" p={}", p.trim()));
        }
        s.push('\n');
        s
    };
    if stream.write_all(cmd.as_bytes()).is_err() {
        return false;
    }
    let _ = stream.flush();

    let mut buf = [0u8; 16];
    let Ok(n) = stream.read(&mut buf) else {
        return false;
    };
    buf[..n].starts_with(b"OK")
}

fn parse_command(line: &str) -> Option<TrayAction> {
    let trimmed = line.trim();
    if trimmed == "SHOW" {
        return Some(TrayAction::ShowWindow { monitor: None, page: None });
    }
    if let Some(rest) = trimmed.strip_prefix("SHOW ") {
        let rest = rest.trim();
        if let Ok(idx) = rest.parse::<usize>() {
            return Some(TrayAction::ShowWindow { monitor: Some(idx), page: None });
        }
        let mut monitor = None;
        let mut page = None;
        for tok in rest.split_whitespace() {
            if let Some(v) = tok.strip_prefix("m=") {
                monitor = Some(v.parse::<usize>().ok()?);
            } else if let Some(v) = tok.strip_prefix("p=") {
                page = Some(v.to_string());
            } else {
                return None;
            }
        }
        if monitor.is_some() || page.is_some() {
            return Some(TrayAction::ShowWindow { monitor, page });
        }
    }
    None
}

/// Binds a loopback IPC listener, records its port in `daemon.addr`, and forwards
/// `SHOW` activation requests onto `action_tx` and `CLI` commands to `worker`.
pub fn spawn_ipc_listener(action_tx: Sender<TrayAction>, worker: WorkerHandle) {
    let config_dir = asusdisplay::config_dir();
    let _ = fs::create_dir_all(&config_dir);

    let Ok(listener) = TcpListener::bind("127.0.0.1:0") else {
        return;
    };
    let Ok(addr) = listener.local_addr() else {
        return;
    };
    if fs::write(daemon_addr_path(), addr.to_string()).is_err() {
        return;
    }

    let _ = thread::Builder::new()
        .name("asusdisplay-ipc".into())
        .spawn(move || {
            for stream in listener.incoming().flatten() {
                let _ = stream.set_read_timeout(Some(Duration::from_millis(500)));
                let _ = stream.set_write_timeout(Some(Duration::from_secs(5)));

                let mut reader = BufReader::new(stream);
                let mut line = String::new();
                if reader.read_line(&mut line).is_err() {
                    continue;
                }
                if let Some(json_str) = line.trim().strip_prefix("CLI ") {
                    let reply = match serde_json::from_str::<DaemonRequest>(json_str) {
                        Ok(req) => {
                            let (reply_tx, reply_rx) = mpsc::sync_channel::<DaemonReply>(1);
                            worker.send(WorkerCommand::DaemonCli { req, reply_tx });
                            reply_rx.recv_timeout(Duration::from_secs(4)).unwrap_or_else(|_| DaemonReply {
                                ok: false,
                                items: Vec::new(),
                                error: Some("daemon timed out".into()),
                            })
                        }
                        Err(e) => DaemonReply {
                            ok: false,
                            items: Vec::new(),
                            error: Some(format!("invalid CLI request: {e}")),
                        },
                    };
                    if let Ok(encoded) = serde_json::to_string(&reply) {
                        let mut stream = reader.into_inner();
                        let _ = writeln!(stream, "{encoded}");
                        let _ = stream.flush();
                    }
                    continue;
                }
                if line.trim() == "PING" {
                    let mut stream = reader.into_inner();
                    let _ = stream.write_all(b"OK\n");
                    let _ = stream.flush();
                    continue;
                }
                if let Some(action) = parse_command(&line) {
                    let mut stream = reader.into_inner();
                    let _ = stream.write_all(b"OK\n");
                    let _ = stream.flush();
                    if action_tx.send(action).is_err() {
                        break;
                    }
                }
            }
        });
}

/// Removes the `daemon.addr` file on clean shutdown.
pub fn cleanup_ipc_file() {
    let _ = fs::remove_file(daemon_addr_path());
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_show_commands() {
        assert!(matches!(parse_command("SHOW\n"), Some(TrayAction::ShowWindow { monitor: None, page: None })));
        assert!(matches!(parse_command("SHOW 2\n"), Some(TrayAction::ShowWindow { monitor: Some(2), page: None })));
        assert!(matches!(
            parse_command("SHOW m=1 p=hotkeys\n"),
            Some(TrayAction::ShowWindow { monitor: Some(1), page: Some(ref p) }) if p == "hotkeys"
        ));
        assert!(matches!(
            parse_command("SHOW m=0 p=multiframe\n"),
            Some(TrayAction::ShowWindow { monitor: Some(0), page: Some(ref p) }) if p == "multiframe"
        ));
        assert!(matches!(
            parse_command("SHOW p=proart\n"),
            Some(TrayAction::ShowWindow { monitor: None, page: Some(ref p) }) if p == "proart"
        ));
        assert!(parse_command("SHOW nope\n").is_none());
        assert!(parse_command("QUIT\n").is_none());
    }
}
