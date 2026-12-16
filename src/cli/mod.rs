use std::collections::{BTreeMap, HashMap};
use std::path::PathBuf;
use std::process::ExitCode;

use asusdisplay::daemon_ipc::{self, DaemonRequest};
use asusdisplay::dial::{self, DialInfo, DialMode};
use asusdisplay::lightbar::{self, Effect, LightBarHwState};
use asusdisplay::updater::{self, ApplyOutcome};
use asusdisplay::{
    Feature, Kind, Monitor, Options, ProductLine, Reading, Result, color_report, firmware, icc,
    multiframe, os_controls, parse_number, profiles, report, zenscreen,
};
use clap::{Parser, Subcommand};
use serde::Serialize;
use serde_json::{Value, json};

/// Control ASUS monitors over DDC/CI.
#[derive(Parser)]
#[command(version, after_help = "Values: 50, +5, -10, 0x32, a choice name from 'features', or on/off/toggle.")]
pub struct Cli {
    #[command(subcommand)] command: Command,
    #[arg(short, long, global = true, help = "Monitor: index from 'list', part of the model name, serial, id, connector, or 'all'")] display: Option<String>,
    #[arg(short, long, global = true, help = "Also show features the monitor doesn't advertise")] all: bool,
    #[arg(short, long, global = true, help = "Allow disruptive settings and values the monitor doesn't advertise")] force: bool,
    #[arg(short, long, global = true, help = "Use /dev/i2c-N and skip discovery")] bus: Option<u32>,
    #[arg(long, global = true, default_value_t = 1.0, help = "Scale DDC/CI delays; try 2 if reads fail")] sleep_mult: f64,
    #[arg(long, global = true, help = "Ignore cached monitor capabilities and re-read over DDC/CI")] no_cache: bool,
    #[arg(long, global = true, help = "Output JSON instead of human-readable text")] json: bool,
    #[arg(short, long, global = true, help = "Show bus discovery")] verbose: bool,
}

