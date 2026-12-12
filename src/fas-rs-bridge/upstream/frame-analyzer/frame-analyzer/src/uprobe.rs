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
use std::os::unix::io::{AsRawFd, RawFd};

use aya::{
    Ebpf,
    maps::{MapData, RingBuf},
    programs::UProbe,
};

use crate::{ebpf::load_bpf, error::Result};

const LIBGUI_PATH: &str = "/system/lib64/libgui.so";

fn find_libgui_queuebuffer_symbol(path: &str) -> Option<String> {
    let data = std::fs::read(path).ok()?;
    if data.len() < 64 || &data[0..4] != b"\x7fELF" || data[4] != 2 || data[5] != 1 {
        return None;
    }
    let u16_at = |o: usize| -> Option<u16> { Some(u16::from_le_bytes(data.get(o..o + 2)?.try_into().ok()?)) };
    let u32_at = |o: usize| -> Option<u32> { Some(u32::from_le_bytes(data.get(o..o + 4)?.try_into().ok()?)) };
    let u64_at = |o: usize| -> Option<u64> { Some(u64::from_le_bytes(data.get(o..o + 8)?.try_into().ok()?)) };

    let shoff = usize::try_from(u64_at(40)?).ok()?;
    let shentsize = usize::from(u16_at(58)?);
    let shnum = usize::from(u16_at(60)?);
    if shentsize < 64 || shoff.checked_add(shentsize.checked_mul(shnum)?)? > data.len() {
        return None;
    }

    let mut fallback: Option<String> = None;
    for i in 0..shnum {
        let sh = shoff + i * shentsize;
        if u32_at(sh + 4)? != 11 {
            continue; // SHT_DYNSYM
        }
        let sym_off = usize::try_from(u64_at(sh + 24)?).ok()?;
        let sym_size = usize::try_from(u64_at(sh + 32)?).ok()?;
        let str_idx = usize::try_from(u32_at(sh + 40)?).ok()?;
        let entsize = usize::try_from(u64_at(sh + 56)?).ok()?;
        if entsize < 24 || str_idx >= shnum {
            continue;
        }
        let str_sh = shoff + str_idx * shentsize;
        let str_off = usize::try_from(u64_at(str_sh + 24)?).ok()?;
        let str_size = usize::try_from(u64_at(str_sh + 32)?).ok()?;
        let dynstr = data.get(str_off..str_off.checked_add(str_size)?)?;
        let dynsym = data.get(sym_off..sym_off.checked_add(sym_size)?)?;

        for chunk in dynsym.chunks_exact(entsize) {
            let name_off = usize::try_from(u32::from_le_bytes(chunk[0..4].try_into().ok()?)).ok()?;
            let shndx = u16::from_le_bytes(chunk[6..8].try_into().ok()?);
            let value = u64::from_le_bytes(chunk[8..16].try_into().ok()?);
            if shndx == 0 || value == 0 || name_off >= dynstr.len() {
                continue;
            }
            let tail = &dynstr[name_off..];
            let end = tail.iter().position(|&b| b == 0)?;
            let Ok(name) = std::str::from_utf8(&tail[..end]) else {
                continue;
            };
            if !name.contains("android7Surface") {
                continue;
            }
            if name.contains("hook_queueBuffer") {
                return Some(name.to_owned());
            }
            if name.contains("11queueBuffer") && fallback.is_none() {
                fallback = Some(name.to_owned());
            }
        }
    }
    fallback
}

pub struct UprobeHandler {
    ring: RingBuf<MapData>,
    bpf: Ebpf,
}

impl Drop for UprobeHandler {
    fn drop(&mut self) {
        if let Ok(program) = self.get_program() {
            let _ = program.unload();
        }
    }
}

impl UprobeHandler {
    pub fn attach_app(pid: i32) -> Result<Self> {
        let mut bpf = load_bpf()?;

        let program: &mut UProbe = bpf.program_mut("frame_analyzer_ebpf").unwrap().try_into()?;
        program.load()?;
        program
            .attach(
                Some("_ZN7android7Surface11queueBufferEP19ANativeWindowBufferi"),
                0,
                LIBGUI_PATH,
                Some(pid),
            )
            .or_else(|_e1| {
                program.attach(
                    Some("_ZN7android7Surface11queueBufferEP19ANativeWindowBufferiPNS_24SurfaceQueueBufferOutputE"),
                    0,
                    LIBGUI_PATH,
                    Some(pid),
                )
            })
            .or_else(|_legacy_error| {
                // Android 17/18 routes ANativeWindow submissions through hook_queueBuffer.
                program.attach(
                    Some("_ZN7android7Surface16hook_queueBufferEP13ANativeWindowP19ANativeWindowBufferi"),
                    0,
                    LIBGUI_PATH,
                    Some(pid),
                )
            })
            .or_else(|err| {
                // Dynamic ELF .dynsym fallback if future Android releases change signature mangling.
                if let Some(sym) = find_libgui_queuebuffer_symbol(LIBGUI_PATH) {
                    program.attach(Some(sym.as_str()), 0, LIBGUI_PATH, Some(pid))
                } else {
                    Err(err)
                }
            })?;

        let ring: RingBuf<MapData> = RingBuf::try_from(bpf.take_map("RING_BUF").unwrap())?;
        Ok(Self { ring, bpf })
    }

    pub fn ring_mut(&mut self) -> &mut RingBuf<MapData> {
        &mut self.ring
    }

    pub fn ring_fd(&self) -> RawFd {
        self.ring.as_raw_fd()
    }

    fn get_program(&mut self) -> Result<&mut UProbe> {
        let program: &mut UProbe = self
            .bpf
            .program_mut("frame_analyzer_ebpf")
            .unwrap()
            .try_into()?;
        Ok(program)
    }
}
