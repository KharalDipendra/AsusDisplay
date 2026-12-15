use std::path::PathBuf;
use std::process::ExitCode;

use asusdisplay::{Kind, Monitor, Options, Result, parse_number};
use clap::{Parser, Subcommand};
use serde_json::{Value, json};

/// Control ASUS monitors over DDC/CI.
#[derive(Parser)]
#[command(version, after_help = "Values: 50, +5, -10, 0x32, a choice name from 'features', or on/off/toggle.")]
struct Cli {
    #[command(subcommand)]
    command: Command,

    /// Monitor: index from 'list', part of the model name, serial, id, connector, or 'all'
    #[arg(short, long, global = true)]
    display: Option<String>,

    /// Also show features the monitor doesn't advertise
    #[arg(short, long, global = true)]
    all: bool,

    /// Allow disruptive settings and values the monitor doesn't advertise
    #[arg(short, long, global = true)]
    force: bool,

    /// Use /dev/i2c-N and skip discovery
    #[arg(short, long, global = true)]
    bus: Option<u32>,

    /// Scale DDC/CI delays; try 2 if reads fail
    #[arg(long, global = true, default_value_t = 1.0)]
    sleep_mult: f64,

    /// Ignore cached monitor capabilities and re-read over DDC/CI
    #[arg(long, global = true)]
    no_cache: bool,

    /// Output JSON instead of human-readable text
    #[arg(long, global = true)]
    json: bool,

    /// Show bus discovery
    #[arg(short, long, global = true)]
    verbose: bool,
}

#[derive(Subcommand)]
enum Command {
    /// List monitors
    List,
    /// Show every setting and its value
    Status,
    /// Show feature names, VCP codes and accepted values
    Features,
    /// Read a setting
    Get { feature: String },
    /// Change a setting
    Set {
        feature: String,
        #[arg(allow_hyphen_values = true)]
        value: String,
    },
    /// List settings the monitor doesn't expose, and why
    Debug,
    /// Print the monitor's capabilities string
    Caps,
    /// Read or write any VCP code, without checks
    Raw {
        code: String,
        value: Option<String>,
    },
    /// Control the monitor light bar (USB HID 0b05:1ac8)
    Lightbar {
        #[command(subcommand)]
        action: LightbarAction,
    },
    /// Manage saved monitor profiles
    Profile {
        #[command(subcommand)]
        action: ProfileAction,
    },
    /// Generate a Markdown device support report
    Report,
    /// Check ASUS public CDN for monitor firmware updates
    Firmware {
        #[command(subcommand)]
        action: FirmwareAction,
    },
    /// Fetch factory color calibration report by monitor serial number
    ColorReport {
        /// Optional path to export a printable HTML+SVG report
        #[arg(long)]
        out: Option<PathBuf>,
    },
    /// Manage OS color calibration (.icc / .icm) profiles
    Icc {
        #[command(subcommand)]
        action: IccAction,
    },
    /// Control the ASUS ProArt CaliContrO MCA02 USB HID Dial (0b05:1ce0)
    Dial {
        #[command(subcommand)]
        action: DialAction,
    },
    /// Show ZenScreen portable monitor battery and USB-PD power status
    Zenscreen,
    /// Query or toggle OS display, HDR, rotation, theme, and taskbar settings
    Os {
        #[command(subcommand)]
        action: OsAction,
    },
    /// Snap the active window to a MultiFrame zone (layout 1-13, 0-based zone index)
    Snap {
        /// MultiFrame layout id (1..=13)
        layout: u8,
        /// Zero-based zone index inside the chosen layout
        zone: usize,
        /// Zero-based OS display index
        #[arg(long, default_value_t = 0)]
        screen: usize,
    },
    /// Check for or install AsusDisplay updates from GitHub Releases
    Update {
        /// Only check for updates without downloading or installing
        #[arg(long)]
        check: bool,
    },
}

#[derive(Subcommand)]
enum LightbarAction {
    /// Read connected light bar hardware status and zones
    Status,
    /// Front white light: brightness 0-100, temperature 2700-6500 K
    #[command(alias = "front")]
    White { brightness: u8, kelvin: u16 },
    /// Turn the front white light off without changing back RGB
    FrontOff,
    /// Back Aura RGB colour: effect is static/breath/strobe/cycle/rainbow, then R G B (0-255)
    Rgb { effect: String, r: u8, g: u8, b: u8 },
    /// Turn the back Aura RGB light off without changing front white light
    RgbOff,
    /// Apply a saved light bar preset by name (e.g. Reading, Gaming, Night)
    Preset { name: String },
    /// Turn both light bar zones off
    Off,
}

#[derive(Subcommand)]
enum FirmwareAction {
    /// Probe ASUS CDN for newer scalar/MCU firmware
    Check {
        /// Download the update archive into this directory if available
        #[arg(long)]
        download: Option<PathBuf>,
    },
}

#[derive(Subcommand)]
enum IccAction {
    /// List installed .icc / .icm profiles
    List,
    /// Install an .icc / .icm color profile
    Install { file: PathBuf },
}