#[derive(Subcommand)]
enum Command {
    #[command(about = "List monitors")] List,
    #[command(about = "Show every setting and its value")] Status,
    #[command(about = "Show feature names, VCP codes and accepted values")] Features,
    #[command(about = "Read a setting")] Get { feature: String },
    #[command(about = "Change a setting")] Set { feature: String, #[arg(allow_hyphen_values = true)] value: String },
    #[command(about = "List settings the monitor doesn't expose, and why")] Debug,
    #[command(about = "Print the monitor's capabilities string")] Caps,
    #[command(about = "Read or write any VCP code, without checks")] Raw { code: String, value: Option<String> },
    #[command(about = "Control the monitor light bar (USB HID 0b05:1ac8)")] Lightbar { #[command(subcommand)] action: LightbarAction },
    #[command(about = "Manage saved monitor profiles")] Profile { #[command(subcommand)] action: ProfileAction },
    #[command(about = "Generate a Markdown device support report")] Report,
    #[command(about = "Check ASUS public CDN for monitor firmware updates")] Firmware { #[command(subcommand)] action: FirmwareAction },
    #[command(about = "Fetch factory color calibration report by monitor serial number")] ColorReport { #[arg(long, help = "Optional path to export a printable HTML+SVG report")] out: Option<PathBuf> },
    #[command(about = "Manage OS color calibration (.icc / .icm) profiles")] Icc { #[command(subcommand)] action: IccAction },
    #[command(about = "Control the ASUS ProArt CaliContrO MCA02 USB HID Dial (0b05:1ce0)")] Dial { #[command(subcommand)] action: DialAction },
    #[command(about = "Show ZenScreen portable monitor battery and USB-PD power status")] Zenscreen,
    #[command(about = "Query or toggle OS display, HDR, rotation, theme, and taskbar settings")] Os { #[command(subcommand)] action: OsAction },
    #[command(about = "Snap the active window to a MultiFrame zone (layout 1-13, 0-based zone index)")] Snap { layout: u8, zone: usize, #[arg(long, default_value_t = 0, help = "Zero-based OS display index")] screen: usize },
    #[command(about = "Check for or install AsusDisplay updates from GitHub Releases")] Update { #[arg(long, help = "Only check for updates without downloading or installing")] check: bool },
}
#[derive(Subcommand)]
enum LightbarAction {
    #[command(about = "Read connected light bar hardware status and zones")] Status,
    #[command(alias = "front", about = "Front white light: brightness 0-100, temperature 2700-6500 K")] White { brightness: u8, kelvin: u16 },
    #[command(about = "Turn the front white light off without changing back RGB")] FrontOff,
    #[command(about = "Back Aura RGB colour: effect is static/breath/strobe/cycle/rainbow, then R G B (0-255)")] Rgb { effect: String, r: u8, g: u8, b: u8 },
    #[command(about = "Turn the back Aura RGB light off without changing front white light")] RgbOff,
    #[command(about = "Apply a saved light bar preset by name (e.g. Reading, Gaming, Night)")] Preset { name: String },
    #[command(about = "Turn both light bar zones off")] Off,
}
#[derive(Subcommand)]
enum FirmwareAction { #[command(about = "Probe ASUS CDN for newer scalar/MCU firmware")] Check { #[arg(long, help = "Download the update archive into this directory if available")] download: Option<PathBuf> } }
#[derive(Subcommand)]
enum IccAction { #[command(about = "List installed .icc / .icm profiles")] List, #[command(about = "Install an .icc / .icm color profile")] Install { file: PathBuf } }
#[derive(Subcommand)]
enum DialAction {
    #[command(about = "Read connected CaliContrO MCA02 dial status and settings")] Status,
    #[command(about = "Set dial mode: ms | asus | osd (calicontrol) | calibration")] Mode { mode: String },
    #[command(about = "Enable or disable dial haptic vibration (on/off)")] Vibration { state: String },
}
#[derive(Subcommand)]
enum OsAction {
    #[command(about = "Show OS display geometry, HDR state, themes, and taskbar auto-hide")] Info,
    #[command(about = "Enable or disable OS HDR for the selected monitor (on/off)")] Hdr { state: String },
    #[command(about = "Rotate the selected monitor (0, 90, 180, or 270 degrees)")] Rotate { degrees: u16 },
    #[command(about = "Set OS light/dark theme for system, app, or both")] Theme { #[arg(help = "Target: system | app | both")] target: String, #[arg(help = "Mode: light | dark")] mode: String },
    #[command(about = "Enable or disable Windows taskbar auto-hide (on/off)")] TaskbarAutohide { state: String },
}
#[derive(Subcommand)]
enum ProfileAction {
    #[command(about = "List saved profiles")] List,
    #[command(about = "Save current monitor settings as a profile")] Save { name: String },
    #[command(about = "Apply a saved profile to the monitor")] Apply { name: String },
    #[command(about = "Delete a saved profile")] Delete { name: String },
    #[command(about = "Export a saved profile to a JSON file")] Export { name: String, file: PathBuf, #[arg(long, help = "Export in ASUS DisplayWidget Center (DWC) native JSON format")] dwc: bool },
    #[command(about = "Import a profile from a JSON file")] Import { file: PathBuf },
}

pub fn run_main() -> ExitCode {
    match run(&Cli::parse()) { Ok(()) => ExitCode::SUCCESS, Err(e) => { eprintln!("error: {e}"); ExitCode::FAILURE } }
}

fn print_json(v: &(impl Serialize + ?Sized)) -> Result<()> { println!("{}", serde_json::to_string_pretty(v).map_err(|e| e.to_string())?); Ok(()) }
fn emit<T: Serialize + ?Sized>(j: bool, v: &T, text: impl FnOnce()) -> Result<()> { if j { print_json(v) } else { text(); Ok(()) } }
fn emit_slice<T: Serialize>(j: bool, xs: &[T], text: impl FnOnce()) -> Result<()> {
    if !j { text(); Ok(()) } else if xs.len() == 1 { print_json(&xs[0]) } else { print_json(xs) }
}
fn out(j: bool, val: impl FnOnce() -> Value, text: impl FnOnce()) -> Value { if j { val() } else { text(); Value::Null } }
fn can_use_daemon(c: &Cli) -> bool { c.bus.is_none() && !c.no_cache && !c.verbose && (c.sleep_mult - 1.0).abs() < f64::EPSILON }
fn print_mon_row(i: usize, m: &str, id: &str, conn: Option<&str>, sn: Option<&str>) {
    println!("{i}: {m:<12} {id:<14} {:<6} serial {}", conn.unwrap_or(""), sn.unwrap_or("-"));
}
fn parse_bool_arg(s: &str) -> Result<bool> {
    asusdisplay::protocol::parse_bool(s).or_else(|| match s.trim().to_ascii_lowercase().as_str() {
        "enable" | "enabled" => Some(true), "disable" | "disabled" => Some(false), _ => None,
    }).ok_or_else(|| format!("expected on/off, got '{s}'"))
}
fn reading_json(f: &Feature, r: &Reading, mon: Option<(&str, &str)>) -> Value {
    let mut o = json!({ "key": f.key, "label": f.label, "code": format!("0x{:02X}", f.code), "current": r.current, "max": r.max, "text": r.text, "unavailable": r.unavailable, "on": r.on, "selected": r.selected });
    if let Some(m) = o.as_object_mut() {
        if let Some((model, id)) = mon { m.insert("model".into(), json!(model)); m.insert("id".into(), json!(id)); }
        else { m.insert("group".into(), json!(f.group)); }
    }
    o
}

fn run(cli: &Cli) -> Result<()> {
    if let Some(res) = global_cmd(cli) { return res; }
    if can_use_daemon(cli) && let Some(res) = try_via_daemon(cli) { return res; }
    let mut monitors = asusdisplay::enumerate(&Options { bus: cli.bus, sleep_multiplier: cli.sleep_mult, no_cache: cli.no_cache, verbose: cli.verbose });
    if monitors.is_empty() {
        let hint = asusdisplay::discovery_hint().unwrap_or_else(|| if cfg!(target_os = "linux") {
            "Load i2c-dev and install the udev rule (see README), or retry with -v".into()
        } else { "check the monitor supports DDC/CI and it's enabled in the OSD".into() });
        return Err(format!("no DDC/CI monitors found. {hint}"));
    }
    if matches!(cli.command, Command::List) {
        let items: Vec<Value> = if cli.json {
            monitors.iter().enumerate().map(|(i, m)| json!({
                "index": i, "model": m.model, "id": m.id, "connector": m.connector,
                "manufacturer": m.edid.as_ref().map(|e| &e.manufacturer), "serial": m.edid.as_ref().and_then(|e| e.serial.as_deref()),
                "product_line": m.product_line(), "is_asus": m.is_asus(), "is_oled": m.is_oled(),
            })).collect()
        } else { Vec::new() };
        return emit(cli.json, &items, || for (i, m) in monitors.iter().enumerate() {
            print_mon_row(i, &m.model, &m.id, m.connector.as_deref(), m.edid.as_ref().and_then(|e| e.serial.as_deref()));
        });
    }
    let selected = Monitor::select_indices(&monitors, cli.display.as_deref())?;
    let mut results = Vec::with_capacity(if cli.json { selected.len() } else { 0 });
    for &i in &selected {
        let m = &mut monitors[i];
        if !cli.json && selected.len() > 1 { println!("== {} ({})", m.model, m.id); }
        let val = monitor_cmd(m, cli)?;
        if cli.json { results.push(val); }
    }
    if cli.json && !results.is_empty() { emit_slice(true, &results, || {})?; }
    Ok(())
}

fn try_via_daemon(cli: &Cli) -> Option<Result<()>> {
    let req = match &cli.command {
        Command::List => DaemonRequest::List,
        Command::Status => DaemonRequest::Status { display: cli.display.clone(), all: cli.all },
        Command::Get { feature } => DaemonRequest::Get { display: cli.display.clone(), feature: feature.clone() },
        Command::Set { feature, value } => DaemonRequest::Set { display: cli.display.clone(), feature: feature.clone(), value: value.clone(), force: cli.force },
        Command::Profile { action: ProfileAction::Apply { name } } => DaemonRequest::ApplyProfile { display: cli.display.clone(), name: name.clone() },
        _ => return None,
    };
    let reply = daemon_ipc::try_send(&req)?;
    if !reply.ok {
        let msg = reply.error.unwrap_or_else(|| "daemon request failed".into());
        if msg.contains("unknown variant") { return None; }
        return Some(Err(msg));
    }
    Some(match &cli.command {
        Command::List => emit(cli.json, &reply.monitors, || for m in &reply.monitors { print_mon_row(m.index, &m.model, &m.id, m.connector.as_deref(), m.serial.as_deref()); }),
        Command::Status => emit_slice(cli.json, &reply.statuses, || for s in &reply.statuses {
            if reply.statuses.len() > 1 { println!("== {} ({})", s.model, s.id); }
            println!("{} ({})", s.model, s.id);
            let mut group = "";
            for it in &s.features {
                let g = it.group.as_deref().unwrap_or("");
                if !g.is_empty() && g != group { group = g; println!("\n  {group}"); }
                println!("    {:<24} {}", it.key.as_deref().unwrap_or(""), it.error.as_deref().map_or_else(|| it.text.clone(), |e| format!("<{e}>")));
            }
        }),
        Command::Get { .. } | Command::Profile { action: ProfileAction::Apply { .. } } => emit_slice(cli.json, &reply.items, || for it in &reply.items {
            if reply.items.len() > 1 { println!("== {} ({})", it.model, it.id); }
            println!("{}", it.text);
        }),
        Command::Set { feature, value } => if !cli.json { Ok(()) }
            else if reply.items.is_empty() { print_json(&json!({ "ok": true, "feature": feature, "value": value })) }
            else { emit_slice(true, &reply.items, || {}) },
        _ => unreachable!(),
    })
}

fn global_cmd(cli: &Cli) -> Option<Result<()>> {
    let j = cli.json;
    Some(match &cli.command {
        Command::Lightbar { action } => lightbar_cmd(action, j),
        Command::Dial { action } => dial_cmd(action, j),
        Command::Update { check } => update_cmd(*check, j),
        Command::Icc { action } => match action {
            IccAction::List => { let l = icc::list_installed_profiles(); emit(j, &l, || { if l.is_empty() { println!("no installed .icc/.icm profiles found"); } for p in &l { println!("{}", p.display()); } }) }
            IccAction::Install { file } => icc::install_icc_profile(file).and_then(|p| emit(j, &json!({ "installed": p }), || println!("installed ICC profile to {}", p.display()))),
        },
        Command::Snap { layout, zone, screen } => (|| {
            if !(1..=13).contains(layout) { return Err("layout must be 1..=13".into()); }
            let ds = os_controls::query_displays();
            let t = multiframe::snap_active_zone(ds.get(*screen).ok_or_else(|| format!("no OS display at index {screen}"))?.work_area, *layout, *zone)?;
            emit(j, &t, || println!("snapped active window to layout {layout} zone {zone} ({}x{}+{}+{})", t.width, t.height, t.x, t.y))
        })(),
        Command::Profile { action } if !matches!(action, ProfileAction::Save { .. } | ProfileAction::Apply { .. }) => match action {
            ProfileAction::List => { let l = profiles::list_profiles(); emit(j, &l, || { if l.is_empty() { println!("no saved profiles"); } for p in &l { println!("{:<24} {:<14} ({} settings)", p.name, p.model, p.vcp_values.len()); } }) }
            ProfileAction::Delete { name } => profiles::delete_profile(name).and_then(|()| emit(j, &json!({ "deleted": name }), || println!("deleted profile '{name}'"))),
            ProfileAction::Export { name, file, dwc } => (|| {
                let p = profiles::load_profile(name)?;
                if *dwc { profiles::export_dwc_profile(&p, ProductLine::from_model(&p.model), file)?; } else { profiles::export_profile(&p, file)?; }
                emit(j, &json!({ "exported": p.name, "file": file, "dwc": dwc }), || println!("exported profile '{}' to {}", p.name, file.display()))
            })(),
            ProfileAction::Import { file } => profiles::import_profile(file).and_then(|p| emit(j, &p, || println!("imported profile '{}' ({} settings)", p.name, p.vcp_values.len()))),
            _ => unreachable!(),
        },
        Command::Os { action } if !matches!(action, OsAction::Hdr { .. } | OsAction::Rotate { .. }) => match action {
            OsAction::Info => {
                let (ds, th, tb) = (os_controls::query_displays(), os_controls::get_os_themes(), os_controls::get_taskbar_autohide().ok());
                emit(j, &json!({ "displays": ds, "themes": th, "taskbar_autohide": tb }), || {
                    for (i, d) in ds.iter().enumerate() {
                        println!("{i}: {} ({}) {}x{}@{}Hz rot={}° hdr={}/{} primary={}", d.name, d.id, d.width, d.height, d.refresh_hz, d.orientation_deg,
                            if d.hdr_supported { "supported" } else { "no" }, if d.hdr_enabled { "on" } else { "off" }, d.primary);
                    }
                    println!("themes: system={}, app={}", if th.system_light { "light" } else { "dark" }, if th.app_light { "light" } else { "dark" });
                    if let Some(on) = tb { println!("taskbar auto-hide: {}", if on { "on" } else { "off" }); }
                })
            }
            OsAction::Theme { target, mode } => (|| {
                let light = match mode.trim().to_ascii_lowercase().as_str() { "light" => true, "dark" => false, _ => return Err("mode must be 'light' or 'dark'".into()) };
                match target.trim().to_ascii_lowercase().as_str() {
                    "system" => os_controls::set_system_light_theme(light)?, "app" | "apps" => os_controls::set_app_light_theme(light)?,
                    "both" => os_controls::set_os_theme(light, light)?, _ => return Err("target must be 'system', 'app', or 'both'".into()),
                }
                emit(j, &os_controls::get_os_themes(), || println!("theme updated"))
            })(),
            OsAction::TaskbarAutohide { state } => parse_bool_arg(state).and_then(|on| {
                os_controls::set_taskbar_autohide(on)?;
                emit(j, &json!({ "taskbar_autohide": on }), || println!("taskbar auto-hide {}", if on { "enabled" } else { "disabled" }))
            }),
            _ => unreachable!(),
        },
        _ => return None,
    })
}

fn monitor_cmd(m: &mut Monitor, cli: &Cli) -> Result<Value> {
    let j = cli.json;
    match &cli.command {
        Command::Status => {
            let mut cache = HashMap::new();
            let rows: Vec<_> = m.features(cli.all).into_iter().filter(|f| f.kind != Kind::Action).map(|f| { let r = m.read_cached(&f, &mut cache); (f, r) }).collect();
            Ok(out(j, || {
                let features: Vec<_> = rows.iter().map(|(f, res)| match res {
                    Ok(r) => reading_json(f, r, None),
                    Err(e) => json!({ "key": f.key, "label": f.label, "group": f.group, "code": format!("0x{:02X}", f.code), "error": e }),
                }).collect();
                json!({ "model": m.model, "id": m.id, "connector": m.connector, "product_line": m.product_line(), "is_oled": m.is_oled(), "features": features })
            }, || {
                println!("{} ({}, {:?})", m.model, m.id, m.product_line());
                let mut g = "";
                for (f, res) in &rows {
                    if f.group != g { g = f.group; println!("\n  {g}"); }
                    println!("    {:<24} {}", f.key, res.as_ref().map_or_else(|e| format!("<{e}>"), |r| r.text.clone()));
                }
            }))
        }
        Command::Features => {
            let feats = m.features(cli.all);
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "features": feats }), || for f in &feats {
                let code = if f.kind == Kind::Toggle { format!("0x{:02X}/{:04X}", f.code, f.bit) } else { format!("0x{:02X}", f.code) };
                println!("{:<24} {code:<12} {}{}", f.key, f.label, if f.force { " (needs --force)" } else { "" });
                if !f.choices.is_empty() { println!("{:<37} {}", "", f.choices.iter().map(|c| c.name.as_ref()).collect::<Vec<_>>().join(", ")); }
            }))
        }
        Command::Get { feature } => {
            let f = m.feature(feature).ok_or_else(|| format!("unknown feature '{feature}', see 'features --all'"))?;
            let r = m.read(&f)?;
            Ok(out(j, || reading_json(&f, &r, Some((&m.model, &m.id))), || println!("{}", r.text)))
        }
        Command::Set { feature, value } => {
            let f = m.feature(feature).ok_or_else(|| format!("unknown feature '{feature}', see 'features --all'"))?;
            m.write(&f, value, cli.force)?;
            Ok(out(j, || json!({ "ok": true, "model": m.model, "id": m.id, "key": f.key, "value": value }), || {}))
        }
        Command::Debug => {
            let un = m.unsupported();
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "unsupported": un }), || {
                if un.is_empty() { println!("every known setting is supported on this monitor"); }
                for s in &un { println!("{:<24} 0x{:02X}  {}", s.feature.key, s.feature.code, s.reason); }
            }))
        }
        Command::Caps => {
            let (raw, vcp) = { let c = m.capabilities()?; (c.raw.clone(), c.vcp_map()) };
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "raw": raw, "vcp": vcp.iter().map(|(k, vs)| (format!("0x{k:02X}"), vs.iter().map(|v| format!("0x{v:02X}")).collect::<Vec<_>>())).collect::<BTreeMap<_, _>>() }),
                || { println!("{raw}\n"); for (k, vs) in &vcp { println!("0x{k:02X} {}", vs.iter().map(|v| format!("{v:02X}")).collect::<Vec<_>>().join(" ")); } }))
        }
        Command::Raw { code, value } => {
            let c = parse_number(code).and_then(|v| u8::try_from(v).ok()).ok_or("code must be 0-255 (0xE2 or 226)")?;
            if let Some(rv) = value {
                let v = parse_number(rv).and_then(|v| u16::try_from(v).ok()).ok_or("value must be 0-65535")?;
                m.set_vcp(c, v)?;
                Ok(out(j, || json!({ "ok": true, "model": m.model, "id": m.id, "code": format!("0x{c:02X}"), "value": v }), || {}))
            } else {
                let vcp = m.get_vcp(c)?;
                Ok(out(j, || json!({ "model": m.model, "id": m.id, "code": format!("0x{c:02X}"), "current": vcp.current, "max": vcp.max }),
                    || println!("current {0} (0x{0:04X}), max {1} (0x{1:04X})", vcp.current, vcp.max)))
            }
        }
        Command::Profile { action: ProfileAction::Save { name } } => {
            let p = profiles::capture_profile(m, name)?;
            let path = profiles::save_profile_to_disk(&p)?;
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "name": p.name, "settings": p.vcp_values.len(), "path": path }),
                || println!("saved profile '{}' ({} settings) to {}", p.name, p.vcp_values.len(), path.display())))
        }
        Command::Profile { action: ProfileAction::Apply { name } } => {
            let p = profiles::load_profile(name)?;
            let n = profiles::apply_profile(m, &p)?;
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "profile": p.name, "applied": n }), || println!("applied profile '{}' ({n} settings)", p.name)))
        }
        Command::Report => { let md = report::generate_device_report(m); Ok(out(j, || json!({ "model": m.model, "id": m.id, "markdown": md }), || print!("{md}"))) }
        Command::Firmware { action: FirmwareAction::Check { download } } => {
            let res = firmware::check_monitor(m)?;
            let dl = match (download.as_deref(), res.download_url.as_deref()) { (Some(d), Some(u)) => Some(firmware::download_update(u, d)?), _ => None };
            Ok(out(j, || json!({ "result": res, "downloaded": dl }), || {
                println!("{} installed: {} (MCU: {})", res.model, res.current_fw_label.as_deref().unwrap_or("unknown"), res.current_mcu.map_or_else(|| "-".into(), |v| v.to_string()));
                if res.up_to_date { println!("firmware is up to date"); } else {
                    println!("update available: {} ({})", res.latest_fw.map(asusdisplay::protocol::format_fw_label).as_deref().unwrap_or("unknown"), res.download_url.as_deref().unwrap_or(""));
                    if let Some(saved) = &dl { println!("downloaded firmware to {}", saved.display()); }
                }
            }))
        }
        Command::ColorReport { out: html_out } => {
            let sn = m.edid.as_ref().and_then(|e| e.serial.as_deref()).filter(|s| !s.is_empty()).ok_or_else(|| format!("monitor {} has no EDID serial number", m.model))?;
            let rep = color_report::fetch_factory_report(sn)?;
            if let Some(p) = html_out.as_deref() { color_report::save_html_report(&rep, p)?; }
            Ok(out(j, || json!({ "report": rep, "saved_html": html_out }), || {
                println!("{} ({}) · Date: {} · Meter: {}\nsRGB coverage: {:.2}% ({}) · Avg dE: {:.2} · Max dE: {:.2} · Gamma: {:.2}",
                    rep.model, rep.serial, rep.date, rep.color_meter, rep.srgb_coverage_pct, if rep.gamut_pass { "pass" } else { "fail" }, rep.delta_e_avg, rep.delta_e_max, rep.srgb_gamma);
                if let Some(p) = html_out.as_deref() { println!("saved HTML report to {}", p.display()); }
            }))
        }
        Command::Zenscreen => {
            let (b, pin, pout, h) = (m.get_vcp(0xD5).ok().map(|v| v.current).filter(|&v| v <= 100), m.get_vcp(0xD8).ok().map(|v| v.current), m.get_vcp(0xD9).ok().map(|v| v.current), zenscreen::host_power_status());
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "battery_percent": b, "pd_in_watts": pin, "pd_out_watts": pout, "host_on_ac": h.on_ac, "host_battery_percent": h.battery_percent }), || {
                println!("{} ({})\n  monitor battery (0xD5): {}\n  USB-C PD-In (0xD8):     {}\n  USB-C PD-Out (0xD9):    {}\n  host power:             {} ({})",
                    m.model, m.id, b.map_or_else(|| "-".into(), |v| format!("{v}%")), pin.map_or_else(|| "-".into(), |v| format!("{v} W")),
                    pout.map_or_else(|| "-".into(), |v| format!("{v} W")), if h.on_ac { "AC" } else { "Battery" }, h.battery_percent.map_or_else(|| "-".into(), |v| format!("{v}%")));
            }))
        }
        Command::Os { action: OsAction::Hdr { state } } => {
            let on = parse_bool_arg(state)?;
            os_controls::set_hdr(&m.id, on)?;
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "hdr": on }), || println!("{} HDR {}", m.model, if on { "enabled" } else { "disabled" })))
        }
        Command::Os { action: OsAction::Rotate { degrees } } => {
            if !matches!(degrees, 0 | 90 | 180 | 270) { return Err("degrees must be 0, 90, 180, or 270".into()); }
            os_controls::rotate_display(&m.id, m.connector.as_deref(), *degrees)?;
            Ok(out(j, || json!({ "model": m.model, "id": m.id, "degrees": degrees }), || println!("rotated {} to {degrees}°", m.model)))
        }
        _ => unreachable!(),
    }
}

