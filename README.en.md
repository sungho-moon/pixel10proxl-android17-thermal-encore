# Pixel Tensor Android 17 / 18 Game Scheduler & Auto Thermal

[简体中文](README.md) | **English**

An integrated KernelSU module for the **Pixel 10 series (Tensor G5)** running Android 17 (SDK 37) and Android 18 (SDK 38), combining Encore game scheduling, upstream `fas-rs` eBPF frame-aware feedback, critical-thread `uclamp` escort, and schema-verified automatic thermal tuning.

- **Latest Release**: [v0.9.0](https://github.com/sungho-moon/pixel10proxl-android17-thermal-encore/releases/tag/v0.9.0) (Stable)
- **Verified Hardware**: Pixel 10 Pro XL (Android 17 SDK 37 & Android 18 Beta 1 DP21)

## Key Features

- **Native Four-Domain Voting (`Encore`)**: Controls CPU (4 clusters), GPU, DSU, and IRM minimum frequency floors exclusively through Tensor's native `vote_manager/debug_min_freq` interface—with crash-safe journaling, external-writer YIELD protection, full exit restoration, and temporary game default frame-rate unlock.
- **eBPF Frame-Aware Feedback (`fas-rs` v4.9.1 + `frame-analyzer`)**: Dynamically resolves `Surface::hook_queueBuffer` from the live `/system/lib64/libgui.so` ELF symbol table (with a pure-Rust ELF64 `.dynsym` fallback; verified on Android 17 `0x106ce0` and Android 18 Beta 1 `0x16fe10`). Uses persistent `RingBuf`/`epoll` with zero per-frame `mmap` churn and ARM64 per-`ANativeWindow*` primary-surface tracking (eliminating multi-surface FPS double-counting), plus event-driven `poll()` wakeup, 30ms immediate jank flush, target FPS hysteresis, and a 3-second floating-window grace period.
- **Lightweight Critical-Thread Escort (`ThreadEscort`)**: Uses `SYS_sched_setattr` with `SCHED_FLAG_RESET_ON_FORK` to apply non-colliding sentinel `uclamp.min` floors (`257/385/513`, avoiding ADPF/PowerHAL `256/384/512`) only to the top 3 hottest `SCHED_NORMAL` threads of the foreground game, touches zero frequency nodes, and restores 100% on exit.
- **Independent GPU Load Awareness & Steady-State Soft Cap (`SoftUclampCap`)**: Reads live GPU `cur_freq` to scale GPU headroom independently from CPU-only spikes; gently caps `top-app/cpu.uclamp.max = 85` (with crash-safe journal recovery) when FPS stays locked above 37°C, releasing immediately on any frame boost or external writer.
- **Fail-Closed Automatic Thermal & Metamodule Self-Recovery**: Discovers and validates the unique `thermal_info_config*.json` per build fingerprint (preserving stock `PollingDelay=300s` for zero idle wakeups, validating threshold monotonicity, and keeping 52°C CPU/GPU & `EXTREME` emergency caps 100% stock); auto-configures Hybrid Mount to `magic` mode when no kernel VFS provider is loaded, and automatically lifts `no_metamodule` quarantine on the next reboot once a KernelSU Metamodule is installed.
- **Full-Featured WebUI (First-Launch Language Picker)**: Prompts for Chinese / English / other languages on first open; displays live FPS, frequency votes, thermal status, and recent match telemetry in ReSukiSU / KernelSU; supports one-tap thermal profile switching (`Relaxed` / `Stock`), per-game `fas-rs` mode (`Powersave` / `Balanced` / `Performance`), custom Auto FPS candidate editing, thread escort & soft cap toggles, and one-tap diagnostic log export.
- **Zero-Overhead Daily Standby**: Skips `dumpsys activity` while screen-off, zeroes all 7 frequency votes and unloads eBPF outside games, debounces `/data/app` APK install events, logs match summaries to `match-history.jsonl`, and rotates logs automatically.

## Current Release (`v0.9.0`)

- **Android 17 / 18 (SDK 37 & 38) support**: Installer, thermal verification, and native controller all accept SDK 37/38.
- **Sub-frame jank response (~15ms)**: `pixel-fas-rs-bridge` flushes immediately on `janked == true` (≥ 30ms spacing) while `pixel-control` blocks on `poll(pipefd)`.
- **Hot-path I/O cleanup**: Caches `gamelist.json` by `mtime` and sysfs OPP tables in memory, removes redundant `fsync()` on ephemeral status files, parses battery saver directly from `dumpsys power`, and tightens charging thermal cutoff to 43.5°C.
- **Thermal polling balance**: Leaves stock idle `PollingDelay` (`300s`) intact for zero standby wakeup overhead, tuning only active `PassiveDelay` to `5s` on `VIRTUAL-SKIN-SOC` and `VIRTUAL-SKIN-SOC-EXTREME`.

Download prebuilt module ZIPs from [GitHub Releases](https://github.com/sungho-moon/pixel10proxl-android17-thermal-encore/releases). Source code lives in `src/`; release pages attach only the flashable module ZIP.

## Compatibility

This module targets the **Pixel 10 series (Tensor G5: `policy0/2/5/7`, `34f00000.gpu0`, `200c0780.dsufreq`, `irm_gmc_freq`)** with no Pixel 10 Pro XL model/codename whitelist (`encore_pixel_cp41` is retained solely for upgrade compatibility; Tensor G3/G4 Pixel 8/9 devices are not supported). Runtime preflight checks:

1. Android SDK is `37` or `38` (Android 17 / Android 18);
2. `arm64` architecture with writable CPU/GPU/DSU/IRM `vote_manager/debug_min_freq` interfaces;
3. Thermal JSON passes local RapidJSON schema validation.

If `libgui.so` symbol resolution fails, only the eBPF frame probe is disabled while baseline Encore scheduling continues. If thermal schema validation or mounting fails, only the thermal overlay is quarantined (fail-closed) without blocking scheduling.

## Repository Layout

- `src/encore-fas/`: Main C++ controller, Vue + Vite WebUI, KernelSU module scripts, and packaging/tests.
- `src/fas-rs-bridge/`: Rust eBPF frame-capture bridge built on pinned upstream `fas-rs` v4.9.1 and `frame-analyzer`.
- `src/thermal-auto/`: RapidJSON thermal profile generator and standalone thermal module files.
- `docs/`: Compatibility, installation, and rollback guides ([English](docs/compatibility-and-install.md) / [简体中文](docs/兼容性与安装.md)).

## Before Installing

- Disable any other module that writes `debug_min_freq`, `uclamp`, or vendor Thermal JSON overlays before flashing.
- **KernelSU / ReSukiSU Metamodule**: Modern KernelSU requires a mounting metamodule (such as `meta-overlayfs` or `hybrid_mount`) to mount the relaxed thermal JSON into `/vendor/etc/`. Without one, scheduling and eBPF feedback still work while thermal overlay safely quarantines; once you install a metamodule and reboot, thermal auto-recovers.
- Full installation and rollback steps: [Compatibility & Installation Guide](docs/compatibility-and-install.md).

## License

Upstream Encore and `fas-rs` components retain their respective original licenses; Pixel Tensor adaptations are local project modifications.