#[derive(Subcommand)]
enum DialAction {
    /// Read connected CaliContrO MCA02 dial status and settings
    Status,
    /// Set dial mode: ms | asus | osd (calicontrol) | calibration
    Mode { mode: String },
    /// Enable or disable dial haptic vibration (on/off)
    Vibration { state: String },
}

#[derive(Subcommand)]
enum OsAction {
    /// Show OS display geometry, HDR state, themes, and taskbar auto-hide
    Info,
    /// Enable or disable OS HDR for the selected monitor (on/off)
    Hdr { state: String },
    /// Rotate the selected monitor (0, 90, 180, or 270 degrees)
    Rotate { degrees: u16 },
    /// Set OS light/dark theme for system, app, or both
    Theme {
        /// Target: system | app | both
        target: String,
        /// Mode: light | dark
        mode: String,
    },
    /// Enable or disable Windows taskbar auto-hide (on/off)
    TaskbarAutohide { state: String },
}

#[derive(Subcommand)]
enum ProfileAction {
    /// List saved profiles
    List,
    /// Save current monitor settings as a profile
    Save { name: String },
    /// Apply a saved profile to the monitor
    Apply { name: String },
    /// Delete a saved profile
    Delete { name: String },
    /// Export a saved profile to a JSON file
    Export { name: String, file: PathBuf },
    /// Import a profile from a JSON file
    Import { file: PathBuf },
}

fn main() -> ExitCode {
    match run(&Cli::parse()) {
        Ok(()) => ExitCode::SUCCESS,
        Err(e) => {
            eprintln!("error: {e}");
            ExitCode::FAILURE
        }
    }
}

fn run(cli: &Cli) -> Result<()> {
    match &cli.command {
        Command::Lightbar { action } => return lightbar(action, cli.json),
        Command::Icc { action } => return icc_command(action, cli.json),
        Command::Dial { action } => return dial_command(action, cli.json),
        Command::Snap { layout, zone, screen } => return snap_command(*layout, *zone, *screen, cli.json),
        Command::Update { check } => return update_command(*check, cli.json),
        Command::Os { action }
            if matches!(
                action,
                OsAction::Info | OsAction::Theme { .. } | OsAction::TaskbarAutohide { .. }
            ) =>
        {
            return os_global_command(action, cli.json);
        }
        _ => {}
    }

    if let Command::Profile { action } = &cli.command {
        match action {
            ProfileAction::List => {
                let profiles = asusdisplay::profiles::list_profiles();
                if cli.json {
                    print_json(&profiles)?;
                } else if profiles.is_empty() {
                    println!("no saved profiles");
                } else {
                    for p in profiles {
                        println!("{:<24} {:<14} ({} settings)", p.name, p.model, p.vcp_values.len());
                    }
                }
                return Ok(());
            }
            ProfileAction::Delete { name } => {
                asusdisplay::profiles::delete_profile(name)?;
                println!("deleted profile '{name}'");
                return Ok(());
            }
            ProfileAction::Export { name, file } => {
                let profile = asusdisplay::profiles::load_profile(name)?;
                asusdisplay::profiles::export_profile(&profile, file)?;
                println!("exported profile '{}' to {}", profile.name, file.display());
                return Ok(());
            }
            ProfileAction::Import { file } => {
                let profile = asusdisplay::profiles::import_profile(file)?;
                println!("imported profile '{}' ({} settings)", profile.name, profile.vcp_values.len());
                return Ok(());
            }
            ProfileAction::Save { .. } | ProfileAction::Apply { .. } => {}
        }
    }

    // Fast path: if the GUI daemon is already running and no low-level override flags were passed,
    // route Get / Set / Profile Apply through it to avoid re-enumeration and DDC/CI bus contention.
    if cli.bus.is_none() && !cli.no_cache && !cli.verbose && (cli.sleep_mult - 1.0).abs() < f64::EPSILON
        && let Some(res) = try_via_daemon(cli)
    {
        return res;
    }

    let options = Options {
        bus: cli.bus,
        sleep_multiplier: cli.sleep_mult,
        no_cache: cli.no_cache,
        verbose: cli.verbose,
    };
    let mut monitors = asusdisplay::enumerate(&options);
    if monitors.is_empty() {
        let hint = asusdisplay::discovery_hint().unwrap_or_else(|| {
            if cfg!(target_os = "linux") {
                "Load i2c-dev and install the udev rule (see README), or retry with -v".into()
            } else {
                "check the monitor supports DDC/CI and it's enabled in the OSD".into()
            }
        });
        return Err(format!("no DDC/CI monitors found. {hint}"));
    }

    if matches!(cli.command, Command::List) {
        if cli.json {
            let items: Vec<Value> = monitors
                .iter()
                .enumerate()
                .map(|(i, m)| {
                    json!({
                        "index": i,
                        "model": m.model,
                        "id": m.id,
                        "connector": m.connector,
                        "manufacturer": m.edid.as_ref().map(|e| &e.manufacturer),
                        "serial": m.edid.as_ref().and_then(|e| e.serial.as_deref()),
                        "product_line": m.product_line(),
                        "is_asus": m.is_asus(),
                        "is_oled": m.is_oled(),
                    })
                })
                .collect();
            return print_json(&items);
        }
        for (i, m) in monitors.iter().enumerate() {
            let serial = m.edid.as_ref().and_then(|e| e.serial.as_deref()).unwrap_or("-");
            println!("{i}: {:<12} {:<14} {:<6} serial {serial}", m.model, m.id, m.connector.as_deref().unwrap_or(""));
        }
        return Ok(());
    }

    let selected = select(&monitors, cli.display.as_deref())?;
    if cli.json {
        let mut results = Vec::with_capacity(selected.len());
        for &i in &selected {
            let m = &mut monitors[i];
            if let Some(val) = command_json(m, cli)? {
                results.push(val);
            }
        }
        if !results.is_empty() {
            if results.len() == 1 {
                print_json(&results[0])?;
            } else {
                print_json(&results)?;
            }
        }
        return Ok(());
    }

    for &i in &selected {
        let m = &mut monitors[i];
        if selected.len() > 1 {
            println!("== {} ({})", m.model, m.id);
        }
        command(m, cli)?;
    }
    Ok(())
}