fn dial_cmd(action: &DialAction, j: bool) -> Result<()> {
    let mut devs = dial::find();
    if devs.is_empty() { return if matches!(action, DialAction::Status) && j { print_json(&Vec::<DialInfo>::new()) } else { Err("no CaliContrO MCA02 dial found (USB 0b05:1ce0)".into()) }; }
    match action {
        DialAction::Status => {
            let infos = devs.iter_mut().map(|d| d.info()).collect::<Result<Vec<_>>>()?;
            emit(j, &infos, || for i in &infos { println!("{} · mode: {} · vibration: {} · FW: {} · UUID: {}", i.path, i.mode.label(), if i.vibration { "on" } else { "off" }, i.firmware.as_deref().unwrap_or("-"), i.uuid.as_deref().unwrap_or("-")); })
        }
        DialAction::Mode { mode } => { let m = DialMode::parse(mode).ok_or("mode is ms, asus, osd (calicontrol), or calibration")?; for d in &mut devs { d.set_mode(m)?; } emit(j, &json!({ "mode": m }), || println!("dial mode set to {}", m.label())) }
        DialAction::Vibration { state } => { let on = parse_bool_arg(state)?; for d in &mut devs { d.set_vibration(on)?; } emit(j, &json!({ "vibration": on }), || println!("dial vibration {}", if on { "enabled" } else { "disabled" })) }
    }
}

