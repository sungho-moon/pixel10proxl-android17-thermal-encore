pub mod scheduler;
pub mod config {
    use std::collections::HashMap;
    #[derive(Debug, Clone)]
    pub enum TargetFps { Value(u32), Array(Vec<u32>) }
    pub enum MarginFps { BaseOnly(f64), Advanced { base: f64, overrides: HashMap<String, f64> } }
    pub struct ModeConfig { pub margin_fps: MarginFps }
    pub struct Config { mode: ModeConfig }
    #[derive(Clone, Copy)]
    pub enum Mode { Balance }
    impl Config {
        pub fn new() -> Self { Self::with_margin(1.0) }
        pub fn with_margin(margin: f64) -> Self {
            let clean = if !margin.is_finite() || margin <= 0.0 { 0.0_f64 } else { margin.min(5.0) };
            Self { mode: ModeConfig { margin_fps: MarginFps::BaseOnly(clean) } }
        }
        pub fn mode_config(&mut self, _: Mode) -> &ModeConfig { &self.mode }
    }
}
pub mod prelude { pub use super::config::{Config, Mode}; }