fn print_json(value: &impl serde::Serialize) -> Result<()> {
    let text = serde_json::to_string_pretty(value).map_err(|e| e.to_string())?;
    println!("{text}");
    Ok(())
}

fn try_via_daemon(cli: &Cli) -> Option<Result<()>> {
    use asusdisplay::daemon_ipc::{self, DaemonRequest};

    let req = match &cli.command {
        Command::Get { feature } => DaemonRequest::Get {
            display: cli.display.clone(),
            feature: feature.clone(),
        },
        Command::Set { feature, value } => DaemonRequest::Set {
            display: cli.display.clone(),
            feature: feature.clone(),
            value: value.clone(),
            force: cli.force,
        },
        Command::Profile { action: ProfileAction::Apply { name } } => DaemonRequest::ApplyProfile {
            display: cli.display.clone(),
            name: name.clone(),
        },
        _ => return None,
    };

    let reply = daemon_ipc::try_send(&req)?;
    if !reply.ok {
        return Some(Err(reply.error.unwrap_or_else(|| "daemon request failed".into())));
    }

    if matches!(cli.command, Command::Get { .. }) {
        if cli.json {
            let out = if reply.items.len() == 1 {
                print_json(&reply.items[0])
            } else {
                print_json(&reply.items)
            };
            return Some(out);
        }
        for item in &reply.items {
            if reply.items.len() > 1 {
                println!("== {} ({})", item.model, item.id);
            }
            println!("{}", item.text);
        }
    } else if matches!(cli.command, Command::Profile { action: ProfileAction::Apply { .. } }) {
        for item in &reply.items {
            if reply.items.len() > 1 {
                println!("== {} ({})", item.model, item.id);
            }
            println!("{}", item.text);
        }
    }
    Some(Ok(()))
}

