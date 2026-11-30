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
}

#[derive(Subcommand)]
enum LightbarAction {
    /// White light: brightness 0-100, temperature 2700-6500 K
    White { brightness: u8, kelvin: u16 },
    /// Colour: effect is static/breath/strobe/cycle/rainbow, then R G B (0-255)
    Rgb { effect: String, r: u8, g: u8, b: u8 },
    /// Turn the light bar off
    Off,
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
    Export { name: String, file: std::path::PathBuf },
    /// Import a profile from a JSON file
    Import { file: std::path::PathBuf },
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
    if let Command::Lightbar { action } = &cli.command {
        return lightbar(action);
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
        let hint = if cfg!(target_os = "linux") { "Load i2c-dev and install the udev rule (see README), or retry with -v" } else { "check the monitor supports DDC/CI and it's enabled in the OSD" };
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
            let features: Vec<Value> = m
                .features(cli.all)
                .into_iter()
                .filter(|f| f.kind != Kind::Action)
                .map(|f| match m.read(&f) {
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
            let mut group = "";
            for f in m.features(cli.all).into_iter().filter(|f| f.kind != Kind::Action) {
                if f.group != group {
                    group = f.group;
                    println!("\n  {group}");
                }
                let value = m.read(&f).map_or_else(|e| format!("<{e}>"), |r| r.text);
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
        Command::Lightbar { .. } => unreachable!("handled before selecting monitors"),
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
    }
    Ok(())
}

fn lightbar(action: &LightbarAction) -> Result<()> {
    use asusdisplay::lightbar::{self, Effect};

    let mut bars = lightbar::find();
    let bar = bars.first_mut().ok_or("no light bar found (USB 0b05:1ac8)")?;
    match action {
        LightbarAction::Off => bar.off(),
        LightbarAction::White { brightness, kelvin } => bar.set_white(*brightness, *kelvin),
        LightbarAction::Rgb { effect, r, g, b } => {
            let effect = match effect.to_ascii_lowercase().as_str() {
                "static" => Effect::Static,
                "breath" => Effect::Breath,
                "strobe" => Effect::Strobe,
                "cycle" => Effect::Cycle,
                "rainbow" => Effect::Rainbow,
                _ => return Err("effect is static, breath, strobe, cycle or rainbow".into()),
            };
            bar.set_rgb(effect, *r, *g, *b)
        }
    }
}
