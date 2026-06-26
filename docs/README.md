# bt-bridge documentation

bt-bridge is a Raspberry Pi Pico W firmware that bridges Bluetooth HID
peripherals (keyboards and mice, Classic + BLE) to a USB HID host. The host
sees a plain USB keyboard / mouse — no drivers, no setup. Works on
modern operating systems, BIOS / UEFI setup screens, KVM switches, and
legacy hosts including 1996-era PCs.

## Contents

- [getting-started.md](getting-started.md) — install firmware, first pair
- [cli.md](cli.md) — CDC console command reference
- [pairing.md](pairing.md) — how Classic vs BLE pairing works, passkey paths
- [boot-modes.md](boot-modes.md) — Rich vs Simple USB descriptor sets
- [bios-setup.md](bios-setup.md) — using the bridge with a target BIOS / UEFI machine
- [troubleshooting.md](troubleshooting.md) — common issues and how to diagnose
- [protocol.md](protocol.md) — full CDC line protocol for tooling authors

## Top-level project layout

- `src/` — firmware C sources
- `include/` — shared headers (TinyUSB config, etc.)
- `companion/` — host-side companion scripts (PowerShell / Bash) shipped on the bridge's MSC drive
- `spec.md` — design / engineering spec
- `docs/` — user-facing documentation (this folder)