fn command_json(m: &mut Monitor, cli: &Cli) -> Result<Option<Value>> {
    match &cli.command {
        Command::Status => {
            let mut vcp_cache = std::collections::HashMap::new();
            let features: Vec<Value> = m
                .features(cli.all)
                .into_iter()
                .filter(|f| f.kind != Kind::Action)
                .map(|f| match m.read_cached(&f, &mut vcp_cache) {
                    Ok(r) => json!({
                        "key": f.key,
                        "label": f.label,
                        "group": f.group,
                        "code": format!("0x{:02X}", f.code),
                        "current": r.current,
                        "max": r.max,
                        "text": r.text,
                        "unavailable": r.unavailable,
                        "on": r.on,
                        "selected": r.selected,
                    }),
                    Err(e) => json!({
                        "key": f.key,
                        "label": f.label,
                        "group": f.group,
                        "code": format!("0x{:02X}", f.code),
                        "error": e,
                    }),
                })
                .collect();
            Ok(Some(json!({
                "model": m.model,
                "id": m.id,
                "connector": m.connector,
                "product_line": m.product_line(),
                "is_oled": m.is_oled(),
                "features": features,
            })))
        }
        Command::Features => Ok(Some(json!({
            "model": m.model,
            "id": m.id,
            "features": m.features(cli.all),
        }))),
        Command::Get { feature } => {
            let f = m.feature(feature).ok_or_else(|| format!("unknown feature '{feature}', see 'features --all'"))?;
            let r = m.read(&f)?;
            Ok(Some(json!({
                "model": m.model,
                "id": m.id,
                "key": f.key,
                "label": f.label,
                "code": format!("0x{:02X}", f.code),
                "current": r.current,
                "max": r.max,
                "text": r.text,
                "unavailable": r.unavailable,
                "on": r.on,
                "selected": r.selected,
            })))
        }
        Command::Debug => Ok(Some(json!({
            "model": m.model,
            "id": m.id,
            "unsupported": m.unsupported(),
        }))),
        Command::Caps => {
            let (raw, vcp) = {
                let caps = m.capabilities()?;
                let vcp: std::collections::BTreeMap<String, Vec<String>> = caps
                    .vcp
                    .iter()
                    .map(|(code, vals)| {
                        (
                            format!("0x{code:02X}"),
                            vals.iter().map(|v| format!("0x{v:02X}")).collect(),
                        )
                    })
                    .collect();
                (caps.raw.clone(), vcp)
            };
            Ok(Some(json!({
                "model": m.model,
                "id": m.id,
                "raw": raw,
                "vcp": vcp,
            })))
        }
        Command::Raw { code, value: None } => {
            let code = parse_number(code).and_then(|c| u8::try_from(c).ok()).ok_or("code must be 0-255 (0xE2 or 226)")?;
            let vcp = m.get_vcp(code)?;
            Ok(Some(json!({
                "model": m.model,
                "id": m.id,
                "code": format!("0x{code:02X}"),
                "current": vcp.current,
                "max": vcp.max,
            })))
        }
        Command::Firmware { action: FirmwareAction::Check { download } } => {
            let res = asusdisplay::firmware::check_monitor(m)?;
            let downloaded = match (download.as_deref(), res.download_url.as_deref()) {
                (Some(dir), Some(url)) => Some(asusdisplay::firmware::download_update(url, dir)?),
                _ => None,
            };
            Ok(Some(json!({
                "result": res,
                "downloaded": downloaded,
            })))
        }
        Command::ColorReport { out } => {
            let report = fetch_monitor_color_report(m)?;
            if let Some(path) = out.as_deref() {
                asusdisplay::color_report::save_html_report(&report, path)?;
            }
            Ok(Some(json!({
                "report": report,
                "saved_html": out,
            })))
        }
        Command::Zenscreen => {
            let (batt, pd_in, pd_out, host) = read_zenscreen_status(m);
            Ok(Some(json!({
                "model": m.model,
                "id": m.id,
                "battery_percent": batt,
                "pd_in_watts": pd_in,
                "pd_out_watts": pd_out,
                "host_on_ac": host.on_ac,
                "host_battery_percent": host.battery_percent,
            })))
        }
        _ => {
            command(m, cli)?;
            Ok(None)
        }
    }
}

fn select(monitors: &[Monitor], selector: Option<&str>) -> Result<Vec<usize>> {
    let Some(s) = selector else { return Ok(vec![0]) };
    if s.eq_ignore_ascii_case("all") {
        return Ok((0..monitors.len()).collect());
    }
    if let Ok(i) = s.parse::<usize>() {
        return if i < monitors.len() { Ok(vec![i]) } else { Err(format!("no monitor {i}, see 'list'")) };
    }

    let s = s.to_lowercase();
    let found: Vec<usize> = (0..monitors.len())
        .filter(|&i| {
            let m = &monitors[i];
            let serial = m.edid.as_ref().and_then(|e| e.serial.as_deref()).unwrap_or_default();
            m.model.to_lowercase().contains(&s)
                || [m.id.as_str(), m.connector.as_deref().unwrap_or_default(), serial].iter().any(|v| v.to_lowercase() == s)
        })
        .collect();
    if found.is_empty() { Err(format!("no monitor matches '{s}', see 'list'")) } else { Ok(found) }
}

