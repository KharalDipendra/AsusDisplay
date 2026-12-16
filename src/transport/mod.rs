//! Layer 1: hardware & network transports (DDC/CI Linux i2c-dev & Windows dxva2, USB HID, HTTP).

pub mod ddc_linux;
#[cfg(windows)] pub mod ddc_windows;
pub mod hid;
pub mod http;

use crate::protocol::edid::Edid;
use crate::protocol::{Result, Vcp};

pub trait Ddc: Send {
    fn get(&mut self, code: u8) -> Result<Vcp>;
    fn set(&mut self, code: u8, value: u16) -> Result<()>;
    fn capabilities(&mut self) -> Result<String>;
}

#[derive(Debug, Clone)]
pub struct Options {
    pub bus: Option<u32>,
    pub sleep_multiplier: f64,
    pub no_cache: bool,
    pub verbose: bool,
}

impl Default for Options {
    fn default() -> Self { Self { bus: None, sleep_multiplier: 1.0, no_cache: false, verbose: false } }
}

pub struct DiscoveredDisplay {
    pub ddc: Box<dyn Ddc>,
    pub id: String,
    pub connector: Option<String>,
    pub edid: Option<Edid>,
    pub os_name: Option<String>,
}

pub fn enumerate_displays(options: &Options) -> Vec<DiscoveredDisplay> {
    #[cfg(target_os = "linux")] { ddc_linux::enumerate(options) }
    #[cfg(windows)] { ddc_windows::enumerate(options) }
}

pub fn discovery_hint() -> Option<String> {
    #[cfg(target_os = "linux")] { ddc_linux::discovery_hint() }
    #[cfg(windows)] { None }
}
