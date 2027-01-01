//! Minimal EDID 1.3/1.4 parser extracting manufacturer PNP ID, monitor name, and serial string.

use super::registry::MonitorRegistry;

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Edid {
    pub manufacturer: String,
    pub name: Option<String>,
    pub serial: Option<String>,
}

const HEADER: [u8; 8] = [0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00];

impl Edid {
    pub fn parse(data: &[u8]) -> Option<Edid> {
        if data.len() < 128 || data[..8] != HEADER { return None; }
        let id = u16::from_be_bytes([data[8], data[9]]);
        let mfg = [b'@' + ((id >> 10) & 0x1F) as u8, b'@' + ((id >> 5) & 0x1F) as u8, b'@' + (id & 0x1F) as u8];
        let manufacturer = std::str::from_utf8(&mfg).unwrap_or("???").to_string();
        let mut edid = Edid { manufacturer, name: None, serial: None };
        for d in data[54..126].as_chunks::<18>().0 {
            if d[..3] != [0, 0, 0] || !matches!(d[3], 0xFC | 0xFF) { continue; }
            let raw = d[5..].split(|&b| b == b'\n').next().unwrap_or_default();
            let text = String::from_utf8_lossy(raw).trim().to_string();
            if d[3] == 0xFC { edid.name = Some(text); } else { edid.serial = Some(text); }
        }
        // Some EDIDs only say "ROG", "ASUS" or nothing at all: the product code still tells which model it is.
        if edid.name.as_deref().is_none_or(|n| n.is_empty() || n.eq_ignore_ascii_case("ASUS") || n.eq_ignore_ascii_case("ROG"))
            && let Some(m) = MonitorRegistry::global().model_by_edid_code(&edid.manufacturer, u16::from_le_bytes([data[10], data[11]]))
        {
            edid.name = Some(m.model.clone());
        }
        Some(edid)
    }
}
