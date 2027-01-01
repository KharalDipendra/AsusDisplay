//! Repository hygiene, metadata consistency, line-ending enforcement, and CLI contract tests.

use std::fs;
use std::io::{BufRead, BufReader, Write};
use std::net::TcpListener;
use std::path::{Path, PathBuf};
use std::process::Command;
use std::thread;
use std::time::{Duration, SystemTime, UNIX_EPOCH};

use asusdisplay::daemon_ipc::{DaemonItem, DaemonReply};

fn repo_root() -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
}

fn read_text(rel: &str) -> String {
    let path = repo_root().join(rel);
    fs::read_to_string(&path).unwrap_or_else(|e| panic!("failed to read {}: {e}", path.display()))
}

fn workspace_version() -> String {
    let cargo_toml = read_text("Cargo.toml");
    for line in cargo_toml.lines() {
        let trimmed = line.trim();
        if let Some(rest) = trimmed.strip_prefix("version = \"")
            && let Some(ver) = rest.strip_suffix('"')
        {
            return ver.to_string();
        }
    }
    panic!("could not find workspace version in Cargo.toml");
}

#[test]
fn version_sync_across_all_manifests() {
    let ver = workspace_version();
    assert!(!ver.is_empty(), "workspace version must be non-empty");

    let gui_toml = read_text("gui/Cargo.toml");
    assert!(
        gui_toml.lines().any(|l| l.trim() == format!("version = \"{ver}\"")),
        "gui/Cargo.toml version out of sync with Cargo.toml ({ver})"
    );

    let flake = read_text("flake.nix");
    assert!(
        flake.contains(&format!("version = \"{ver}\"")),
        "flake.nix version out of sync with Cargo.toml ({ver})"
    );

    let iss = read_text("packaging/windows/installer.iss");
    assert!(
        iss.contains(&format!("#define AppVersion \"{ver}\""))
            || iss.contains(&format!("#define MyAppVersion \"{ver}\"")),
        "packaging/windows/installer.iss AppVersion out of sync with Cargo.toml ({ver})"
    );

    let readme = read_text("README.md");
    assert!(
        readme.contains(&format!("v{ver}")),
        "README.md missing release tag v{ver}"
    );
    assert!(
        readme.contains(&format!("AsusDisplay-{ver}-Setup-x86_64.exe")),
        "README.md Windows installer link out of sync with {ver}"
    );
    assert!(
        readme.contains(&format!("asusdisplay_{ver}_amd64.deb")),
        "README.md .deb link out of sync with {ver}"
    );
}

/// The AUR packages describe the last published release, so they may be behind Cargo.toml: a package can't hold the checksum of
/// an archive it is part of. aur.yml updates them after each release.
#[test]
fn aur_packages_have_checksums_and_match_their_srcinfo() {
    let number = |v: &str| -> Vec<u32> { v.split('.').map(|n| n.parse().expect("numeric version")).collect() };
    for pkg in ["asusdisplay", "asusdisplay-bin"] {
        let build = read_text(&format!("packaging/aur/{pkg}/PKGBUILD"));
        let srcinfo = read_text(&format!("packaging/aur/{pkg}/.SRCINFO"));
        let var = |name: &str| build.lines().find_map(|l| l.strip_prefix(name)?.strip_prefix('=')).unwrap_or_else(|| panic!("{pkg}: no {name}"));
        let ver = var("pkgver");
        assert!(number(ver) <= number(&workspace_version()), "{pkg} {ver} is newer than Cargo.toml");
        let sum = var("sha256sums").trim_matches(['(', ')', '\'']);
        assert!(sum.len() == 64 && sum.bytes().all(|b| b.is_ascii_hexdigit()), "{pkg}: sha256sums must be one real checksum, got {sum}");

        let mut want = vec![format!("pkgbase = {pkg}"), format!("pkgname = {pkg}"), format!("\tpkgver = {ver}"), format!("\tpkgrel = {}", var("pkgrel")), format!("\tsha256sums = {sum}")];
        let mut array = None;
        for line in build.lines() {
            if let Some(name) = line.strip_suffix("=(") { array = Some(name); }
            else if line == ")" { array = None; }
            else if let Some(name) = array { want.push(format!("\t{name} = {}", line.trim().trim_matches('\''))); }
        }
        assert!(want.iter().any(|l| l == "\tdepends = glibc"), "{pkg}: depends wasn't read");
        for l in want { assert!(srcinfo.lines().any(|s| s == l), "{pkg}: .SRCINFO lacks {l:?}, run makepkg --printsrcinfo > .SRCINFO"); }
    }
}

