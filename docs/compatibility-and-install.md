# Compatibility & Installation Guide

[简体中文](兼容性与安装.md) | **English**

## Installation Steps

1. In KernelSU / ReSukiSU, disable legacy Encore, standalone `fas-rs`, Pixel Global Game Uclamp, and any other thermal overlay modules. To enable the relaxed thermal profile, make sure a mounting Metamodule (such as `meta-overlayfs` or `hybrid_mount`) is installed.
2. Flash the integrated module ZIP, choose the thermal mode at the volume-key prompt (Volume Up = Relaxed, Volume Down = Stock, 5s timeout defaults to Relaxed), and reboot.
3. Open the module WebUI, select your preferred language in the first-launch prompt, and confirm the service is running, all 7 frequency requests are `0` on the home screen, and thermal status shows **Active**.
4. Launch a registered game to verify live FPS and frequency votes, then exit and verify requests and the system frame-rate policy restore cleanly (`PGT_CHECK=pass`).

## Pixel 10 Series Compatibility

- Targets the **Pixel 10 series (Tensor G5: `policy0/2/5/7`, `34f00000.gpu0`, `200c0780.dsufreq`, `irm_gmc_freq`)** with no `mustang` model whitelist (`encore_pixel_cp41` is kept only as a legacy module ID and config directory name; Tensor G3/G4 Pixel 8/9 devices are not supported).
- Requirements are `arm64`, Android 17 / 18 (SDK 37–38), and runtime-writable CPU/GPU/DSU/IRM frequency interfaces.
- The thermal backend discovers the unique vendor Thermal JSON per build fingerprint and validates all target sensors and cooling devices. On schema mismatch or missing Metamodule, only the thermal overlay is quarantined while scheduling continues; installing a Metamodule and rebooting triggers automatic recovery.
- Hardware verified on Pixel 10 Pro XL (Android 17 & Android 18 Beta 1). Other Pixel 10 variants should verify boot logs and WebUI status after flashing.

## Cross-QPR / OTA Behavior

- Device, SDK, and frequency preflight pass: baseline scheduling continues normally.
- `libgui.so` ELF symbol resolution fails: eBPF frame probe is disabled; baseline Encore scheduling continues.
- Thermal JSON has no unique schema match or invalid frequencies: thermal overlay is quarantined without touching system files.
- Build fingerprint changes after an OTA: the integrated thermal backend automatically rebuilds its stock cache and regenerated game profile from the new vendor partition.

## Rollback

Disable the module in KernelSU / ReSukiSU and reboot. The controller restores all held frequency votes and frame-rate policy on exit, and the thermal overlay is mounted only after successful generation and verification.
