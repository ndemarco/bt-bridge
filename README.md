# bt-bridge

Bluetooth HID (Classic + BLE) → USB HID bridge. Raspberry Pi Pico W / Pico 2 W. Zero external parts.

Pairs real Bluetooth keyboards and mice once, then re-presents them as a plain USB keyboard/mouse on any host PC — including 1996-era BIOS USB Legacy Support, KVM switches, and finicky UEFI. See [spec.md](spec.md).

## Build

Requires Pico SDK ≥ 2.0 with BTstack support.

```bash
export PICO_SDK_PATH=/path/to/pico-sdk
mkdir build && cd build
cmake ..                 # Pico W (RP2040)
# or:
cmake -DPICO_BOARD=pico2_w ..    # Pico 2 W (RP2350)
make -j$(nproc)
```

Output: `build/bt_bridge.uf2` (CMake target uses underscore — `bt-bridge` isn't a valid CMake identifier). Hold BOOTSEL, plug into host, drop the UF2 onto the `RPI-RP2` mass-storage volume that appears.

## Status

All modules drafted. Untested (no hardware build in this session). Expect minor BTstack API friction on first compile — the hardest pieces (HID host event subtypes, HOGP service event names) vary slightly between SDK versions.

- [x] CMakeLists.txt, btstack_config.h, tusb_config.h
- [x] src/main.c — core0 BTstack + core1 USB
- [x] src/usb_descriptors.c — Rich (composite HID + CDC + MSC) + Simple (two boot HIDs)
- [x] src/flash_store.{c,h} — 4KB sector R/W/erase with magic+version header
- [x] src/bt_init.{c,h} — BTstack subsystems, TLV bond storage, HCI handler
- [x] src/bt_classic_hid.{c,h} — L2CAP HID host (PSMs 0x11/0x13)
- [x] src/bt_ble_hogp.{c,h} — GATT client, HID-over-GATT central
- [x] src/bt_bonds.{c,h} — slot identity table, reconnect-on-boot
- [x] src/usb_hid_out.{c,h} — outbound HID report assembly, Rich/Simple routing
- [x] src/led.{c,h} — 4-state rhythm FSM
- [x] src/button.{c,h} — single tap / 3s / 5-fast-tap FSM (BOOTSEL via SIO bypass)
- [x] src/cli.{c,h} — CDC keyword parser (`btb list|pair|remove|bootmode|clearall`)
- [x] src/msc_disk.c — 16KB read-only FAT12 with btb.ps1 + btb.sh
- [x] companion/btb.ps1, companion/btb.sh

## Known gaps for v1.1

- `msc_disk.c` embeds inlined copies of btb.ps1 / btb.sh. The canonical copies live in `companion/`. A build-time codegen step (cmake `file(READ ...)` + `configure_file`) should sync them so the two never drift.
- `bt_bonds_record()` is the right shape but is not yet called from the post-pairing HCI events. Wire it in after first-build debug, when the exact `HCI_SUBEVENT_*` for "bonding complete + slot data" is confirmed against the installed SDK version.
- BLE re-connection on boot uses `gap_connect`; for some peripherals you'll want auto-connect via directed advertising listen instead (`gap_auto_connection_start`).
- Caps/Num/Scroll-lock LED forwarding from host → bonded keyboard is stubbed in `tud_hid_set_report_cb`.