fn command(m: &mut Monitor, cli: &Cli) -> Result<()> {
    match &cli.command {
        Command::List => unreachable!("handled before selecting monitors"),
        Command::Status => {
            println!("{} ({}, {:?})", m.model, m.id, m.product_line());
            let mut vcp_cache = std::collections::HashMap::new();
            let mut group = "";
            for f in m.features(cli.all).into_iter().filter(|f| f.kind != Kind::Action) {
                if f.group != group {
                    group = f.group;
                    println!("\n  {group}");
                }
                let value = m.read_cached(&f, &mut vcp_cache).map_or_else(|e| format!("<{e}>"), |r| r.text);
                println!("    {:<24} {value}", f.key);
            }
        }
        Command::Features => {
            for f in m.features(cli.all) {
                let code = if f.kind == Kind::Toggle { format!("0x{:02X}/{:04X}", f.code, f.bit) } else { format!("0x{:02X}", f.code) };
                println!("{:<24} {code:<12} {}{}", f.key, f.label, if f.force { " (needs --force)" } else { "" });
                if !f.choices.is_empty() {
                    let names: Vec<_> = f.choices.iter().map(|c| c.name.as_str()).collect();
                    println!("{:<37} {}", "", names.join(", "));
                }
            }
        }
        Command::Get { feature } => {
            let f = m.feature(feature).ok_or_else(|| format!("unknown feature '{feature}', see 'features --all'"))?;
            println!("{}", m.read(&f)?.text);
        }
        Command::Set { feature, value } => {
            let f = m.feature(feature).ok_or_else(|| format!("unknown feature '{feature}', see 'features --all'"))?;
            m.write(&f, value, cli.force)?;
        }
        Command::Debug => {
            let un = m.unsupported();
            if un.is_empty() {
                println!("every known setting is supported on this monitor");
            }
            for s in un {
                println!("{:<24} 0x{:02X}  {}", s.feature.key, s.feature.code, s.reason);
            }
        }
        Command::Caps => {
            let caps = m.capabilities()?;
            println!("{}\n", caps.raw);
            for (code, values) in &caps.vcp {
                let values: Vec<_> = values.iter().map(|v| format!("{v:02X}")).collect();
                println!("0x{code:02X} {}", values.join(" "));
            }
        }
        Command::Raw { code, value } => {
            let code = parse_number(code).and_then(|c| u8::try_from(c).ok()).ok_or("code must be 0-255 (0xE2 or 226)")?;
            if let Some(value) = value {
                let value = parse_number(value).and_then(|v| u16::try_from(v).ok()).ok_or("value must be 0-65535")?;
                m.set_vcp(code, value)?;
            } else {
                let vcp = m.get_vcp(code)?;
                println!("current {0} (0x{0:04X}), max {1} (0x{1:04X})", vcp.current, vcp.max);
            }
        }
        Command::Lightbar { .. }
        | Command::Icc { .. }
        | Command::Dial { .. }
        | Command::Snap { .. }
        | Command::Update { .. } => {
            unreachable!("handled before selecting monitors")
        }
        Command::Profile { action } => match action {
            ProfileAction::Save { name } => {
                let profile = asusdisplay::profiles::capture_profile(m, name)?;
                let path = asusdisplay::profiles::save_profile_to_disk(&profile)?;
                println!("saved profile '{}' ({} settings) to {}", profile.name, profile.vcp_values.len(), path.display());
            }
            ProfileAction::Apply { name } => {
                let profile = asusdisplay::profiles::load_profile(name)?;
                let count = asusdisplay::profiles::apply_profile(m, &profile)?;
                println!("applied profile '{}' ({count} settings)", profile.name);
            }
            ProfileAction::List
            | ProfileAction::Delete { .. }
            | ProfileAction::Export { .. }
            | ProfileAction::Import { .. } => unreachable!("handled before selecting monitors"),
        },
        Command::Report => {
            print!("{}", asusdisplay::report::generate_device_report(m));
        }
        Command::Firmware { action: FirmwareAction::Check { download } } => {
            let res = asusdisplay::firmware::check_monitor(m)?;
            println!(
                "{} installed: {} (MCU: {})",
                res.model,
                res.current_fw_label.as_deref().unwrap_or("unknown"),
                res.current_mcu.map_or_else(|| "-".into(), |v| v.to_string()),
            );
            if res.up_to_date {
                println!("firmware is up to date");
            } else {
                let latest = res.latest_fw.map(asusdisplay::firmware::format_fw_label);
                println!("update available: {} ({})", latest.as_deref().unwrap_or("unknown"), res.download_url.as_deref().unwrap_or(""));
                if let (Some(dir), Some(url)) = (download.as_deref(), res.download_url.as_deref()) {
                    let saved = asusdisplay::firmware::download_update(url, dir)?;
                    println!("downloaded firmware to {}", saved.display());
                }
            }
        }
        Command::ColorReport { out } => {
            let report = fetch_monitor_color_report(m)?;
            println!(
                "{} ({}) · Date: {} · Meter: {}",
                report.model, report.serial, report.date, report.color_meter
            );
            println!(
                "sRGB coverage: {:.2}% ({}) · Avg dE: {:.2} · Max dE: {:.2} · Gamma: {:.2}",
                report.srgb_coverage_pct,
                if report.gamut_pass { "pass" } else { "fail" },
                report.delta_e_avg,
                report.delta_e_max,
                report.srgb_gamma,
            );
            if let Some(path) = out.as_deref() {
                asusdisplay::color_report::save_html_report(&report, path)?;
                println!("saved HTML report to {}", path.display());
            }
        }
        Command::Zenscreen => {
            let (batt, pd_in, pd_out, host) = read_zenscreen_status(m);
            println!("{} ({})", m.model, m.id);
            println!("  monitor battery (0xD5): {}", batt.map_or_else(|| "-".into(), |v| format!("{v}%")));
            println!("  USB-C PD-In (0xD8):     {}", pd_in.map_or_else(|| "-".into(), |v| format!("{v} W")));
            println!("  USB-C PD-Out (0xD9):    {}", pd_out.map_or_else(|| "-".into(), |v| format!("{v} W")));
            println!(
                "  host power:             {} ({})",
                if host.on_ac { "AC" } else { "Battery" },
                host.battery_percent.map_or_else(|| "-".into(), |v| format!("{v}%")),
            );
        }
        Command::Os { action } => match action {
            OsAction::Hdr { state } => {
                let on = parse_bool_arg(state)?;
                asusdisplay::os_controls::set_hdr(&m.id, on)?;
                println!("{} HDR {}", m.model, if on { "enabled" } else { "disabled" });
            }
            OsAction::Rotate { degrees } => {
                if !matches!(degrees, 0 | 90 | 180 | 270) {
                    return Err("degrees must be 0, 90, 180, or 270".into());
                }
                asusdisplay::os_controls::rotate_display(&m.id, m.connector.as_deref(), *degrees)?;
                println!("rotated {} to {degrees}°", m.model);
            }
            OsAction::Info | OsAction::Theme { .. } | OsAction::TaskbarAutohide { .. } => {
                unreachable!("handled before selecting monitors")
            }
        },
    }
    Ok(())
}

