/*
 * Copyright (c) 2024 shadow3aaa@gitbub.com
 *
 * This file is part of frame-analyzer-ebpf.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */
use std::{
    collections::{HashMap, VecDeque},
    ptr,
    time::Duration,
};

use frame_analyzer_ebpf_common::FrameSignal;

use crate::uprobe::UprobeHandler;

// Track cadence per ANativeWindow*/Surface* (ctx.arg(0)) and lock onto the primary
// active surface. Mixing multiple surfaces (e.g. game SurfaceView + Android VRI UI
// overlay) double-counts FPS; ctx.arg(0) is constant per Surface (not per swapchain
// buffer), so per-surface tracking avoids both double-counting and 1/N buffer aliasing.
const MIN_FRAME_NS: u64 = 1_000_000;
const MAX_FRAME_NS: u64 = 200_000_000;
const PRIMARY_SILENCE_NS: u64 = 300_000_000;
const SURFACE_STALE_NS: u64 = 5_000_000_000;
const RATE_WINDOW_NS: u64 = 500_000_000;

#[derive(Debug, Clone, Copy)]
struct SurfaceTrack {
    last_ktime_ns: u64,
    window_start_ns: u64,
    window_frames: u32,
    last_window_frames: u32,
}

impl SurfaceTrack {
    const fn new(ktime_ns: u64) -> Self {
        Self {
            last_ktime_ns: ktime_ns,
            window_start_ns: ktime_ns,
            window_frames: 1,
            last_window_frames: 0,
        }
    }

    const fn rate(&self) -> u32 {
        if self.last_window_frames > self.window_frames {
            self.last_window_frames
        } else {
            self.window_frames
        }
    }
}

pub(crate) struct SurfaceTracker {
    surfaces: HashMap<usize, SurfaceTrack>,
    primary: Option<usize>,
    frametimes: VecDeque<Duration>,
}

impl SurfaceTracker {
    pub(crate) fn new() -> Self {
        Self {
            surfaces: HashMap::with_capacity(4),
            primary: None,
            frametimes: VecDeque::with_capacity(144),
        }
    }

    pub(crate) fn record(&mut self, surface_id: usize, ktime_ns: u64) -> Option<Duration> {
        let (delta_ns, cand_rate) = if let Some(track) = self.surfaces.get_mut(&surface_id) {
            let delta = ktime_ns.saturating_sub(track.last_ktime_ns);
            track.last_ktime_ns = ktime_ns;
            if ktime_ns.saturating_sub(track.window_start_ns) >= RATE_WINDOW_NS {
                track.last_window_frames = track.window_frames;
                track.window_frames = 1;
                track.window_start_ns = ktime_ns;
            } else {
                track.window_frames = track.window_frames.saturating_add(1);
            }
            (delta, track.rate())
        } else {
            self.surfaces.insert(surface_id, SurfaceTrack::new(ktime_ns));
            (0, 1)
        };

        match self.primary {
            None => self.primary = Some(surface_id),
            Some(cur) if cur == surface_id => {}
            Some(cur) => {
                let switch = match self.surfaces.get(&cur) {
                    None => true,
                    Some(cur_track) => {
                        let silent = ktime_ns.saturating_sub(cur_track.last_ktime_ns)
                            >= PRIMARY_SILENCE_NS;
                        let cur_rate = cur_track.rate();
                        let much_faster = cand_rate >= 8
                            && cand_rate > cur_rate.saturating_add((cur_rate / 4).max(3));
                        silent || much_faster
                    }
                };
                if switch {
                    self.primary = Some(surface_id);
                }
            }
        }

        if self.surfaces.len() > 8 {
            let primary = self.primary;
            self.surfaces.retain(|&id, t| {
                Some(id) == primary
                    || ktime_ns.saturating_sub(t.last_ktime_ns) < SURFACE_STALE_NS
            });
        }

        if self.primary == Some(surface_id) && (MIN_FRAME_NS..=MAX_FRAME_NS).contains(&delta_ns) {
            let duration = Duration::from_nanos(delta_ns);
            if self.frametimes.len() >= 144 {
                self.frametimes.pop_back();
            }
            self.frametimes.push_front(duration);
            return Some(duration);
        }
        None
    }
}

pub struct AnalyzeTarget {
    pub uprobe: UprobeHandler,
    tracker: SurfaceTracker,
}

impl AnalyzeTarget {
    pub fn new(uprobe: UprobeHandler) -> Self {
        Self {
            uprobe,
            tracker: SurfaceTracker::new(),
        }
    }

    pub fn drain(&mut self, pid: i32, out: &mut VecDeque<(i32, Duration)>) {
        while let Some(item) = self.uprobe.ring_mut().next() {
            let event = unsafe { trans(&item) };
            if let Some(duration) = self.tracker.record(event.buffer, event.ktime_ns) {
                out.push_back((pid, duration));
            }
        }
    }
}

const unsafe fn trans(buf: &[u8]) -> FrameSignal {
    unsafe { ptr::read_unaligned(buf.as_ptr().cast::<FrameSignal>()) }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dual_60fps_surfaces_do_not_double_count() {
        let mut t = SurfaceTracker::new();
        let mut emitted = Vec::new();
        let frame_ns = 16_666_667_u64;
        for i in 0..60_u64 {
            let base = i * frame_ns;
            if let Some(d) = t.record(0x1000, base) {
                emitted.push(d);
            }
            if let Some(d) = t.record(0x2000, base + 5_000_000) {
                emitted.push(d);
            }
        }
        assert_eq!(emitted.len(), 59);
        for d in emitted {
            assert_eq!(d, Duration::from_nanos(frame_ns));
        }
    }

    #[test]
    fn switches_from_idle_overlay_to_active_game_surface() {
        let mut t = SurfaceTracker::new();
        let frame_ns = 16_666_667_u64;
        // Overlay (0x2000) fires first for 3 frames then stops; game (0x1000) runs continuously.
        for i in 0..40_u64 {
            let ts = i * frame_ns;
            if i < 3 {
                let _ = t.record(0x2000, ts);
            }
            let _ = t.record(0x1000, ts + 2_000_000);
        }
        assert_eq!(t.primary, Some(0x1000));
        let d = t.record(0x1000, 40 * frame_ns + 2_000_000);
        assert_eq!(d, Some(Duration::from_nanos(frame_ns)));
    }

    #[test]
    fn promotes_higher_fps_game_surface_over_slow_ui_surface() {
        let mut t = SurfaceTracker::new();
        let mut ts = 0_u64;
        for i in 0..60_u64 {
            ts = i * 16_666_667;
            // Slow UI overlay at 15 FPS starts first.
            if i % 4 == 0 {
                let _ = t.record(0x2000, ts);
            }
            let _ = t.record(0x1000, ts + 1_000_000);
        }
        assert_eq!(t.primary, Some(0x1000));
        let d = t.record(0x1000, ts + 16_666_667 + 1_000_000);
        assert_eq!(d, Some(Duration::from_nanos(16_666_667)));
    }
}