fn update_cmd(check: bool, j: bool) -> Result<()> {
    let info = updater::check_for_update()?;
    let hdr = || println!("Update available: {} -> {} ({})\nRelease: {}", info.current_version, info.latest_version, info.install_kind.label(), info.release_url);
    if check || !info.update_available { return emit(j, &info, || if !info.update_available { println!("AsusDisplay {} is up to date", info.current_version); } else { hdr(); }); }
    if !j {
        hdr();
        if let Some(name) = &info.asset_name { if let Some(sz) = info.asset_size { println!("Downloading {name} ({:.1} MB)...", sz as f64 / 1_048_576.0); } else { println!("Downloading {name}..."); } }
    }
    let (applied, msg, url) = match updater::download_and_apply(&info, false, true)? {
        ApplyOutcome::Restarting(m) => (true, m, None),
        ApplyOutcome::ManualRequired { message, url } => (false, message, Some(url)),
    };
    emit(j, &json!({ "update": info, "applied": applied, "message": msg }), || { println!("{msg}"); if let Some(u) = url.filter(|u| !msg.contains(u)) { println!("Download: {u}"); } })
}

fn lightbar_cmd(action: &LightbarAction, j: bool) -> Result<()> {
    let mut bars = lightbar::find();
    if bars.is_empty() { return if matches!(action, LightbarAction::Status) && j { print_json(&Vec::<LightBarHwState>::new()) } else { Err("no light bar found (USB 0b05:1ac8)".into()) }; }
    match action {
        LightbarAction::Status => {
            let states: Vec<_> = bars.iter_mut().map(|b| b.read_hw_state()).collect();
            emit(j, &states, || for s in &states {
                println!("{} ({}) FW={} serial={}\n  front: {} ({}% / {}K) · back RGB: {} ({:?}, {},{},{}) · overpower={}",
                    s.model.as_deref().unwrap_or("LightBar"), s.path, s.firmware.as_deref().unwrap_or("-"), s.serial.as_deref().unwrap_or("-"),
                    if s.front_on { "on" } else { "off" }, s.brightness, s.kelvin, if s.rgb_on { "on" } else { "off" }, s.effect, s.r, s.g, s.b, s.overpower);
            })
        }
        LightbarAction::Preset { name } => {
            let preset = lightbar::load_presets_for(bars[0].serial()).into_iter().find(|p| p.name.eq_ignore_ascii_case(name.trim())).ok_or_else(|| format!("light bar preset '{name}' not found"))?;
            for b in &mut bars { b.apply_zones(&preset.zones)?; }
            emit(j, &preset, || println!("applied light bar preset '{}'", preset.name))
        }
        action => {
            let val = match action {
                LightbarAction::Off => { for b in &mut bars { b.off()?; } json!({ "ok": true, "action": "off" }) }
                LightbarAction::FrontOff => { for b in &mut bars { b.set_front_off()?; } json!({ "ok": true, "action": "front-off" }) }
                LightbarAction::RgbOff => { for b in &mut bars { b.set_rgb_off()?; } json!({ "ok": true, "action": "rgb-off" }) }
                LightbarAction::White { brightness, kelvin } => { for b in &mut bars { b.set_white(*brightness, *kelvin)?; } json!({ "ok": true, "brightness": brightness, "kelvin": kelvin }) }
                LightbarAction::Rgb { effect, r, g, b } => { let e = Effect::parse(effect).ok_or("effect is static, breath, strobe, cycle or rainbow")?; for bar in &mut bars { bar.set_rgb(e, *r, *g, *b)?; } json!({ "ok": true, "effect": e, "r": r, "g": g, "b": b }) }
                _ => unreachable!(),
            };
            emit(j, &val, || {})
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_subcommands_flags_and_daemon_guard() {
        let p = |a: &[&str]| Cli::try_parse_from(a).unwrap();
        assert!(matches!(p(&["asusdisplay", "lightbar", "front", "80", "4500"]).command, Command::Lightbar { action: LightbarAction::White { brightness: 80, kelvin: 4500 } }));
        assert!(matches!(p(&["asusdisplay", "profile", "export", "Work", "w.json"]).command, Command::Profile { action: ProfileAction::Export { dwc: false, .. } }));
        assert!(matches!(p(&["asusdisplay", "profile", "export", "Work", "w.json", "--dwc"]).command, Command::Profile { action: ProfileAction::Export { dwc: true, .. } }));
        assert!(matches!(p(&["asusdisplay", "firmware", "check", "--download", "."]).command, Command::Firmware { action: FirmwareAction::Check { download: Some(_) } }));
        assert!(matches!(p(&["asusdisplay", "os", "theme", "both", "dark"]).command, Command::Os { action: OsAction::Theme { target, mode } } if target == "both" && mode == "dark"));
        assert!(matches!(p(&["asusdisplay", "snap", "7", "2", "--screen", "1"]).command, Command::Snap { layout: 7, zone: 2, screen: 1 }));
        assert!(matches!(p(&["asusdisplay", "update", "--check"]).command, Command::Update { check: true }));
        assert!(can_use_daemon(&p(&["asusdisplay", "list"])) && can_use_daemon(&p(&["asusdisplay", "status", "--json"])));
        for b in [&["asusdisplay", "list", "-b", "4"][..], &["asusdisplay", "status", "--no-cache"], &["asusdisplay", "get", "brightness", "-v"], &["asusdisplay", "set", "brightness", "50", "--sleep-mult", "2"]] {
            assert!(!can_use_daemon(&p(b)));
        }
        assert!(parse_bool_arg("enabled").unwrap() && !parse_bool_arg("disabled").unwrap() && parse_bool_arg("maybe").is_err());
    }

    #[test]
    fn json_parity_for_monitor_commands() {
        use asusdisplay::{Ddc, Edid, Vcp};
        struct FakeDdc(HashMap<u8, Vcp>);
        impl Ddc for FakeDdc {
            fn get(&mut self, c: u8) -> Result<Vcp> { self.0.get(&c).copied().ok_or_else(|| "unsupported".into()) }
            fn set(&mut self, c: u8, v: u16) -> Result<()> { self.0.entry(c).or_insert(Vcp { current: v, max: 100 }).current = v; Ok(()) }
            fn capabilities(&mut self) -> Result<String> { Ok("(model(XG27ACDMS)vcp(10 12 DC(04 0A) EF FF))".into()) }
        }
        let ddc = FakeDdc(HashMap::from([(0x10, Vcp { current: 65, max: 100 }), (0x12, Vcp { current: 80, max: 100 }), (0xDC, Vcp { current: 4, max: 10 }), (0xEF, Vcp { current: 0xB1, max: 0x0217 }), (0xFF, Vcp { current: 0x30, max: 102 })]));
        let mut mon = Monitor::new(Box::new(ddc), "fake".into(), None, Some(Edid { manufacturer: "AUS".into(), name: Some("XG27ACDMS".into()), serial: Some("SN1".into()) }), None);
        mon.set_use_cache(false);
        mon.set_skip_sleeps(true);
        for args in [
            &["asusdisplay", "--json", "get", "brightness"][..], &["asusdisplay", "--json", "set", "brightness", "70"],
            &["asusdisplay", "--json", "status"], &["asusdisplay", "--json", "features"], &["asusdisplay", "--json", "debug"],
            &["asusdisplay", "--json", "caps"], &["asusdisplay", "--json", "raw", "0x10"], &["asusdisplay", "--json", "raw", "0x10", "55"],
            &["asusdisplay", "--json", "report"], &["asusdisplay", "--json", "zenscreen"],
        ] { assert!(monitor_cmd(&mut mon, &Cli::try_parse_from(args).unwrap()).unwrap().is_object()); }
        assert!(Monitor::select_indices(std::slice::from_ref(&mon), Some("")).is_err());
    }
}