fn parse_bool_arg(s: &str) -> Result<bool> {
    match s.trim().to_ascii_lowercase().as_str() {
        "on" | "true" | "1" | "enable" | "enabled" => Ok(true),
        "off" | "false" | "0" | "disable" | "disabled" => Ok(false),
        _ => Err(format!("expected on/off, got '{s}'")),
    }
}

fn fetch_monitor_color_report(m: &Monitor) -> Result<asusdisplay::color_report::FactoryColorReport> {
    let serial = m
        .edid
        .as_ref()
        .and_then(|e| e.serial.as_deref())
        .filter(|s| !s.is_empty())
        .ok_or_else(|| format!("monitor {} has no EDID serial number", m.model))?;
    asusdisplay::color_report::fetch_factory_report(serial)
}

fn read_zenscreen_status(m: &mut Monitor) -> (Option<u16>, Option<u16>, Option<u16>, asusdisplay::zenscreen::HostPowerStatus) {
    let batt = m.get_vcp(0xD5).ok().map(|v| v.current).filter(|&v| v <= 100);
    let pd_in = m.get_vcp(0xD8).ok().map(|v| v.current);
    let pd_out = m.get_vcp(0xD9).ok().map(|v| v.current);
    let host = asusdisplay::zenscreen::host_power_status();
    (batt, pd_in, pd_out, host)
}

fn icc_command(action: &IccAction, as_json: bool) -> Result<()> {
    match action {
        IccAction::List => {
            let profiles = asusdisplay::icc::list_installed_profiles();
            if as_json {
                return print_json(&profiles);
            }
            if profiles.is_empty() {
                println!("no installed .icc/.icm profiles found");
            } else {
                for p in profiles {
                    println!("{}", p.display());
                }
            }
            Ok(())
        }
        IccAction::Install { file } => {
            let installed = asusdisplay::icc::install_icc_profile(file)?;
            if as_json {
                return print_json(&json!({ "installed": installed }));
            }
            println!("installed ICC profile to {}", installed.display());
            Ok(())
        }
    }
}

fn dial_command(action: &DialAction, as_json: bool) -> Result<()> {
    use asusdisplay::dial::{self, DialMode};

    let mut devs = dial::find();
    if devs.is_empty() {
        if matches!(action, DialAction::Status) && as_json {
            return print_json(&Vec::<dial::DialInfo>::new());
        }
        return Err("no CaliContrO MCA02 dial found (USB 0b05:1ce0)".into());
    }
    match action {
        DialAction::Status => {
            let mut infos = Vec::with_capacity(devs.len());
            for dev in &mut devs {
                infos.push(dev.info()?);
            }
            if as_json {
                return print_json(&infos);
            }
            for info in infos {
                println!(
                    "{} · mode: {} · vibration: {} · FW: {} · UUID: {}",
                    info.path,
                    info.mode.label(),
                    if info.vibration { "on" } else { "off" },
                    info.firmware.as_deref().unwrap_or("-"),
                    info.uuid.as_deref().unwrap_or("-"),
                );
            }
            Ok(())
        }
        DialAction::Mode { mode } => {
            let parsed = DialMode::parse(mode).ok_or("mode is ms, asus, osd (calicontrol), or calibration")?;
            for dev in &mut devs {
                dev.set_mode(parsed)?;
            }
            if as_json {
                return print_json(&json!({ "mode": parsed }));
            }
            println!("dial mode set to {}", parsed.label());
            Ok(())
        }
        DialAction::Vibration { state } => {
            let on = parse_bool_arg(state)?;
            for dev in &mut devs {
                dev.set_vibration(on)?;
            }
            if as_json {
                return print_json(&json!({ "vibration": on }));
            }
            println!("dial vibration {}", if on { "enabled" } else { "disabled" });
            Ok(())
        }
    }
}

