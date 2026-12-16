//! Layer 2: Hardware device controllers (monitors, LightBar, Dial, ZenScreen, firmware, color reports).

pub mod color_report;
pub mod dial;
pub mod firmware;
pub mod lightbar;
pub mod monitor;
pub mod zenscreen;

#[cfg(test)]
pub mod mock {
    use std::collections::HashMap;
    use std::sync::{Arc, Mutex};
    use crate::protocol::{Result, Vcp};
    use crate::transport::Ddc;

    #[derive(Clone, Default)]
    pub struct MockLog { pub gets: Arc<Mutex<Vec<u8>>>, pub sets: Arc<Mutex<Vec<(u8, u16)>>> }
    impl MockLog {
        pub fn gets(&self) -> Vec<u8> { self.gets.lock().unwrap().clone() }
        pub fn sets(&self) -> Vec<(u8, u16)> { self.sets.lock().unwrap().clone() }
        pub fn clear(&self) { self.gets.lock().unwrap().clear(); self.sets.lock().unwrap().clear(); }
    }

    pub struct MockDdc { pub values: HashMap<u8, Vcp>, pub caps: Result<String>, log: MockLog }
    impl MockDdc {
        pub fn new(entries: &[(u8, u16, u16)], caps: impl Into<String>) -> (Self, MockLog) {
            let log = MockLog::default();
            let values = entries.iter().map(|&(c, cur, max)| (c, Vcp { current: cur, max })).collect();
            (Self { values, caps: Ok(caps.into()), log: log.clone() }, log)
        }
    }
    impl Ddc for MockDdc {
        fn get(&mut self, code: u8) -> Result<Vcp> {
            self.log.gets.lock().unwrap().push(code);
            self.values.get(&code).copied().ok_or_else(|| format!("0x{code:02X} unsupported"))
        }
        fn set(&mut self, code: u8, value: u16) -> Result<()> {
            self.log.sets.lock().unwrap().push((code, value));
            self.values.get_mut(&code).map(|v| v.current = value).ok_or_else(|| format!("0x{code:02X} unsupported"))
        }
        fn capabilities(&mut self) -> Result<String> { self.caps.clone() }
    }
}
