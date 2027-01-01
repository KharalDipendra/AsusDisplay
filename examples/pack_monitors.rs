//! Packs `data/monitors.json` into `assets/monitors.bin`: `cargo run --example pack_monitors`.

use asusdisplay::protocol::registry::{Manifest, MonitorRegistry};

fn main() -> Result<(), String> {
    let root = std::path::Path::new(env!("CARGO_MANIFEST_DIR"));
    let json = std::fs::read_to_string(root.join("data/monitors.json")).map_err(|e| e.to_string())?;
    let bytes = MonitorRegistry::encode_bytes(&Manifest::from_json(&json)?)?;
    std::fs::write(root.join("assets/monitors.bin"), &bytes).map_err(|e| e.to_string())?;
    println!("assets/monitors.bin: {} bytes", bytes.len());
    Ok(())
}