fn os_global_command(action: &OsAction, as_json: bool) -> Result<()> {
    use asusdisplay::os_controls;

    match action {
        OsAction::Info => {
            let displays = os_controls::query_displays();
            let themes = os_controls::get_os_themes();
            let taskbar_autohide = os_controls::get_taskbar_autohide().ok();
            if as_json {
                return print_json(&json!({
                    "displays": displays,
                    "themes": themes,
                    "taskbar_autohide": taskbar_autohide,
                }));
            }
            for (i, d) in displays.iter().enumerate() {
                println!(
                    "{i}: {} ({}) {}x{}@{}Hz rot={}° hdr={}/{} primary={}",
                    d.name,
                    d.id,
                    d.width,
                    d.height,
                    d.refresh_hz,
                    d.orientation_deg,
                    if d.hdr_supported { "supported" } else { "no" },
                    if d.hdr_enabled { "on" } else { "off" },
                    d.primary,
                );
            }
            println!(
                "themes: system={}, app={}",
                if themes.system_light { "light" } else { "dark" },
                if themes.app_light { "light" } else { "dark" },
            );
            if let Some(tb) = taskbar_autohide {
                println!("taskbar auto-hide: {}", if tb { "on" } else { "off" });
            }
            Ok(())
        }
        OsAction::Theme { target, mode } => {
            let light = match mode.trim().to_ascii_lowercase().as_str() {
                "light" => true,
                "dark" => false,
                _ => return Err("mode must be 'light' or 'dark'".into()),
            };
            match target.trim().to_ascii_lowercase().as_str() {
                "system" => os_controls::set_system_light_theme(light)?,
                "app" | "apps" => os_controls::set_app_light_theme(light)?,
                "both" => {
                    os_controls::set_system_light_theme(light)?;
                    os_controls::set_app_light_theme(light)?;
                }
                _ => return Err("target must be 'system', 'app', or 'both'".into()),
            }
            if as_json {
                return print_json(&os_controls::get_os_themes());
            }
            println!("theme updated");
            Ok(())
        }
        OsAction::TaskbarAutohide { state } => {
            let on = parse_bool_arg(state)?;
            os_controls::set_taskbar_autohide(on)?;
            if as_json {
                return print_json(&json!({ "taskbar_autohide": on }));
            }
            println!("taskbar auto-hide {}", if on { "enabled" } else { "disabled" });
            Ok(())
        }
        OsAction::Hdr { .. } | OsAction::Rotate { .. } => unreachable!(),
    }
}

fn snap_command(layout: u8, zone: usize, screen: usize, as_json: bool) -> Result<()> {
    if !(1..=13).contains(&layout) {
        return Err("layout must be 1..=13".into());
    }
    let displays = asusdisplay::os_controls::query_displays();
    let d = displays
        .get(screen)
        .ok_or_else(|| format!("no OS display at index {screen}"))?;
    let target = asusdisplay::multiframe::snap_active_zone(d.work_area, layout, zone)?;
    if as_json {
        return print_json(&target);
    }
    println!(
        "snapped active window to layout {layout} zone {zone} ({}x{}+{}+{})",
        target.width, target.height, target.x, target.y
    );
    Ok(())
}

fn update_command(check: bool, as_json: bool) -> Result<()> {
    use asusdisplay::updater::{self, ApplyOutcome};

    let info = updater::check_for_update()?;
    if as_json {
        if check || !info.update_available {
            return print_json(&info);
        }
        let outcome = updater::download_and_apply(&info, false, true)?;
        let (applied, message) = match outcome {
            ApplyOutcome::Restarting(msg) => (true, msg),
            ApplyOutcome::ManualRequired { message, .. } => (false, message),
        };
        return print_json(&json!({
            "update": info,
            "applied": applied,
            "message": message,
        }));
    }

    if !info.update_available {
        println!("AsusDisplay {} is up to date", info.current_version);
        return Ok(());
    }

    println!(
        "Update available: {} -> {} ({})",
        info.current_version,
        info.latest_version,
        info.install_kind.label()
    );
    println!("Release: {}", info.release_url);

    if check {
        return Ok(());
    }

    if let Some(name) = &info.asset_name {
        if let Some(size) = info.asset_size {
            println!("Downloading {name} ({:.1} MB)...", size as f64 / (1024.0 * 1024.0));
        } else {
            println!("Downloading {name}...");
        }
    }
    match updater::download_and_apply(&info, false, true)? {
        ApplyOutcome::Restarting(msg) => println!("{msg}"),
        ApplyOutcome::ManualRequired { message, url } => {
            println!("{message}");
            if !message.contains(&url) {
                println!("Download: {url}");
            }
        }
    }
    Ok(())
}

