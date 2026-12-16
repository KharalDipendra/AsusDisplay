//! OS-independent DDC/CI I2C wire framing (VESA DDC/CI v1.1).

use std::ops::Deref;

use super::Vcp;

pub const DDC_ADDRESS: u16 = 0x37;
pub const EDID_ADDRESS: u16 = 0x50;
pub const HOST_ADDRESS: u8 = 0x51;
pub const VCP_REPLY_LEN: usize = 11;
pub const CAPS_REPLY_LEN: usize = 38;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Reply<T> { Ok(T), Unsupported, Retry }

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Packet { buf: [u8; 8], len: u8 }

impl Packet {
    #[inline] pub fn as_slice(&self) -> &[u8] { &self.buf[..usize::from(self.len)] }
}
impl Deref for Packet {
    type Target = [u8];
    #[inline] fn deref(&self) -> &[u8] { self.as_slice() }
}
impl AsRef<[u8]> for Packet {
    #[inline] fn as_ref(&self) -> &[u8] { self.as_slice() }
}

/// Request bytes after I2C address: source `0x51`, `0x80 | len`, payload, XOR checksum seeded with `0x6E`.
pub fn packet(data: &[u8]) -> Packet {
    assert!(data.len() <= 5, "DDC/CI request payload exceeds 5 bytes");
    let mut buf = [0u8; 8];
    buf[0] = HOST_ADDRESS;
    buf[1] = 0x80 | data.len() as u8;
    buf[2..2 + data.len()].copy_from_slice(data);
    let end = 2 + data.len();
    buf[end] = buf[..end].iter().fold(0x6Eu8, |c, &b| c ^ b);
    Packet { buf, len: (end + 1) as u8 }
}

#[inline] pub fn build_get_vcp(code: u8) -> [u8; 5] {
    let p = packet(&[0x01, code]);
    [p.buf[0], p.buf[1], p.buf[2], p.buf[3], p.buf[4]]
}
#[inline] pub fn build_set_vcp(code: u8, value: u16) -> [u8; 7] {
    let [hi, lo] = value.to_be_bytes();
    let p = packet(&[0x03, code, hi, lo]);
    [p.buf[0], p.buf[1], p.buf[2], p.buf[3], p.buf[4], p.buf[5], p.buf[6]]
}
#[inline] pub fn build_caps_req(offset: u16) -> [u8; 6] {
    let [hi, lo] = offset.to_be_bytes();
    let p = packet(&[0xF3, hi, lo]);
    [p.buf[0], p.buf[1], p.buf[2], p.buf[3], p.buf[4], p.buf[5]]
}

/// Verifies DDC/CI reply framing and checksum (seeded with `0x50`), returning the payload slice.
pub fn payload(r: &[u8]) -> Option<&[u8]> {
    let len = (*r.get(1)? & 0x7F) as usize;
    if r[0] != 0x6E || r[1] & 0x80 == 0 || len == 0 || r.len() < len + 3 { return None; }
    (r[..len + 2].iter().fold(0x50u8, |c, &b| c ^ b) == r[len + 2]).then(|| &r[2..len + 2])
}

pub fn parse_vcp_reply(r: &[u8], code: u8) -> Reply<Vcp> {
    match payload(r) {
        Some(&[0x02, 0x00, c, _, mh, ml, sh, sl]) if c == code => Reply::Ok(Vcp {
            current: u16::from_be_bytes([sh, sl]),
            max: u16::from_be_bytes([mh, ml]),
        }),
        Some(&[0x02, 0x01, c, ..]) if c == code => Reply::Unsupported,
        _ => Reply::Retry,
    }
}

pub fn parse_caps_fragment(r: &[u8], offset: u16) -> Reply<&[u8]> {
    match payload(r) {
        Some([0xE3, hi, lo, data @ ..]) if u16::from_be_bytes([*hi, *lo]) == offset => Reply::Ok(data),
        _ => Reply::Retry,
    }
}