#[test]
fn linux_udev_rule_covers_gpu_i2c_and_asus_hid() {
    let rules = read_text("linux/60-asusdisplay-i2c.rules");
    assert!(
        rules.contains(r#"ATTRS{class}=="0x03*""#),
        "udev rule must restrict i2c-dev to PCI display class 0x03*"
    );
    assert!(
        rules.contains("1ac8"),
        "udev rule must include ASUS Light Bar PID 1ac8"
    );
    assert!(
        rules.contains("1ce0"),
        "udev rule must include ProArt CaliContrO Dial PID 1ce0"
    );
}

#[test]
fn zero_orphaned_pngs_in_docs_images() {
    let root = repo_root();
    let mut doc_corpus = read_text("README.md");
    let docs_dir = root.join("docs");
    if let Ok(entries) = fs::read_dir(&docs_dir) {
        for entry in entries.flatten() {
            let p = entry.path();
            if p.extension().and_then(|s| s.to_str()) == Some("md")
                && let Ok(text) = fs::read_to_string(&p)
            {
                doc_corpus.push('\n');
                doc_corpus.push_str(&text);
            }
        }
    }

    let images_dir = docs_dir.join("images");
    let entries = fs::read_dir(&images_dir)
        .unwrap_or_else(|e| panic!("failed to read {}: {e}", images_dir.display()));
    let mut png_count = 0usize;
    let mut orphans = Vec::new();
    for entry in entries.flatten() {
        let p = entry.path();
        if p.extension().and_then(|s| s.to_str()) == Some("png") {
            png_count += 1;
            let name = p
                .file_name()
                .and_then(|s| s.to_str())
                .unwrap_or_default()
                .to_string();
            if !doc_corpus.contains(&name) {
                orphans.push(name);
            }
        }
    }
    assert!(png_count > 0, "expected documentation screenshots in docs/images/");
    assert!(
        orphans.is_empty(),
        "orphaned PNG files in docs/images/ not referenced in README.md or docs/*.md: {orphans:?}"
    );
}

fn collect_files(dir: &Path, exts: &[&str], out: &mut Vec<PathBuf>) {
    let Ok(entries) = fs::read_dir(dir) else {
        return;
    };
    for entry in entries.flatten() {
        let path = entry.path();
        let Ok(ft) = entry.file_type() else {
            continue;
        };
        if ft.is_dir() {
            collect_files(&path, exts, out);
        } else if ft.is_file()
            && let Some(ext) = path.extension().and_then(|s| s.to_str())
            && exts.contains(&ext)
        {
            out.push(path);
        }
    }
}

#[test]
fn zero_crlf_in_tracked_source_and_docs() {
    let root = repo_root();
    let mut files = vec![
        root.join("Cargo.toml"),
        root.join("gui/Cargo.toml"),
        root.join("README.md"),
        root.join("data/monitors.json"),
        root.join(".github/workflows/ci.yml"),
        root.join(".github/workflows/aur.yml"),
        root.join(".github/workflows/release.yml"),
        root.join("packaging/aur/asusdisplay/PKGBUILD"),
        root.join("packaging/aur/asusdisplay/.SRCINFO"),
        root.join("packaging/aur/asusdisplay-bin/PKGBUILD"),
        root.join("packaging/aur/asusdisplay-bin/.SRCINFO"),
    ];
    collect_files(&root.join("src"), &["rs"], &mut files);
    collect_files(&root.join("gui/src"), &["rs"], &mut files);
    collect_files(&root.join("tests"), &["rs"], &mut files);
    collect_files(&root.join("examples"), &["rs"], &mut files);
    collect_files(&root.join("docs"), &["md"], &mut files);

    let mut offending = Vec::new();
    for path in files {
        let bytes = fs::read(&path)
            .unwrap_or_else(|e| panic!("failed to read {}: {e}", path.display()));
        if bytes.contains(&b'\r') {
            let rel = path.strip_prefix(&root).unwrap_or(&path);
            offending.push(rel.display().to_string());
        }
    }
    assert!(
        offending.is_empty(),
        "CRLF (\\r) line endings detected in files (must be pure LF): {offending:?}"
    );
}

#[test]
fn cli_contract_help_subcommands_and_waybar_json() {
    let bin = env!("CARGO_BIN_EXE_asusdisplay");

    // 1. Top-level --help exposes core subcommands and global flags.
    let help = Command::new(bin)
        .arg("--help")
        .output()
        .expect("failed to execute asusdisplay --help");
    assert!(help.status.success(), "asusdisplay --help failed");
    let stdout = String::from_utf8_lossy(&help.stdout);
    for expected in [
        "list",
        "status",
        "features",
        "get",
        "set",
        "profile",
        "report",
        "firmware",
        "color-report",
        "icc",
        "dial",
        "zenscreen",
        "os",
        "update",
        "lightbar",
        "--display",
        "--all",
        "--force",
        "--bus",
        "--sleep-mult",
        "--no-cache",
        "--json",
        "--verbose",
    ] {
        assert!(
            stdout.contains(expected),
            "asusdisplay --help missing {expected:?}\n{stdout}"
        );
    }

    // 2. `profile export --help` documents `--dwc` export mode.
    let export_help = Command::new(bin)
        .args(["profile", "export", "--help"])
        .output()
        .expect("failed to execute profile export --help");
    assert!(export_help.status.success(), "profile export --help failed");
    let export_stdout = String::from_utf8_lossy(&export_help.stdout);
    assert!(
        export_stdout.contains("--dwc"),
        "profile export --help missing --dwc flag\n{export_stdout}"
    );

    // 3. Key subcommands parse cleanly with --help.
    for args in [
        &["list", "--help"][..],
        &["status", "--help"][..],
        &["get", "--help"][..],
        &["set", "--help"][..],
        &["profile", "import", "--help"][..],
    ] {
        let out = Command::new(bin)
            .args(args)
            .output()
            .expect("failed to execute subcommand --help");
        assert!(out.status.success(), "subcommand {args:?} --help failed");
    }

    // 4. End-to-end `--json get brightness` Waybar contract via isolated loopback mock daemon.
    let listener = TcpListener::bind("127.0.0.1:0").expect("bind loopback");
    let addr = listener.local_addr().expect("local_addr");
    let token = "hygienetesttoken0123456789abcdef";

    let nonce = SystemTime::now()
        .duration_since(UNIX_EPOCH)
        .map(|d| d.as_nanos())
        .unwrap_or(0);
    let tmp_base = std::env::temp_dir().join(format!(
        "asusdisplay_cli_contract_{}_{}",
        std::process::id(),
        nonce
    ));
    let cfg_dir = tmp_base.join("asusdisplay");
    fs::create_dir_all(&cfg_dir).expect("create temp config dir");
    fs::write(cfg_dir.join("daemon.addr"), format!("{addr} {token}\n"))
        .expect("write temp daemon.addr");

    let server = thread::spawn(move || {
        let _ = listener.set_nonblocking(false);
        let (mut stream, _) = listener.accept().expect("accept CLI client");
        let _ = stream.set_read_timeout(Some(Duration::from_secs(5)));
        let mut reader = BufReader::new(stream.try_clone().expect("clone stream"));
        let mut line = String::new();
        reader.read_line(&mut line).expect("read request line");

        let reply = DaemonReply::ok(vec![DaemonItem {
            model: "XG27ACDMS".into(),
            id: r"\\.\DISPLAY1".into(),
            text: "75 / 100".into(),
            key: Some("brightness".into()),
            label: Some("Brightness".into()),
            group: Some("Picture".into()),
            code: Some("0x10".into()),
            current: Some(75),
            max: Some(100),
            unavailable: Some(false),
            on: None,
            selected: None,
            error: None,
        }]);
        let json = serde_json::to_string(&reply).expect("serialize reply");
        writeln!(stream, "{json}").expect("write reply");
        let _ = stream.flush();
        line
    });

    let mut cmd = Command::new(bin);
    cmd.args(["--json", "get", "brightness"]);
    cmd.env("APPDATA", &tmp_base);
    cmd.env("XDG_CONFIG_HOME", &tmp_base);
    let out = cmd.output().expect("run --json get brightness");
    let _ = fs::remove_dir_all(&tmp_base);

    let received = server.join().expect("mock daemon thread panicked");
    assert!(
        received.starts_with(&format!("AUTH {token} CLI ")),
        "expected authenticated CLI IPC line, got: {received:?}"
    );
    assert!(
        out.status.success(),
        "--json get brightness failed: stderr={}",
        String::from_utf8_lossy(&out.stderr)
    );

    let val: serde_json::Value = serde_json::from_slice(&out.stdout).unwrap_or_else(|e| {
        panic!(
            "stdout is not valid JSON: {e}\nstdout={}",
            String::from_utf8_lossy(&out.stdout)
        )
    });
    // Verify Waybar fields from docs/ADVANCED.md: `.current`, `.model`, `.text`, plus schema keys.
    assert_eq!(val["model"], "XG27ACDMS");
    assert_eq!(val["key"], "brightness");
    assert_eq!(val["current"], 75);
    assert_eq!(val["max"], 100);
    assert_eq!(val["text"], "75 / 100");
    assert_eq!(val["unavailable"], false);
}