fn lightbar(action: &LightbarAction, as_json: bool) -> Result<()> {
    use asusdisplay::lightbar::{self, Effect};

    let mut bars = lightbar::find();
    if bars.is_empty() {
        if matches!(action, LightbarAction::Status) && as_json {
            return print_json(&Vec::<lightbar::LightBarHwState>::new());
        }
        return Err("no light bar found (USB 0b05:1ac8)".into());
    }
    match action {
        LightbarAction::Status => {
            let states: Vec<_> = bars.iter_mut().map(|b| b.read_hw_state()).collect();
            if as_json {
                return print_json(&states);
            }
            for s in states {
                println!(
                    "{} ({}) FW={} serial={}",
                    s.model.as_deref().unwrap_or("LightBar"),
                    s.path,
                    s.firmware.as_deref().unwrap_or("-"),
                    s.serial.as_deref().unwrap_or("-"),
                );
                println!(
                    "  front: {} ({}% / {}K) · back RGB: {} ({:?}, {},{},{}) · overpower={}",
                    if s.front_on { "on" } else { "off" },
                    s.brightness,
                    s.kelvin,
                    if s.rgb_on { "on" } else { "off" },
                    s.effect,
                    s.r,
                    s.g,
                    s.b,
                    s.overpower,
                );
            }
            Ok(())
        }
        LightbarAction::Off => {
            for b in &mut bars {
                b.off()?;
            }
            Ok(())
        }
        LightbarAction::FrontOff => {
            for b in &mut bars {
                b.set_front_off()?;
            }
            Ok(())
        }
        LightbarAction::RgbOff => {
            for b in &mut bars {
                b.set_rgb_off()?;
            }
            Ok(())
        }
        LightbarAction::White { brightness, kelvin } => {
            for b in &mut bars {
                b.set_white(*brightness, *kelvin)?;
            }
            Ok(())
        }
        LightbarAction::Rgb { effect, r, g, b } => {
            let effect = Effect::parse(effect).ok_or("effect is static, breath, strobe, cycle or rainbow")?;
            for bar in &mut bars {
                bar.set_rgb(effect, *r, *g, *b)?;
            }
            Ok(())
        }
        LightbarAction::Preset { name } => {
            let needle = name.trim();
            let presets = lightbar::load_presets_for(bars[0].serial());
            let preset = presets
                .into_iter()
                .find(|p| p.name.eq_ignore_ascii_case(needle))
                .ok_or_else(|| format!("light bar preset '{name}' not found"))?;
            for bar in &mut bars {
                if preset.front_on && preset.brightness > 0 {
                    bar.set_white(preset.brightness, preset.kelvin)?;
                } else {
                    bar.set_front_off()?;
                }
                if preset.rgb_on {
                    bar.set_rgb(preset.effect, preset.r, preset.g, preset.b)?;
                } else {
                    bar.set_rgb_off()?;
                }
            }
            if as_json {
                return print_json(&preset);
            }
            println!("applied light bar preset '{}'", preset.name);
            Ok(())
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_new_subcommands() {
        let cli = Cli::try_parse_from(["asusdisplay", "lightbar", "front", "80", "4500"]).unwrap();
        assert!(matches!(cli.command, Command::Lightbar { action: LightbarAction::White { brightness: 80, kelvin: 4500 } }));

        let cli = Cli::try_parse_from(["asusdisplay", "lightbar", "preset", "Night"]).unwrap();
        assert!(matches!(cli.command, Command::Lightbar { action: LightbarAction::Preset { name } } if name == "Night"));

        let cli = Cli::try_parse_from(["asusdisplay", "firmware", "check", "--download", "."]).unwrap();
        assert!(matches!(cli.command, Command::Firmware { action: FirmwareAction::Check { download: Some(_) } }));

        let cli = Cli::try_parse_from(["asusdisplay", "color-report", "--out", "r.html"]).unwrap();
        assert!(matches!(cli.command, Command::ColorReport { out: Some(_) }));

        let cli = Cli::try_parse_from(["asusdisplay", "icc", "list"]).unwrap();
        assert!(matches!(cli.command, Command::Icc { action: IccAction::List }));

        let cli = Cli::try_parse_from(["asusdisplay", "dial", "mode", "osd"]).unwrap();
        assert!(matches!(cli.command, Command::Dial { action: DialAction::Mode { mode } } if mode == "osd"));

        let cli = Cli::try_parse_from(["asusdisplay", "zenscreen"]).unwrap();
        assert!(matches!(cli.command, Command::Zenscreen));

        let cli = Cli::try_parse_from(["asusdisplay", "os", "theme", "both", "dark"]).unwrap();
        assert!(matches!(cli.command, Command::Os { action: OsAction::Theme { target, mode } } if target == "both" && mode == "dark"));

        let cli = Cli::try_parse_from(["asusdisplay", "snap", "7", "2", "--screen", "1"]).unwrap();
        assert!(matches!(cli.command, Command::Snap { layout: 7, zone: 2, screen: 1 }));

        let cli = Cli::try_parse_from(["asusdisplay", "update"]).unwrap();
        assert!(matches!(cli.command, Command::Update { check: false }));

        let cli = Cli::try_parse_from(["asusdisplay", "update", "--check"]).unwrap();
        assert!(matches!(cli.command, Command::Update { check: true }));
    }

    #[test]
    fn parses_bool_arguments() {
        assert!(parse_bool_arg("on").unwrap());
        assert!(parse_bool_arg("TRUE").unwrap());
        assert!(!parse_bool_arg("off").unwrap());
        assert!(!parse_bool_arg("0").unwrap());
        assert!(parse_bool_arg("maybe").is_err());
    }
}
