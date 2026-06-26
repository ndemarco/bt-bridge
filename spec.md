# bt-bridge spec

Bluetooth HID host on Pico W. Bridge Classic + BLE peripherals to USB HID on host PC. Zero external parts.

## 1. Hardware

- Pico W (RP2040) or Pico 2 W (RP2350). Same firmware, SDK handle diff.
- Onboard CYW43439 radio. Onboard BOOTSEL button. Onboard green LED.
- No extra components.

## 2. Software stack

- Raspberry Pi Pico SDK, C.
- TinyUSB for USB device side (composite).
- BTstack for Bluetooth. ENABLE_CLASSIC + ENABLE_BLE both compiled in.
- lwIP and WiFi driver disabled. Radio is BT/BLE only. Frees flash, RAM, SPI bandwidth.
- CYW43439 firmware handle Classic/BLE radio coexistence internally (TDM). BTstack run loop is event-driven, not polled — packet handlers fire on HCI events.

## 3. Dual-core split

- **core0**: BTstack run loop. Flash I/O. CDC CLI parser. LED FSM. Button FSM.
- **core1**: `tud_task()` only. Nothing else.
- Reason: flash writes on core0 disable IRQs and flush XIP cache. USB has hard 1ms SOF timing. Isolating USB to core1 keep host PC happy during bond writes / `clearall`.

## 4. Boot modes

Boot mode decided by flash config byte. No physical override at insert — BOOTSEL pressed at power-on is owned by the RP2040 ROM (routes to UF2 flashing bootloader, user firmware never runs).

```
            ┌─────────────┐
            │ Power on    │
            └──────┬──────┘
                   │
            read flash config byte
                   ├── 0x00 → RICH
                   └── 0x01 → SIMPLE
```

Toggle via CLI: `btb bootmode rich|simple`. Lockout recovery: 5 fast BOOTSEL taps post-boot wipes flash, config byte resets to 0x00 (Rich). See section 7.

### Rich (default)

USB composite, three interfaces:

- HID (one interface, two report IDs: 1=keyboard, 2=mouse)
- CDC serial (CLI)
- MSC mass storage (read-only, holds companion script)

### Simple (stealth, legacy-safe)

Two separate USB HID interfaces, both Boot subclass:

- Interface A: `bInterfaceSubClass=0x01` (Boot), `bInterfaceProtocol=0x01` (keyboard). Fixed 8-byte report `[mods, reserved, key1..key6]`. No report ID.
- Interface B: `bInterfaceSubClass=0x01` (Boot), `bInterfaceProtocol=0x02` (mouse). Fixed 3-byte report `[buttons, dx, dy]`. No report ID.

No CDC. No MSC. Responds to `Set_Protocol(Boot)` and `Set_Idle`. Target: 1996-era PC BIOS USB Legacy Support (SMM-emulated PS/2), KVM switches, industrial terminals, finicky UEFI. Report IDs are not part of HID Boot Protocol — composite-with-report-IDs (Rich layout) confuses BIOS-level drivers, so Simple uses separate boot interfaces.

## 5. Flash layout

Two areas, both at the high end of onboard flash:

- **Last sector** (`PICO_FLASH_SIZE_BYTES - 4KB`) — our own state: boot mode + slot identity table. Owned by `flash_store.c`.
- **Two sectors before that** (`-12KB..-4KB`) — BTstack's TLV flash bank for bond cryptography (Classic link keys, BLE IRK/LTK/EDIV/Rand). Two sectors give BTstack basic wear-leveling and corruption recovery (it alternates between them on write). Owned by BTstack via `pico_btstack_flash_bank`.

Total reserved = 12KB out of 2MB. The linker is told nothing about these reservations; `flash_store_init()` asserts at boot that the program binary doesn't overlap our sector.

### Our sector (4KB)

16B header + 4× 32B slots = 144B used. Rest = 0xFF.

```
┌──────────────────────────────────────────────────────────┐
│            OUR STATE (4KB sector, last in flash)         │
├────────────────────┬─────────────────────────────────────┤
│ Magic (4B)         │ 0x42544252 ("BTBR")                 │
├────────────────────┼─────────────────────────────────────┤
│ Version (1B)       │ Schema version. Currently 0x01.     │
├────────────────────┼─────────────────────────────────────┤
│ Boot mode (1B)     │ 0x00=Rich, 0x01=Simple              │
├────────────────────┼─────────────────────────────────────┤
│ Reserved (10B)     │ Padding / future config             │
├────────────────────┼─────────────────────────────────────┤
│ Slot 0 (32B)       │ active | transport | dev_type |     │
│                    │ addr_type | addr | name[20] | rsvd  │
├────────────────────┼─────────────────────────────────────┤
│ Slot 1..3 (32B)    │ "                                   │
└────────────────────┴─────────────────────────────────────┘
```

Magic mismatch on read (erased / corrupt) = caller gets defaults: boot_mode = Rich, all slots empty.

Slot fields (32B):

- `active` (1B): 0x00 empty, 0x01 in use
- `transport` (1B): 0x00 Classic, 0x01 BLE
- `dev_type` (1B): 0x01 keyboard, 0x02 mouse, 0x03 combo
- `addr_type` (1B): 0x00 public / 0x01 random (BLE only; ignored for Classic)
- `addr` (6B): BD_ADDR or BLE device address
- `name[20]` (20B): friendly name from device, null-terminated. Surfaced by `btb list`.
- `reserved` (2B): zero-padded

### BTstack TLV bank (8KB, two sectors)

Stores bonding cryptography. We never touch this directly — BTstack's `btstack_link_key_db_tlv` (Classic) and `le_device_db_tlv` (BLE) read/write through it transparently after pairing.

Indexed by Bluetooth address. To remove a bond, we tell BTstack to delete by address (`gap_delete_bonding`). Factory reset wipes both areas: erase our sector + `btstack_tlv_clear()`.

Multicore-safe writes via Pico SDK's `flash_safe_execute` — core1 (USB) is locked out during the ~50ms erase+program window. BTstack's bank uses the same primitive.

On boot: read slot table, issue directed connections only to active slots. No open inquiry / open scan.

## 6. LED rhythm (4 states)

| State | Pattern |
|-------|---------|
| Scanning / pairing open | Fast 50% duty flash |
| Connecting / handshake | "dum-dum" double pulse, pause, repeat |
| Connected idle | Solid ON |
| Data activity | Solid ON, 30ms drop to OFF per event, snap back |

## 7. Button logic (BOOTSEL, post-boot)

| Gesture | Action | Visual cue |
|---------|--------|------------|
| Single tap (< 1s) | Wake / re-poll bonded slots. Ignored if active typing. | LED blip |
| 3s hold | Open pairing window for one new device. Keep existing connections alive. | At 3s: solid → fast flash |
| 5 fast taps (within 3s window) | Factory reset. Wipe flash sector. | Each tap = LED blip. On 5th: dark 1s, then rapid strobe |

Reset state machine: every debounced press fires Wake (idempotent — just re-polls bonds). Press counter increments and resets on 3s idle. 5th press within window also fires Reset and cancels further counting. No latency added to Wake.

10s-hold gesture intentionally not used — accidental long-press too easy (object resting on device, finger held while reaching for pairing). 5 deliberate presses much harder to trigger by accident.

BOOTSEL at power-on is captured by the RP2040 ROM (UF2 flashing bootloader), not our firmware. See section 4.

## 8. CLI (CDC serial)

Companion script on MSC volume: `btb.ps1` (Windows), `btb.sh` (Linux). Uppercase keyword protocol over CDC.

| Command | Effect |
|---------|--------|
| `btb list` | Print stored peripherals as matrix |
| `btb pair [kb\|mouse]` | Open 3s pairing window via software |
| `btb remove [slot]` | Wipe one slot |
| `btb bootmode [rich\|simple]` | Rewrite flash config byte |
| `btb clearall` | Wipe full flash sector (same as 5-tap reset) |

## 9. Module layout

```
bt-bridge/
├── CMakeLists.txt
├── btstack_config.h         # ENABLE_CLASSIC + ENABLE_BLE, 4-bond sizing
├── src/
│   ├── main.c               # core0 BTstack loop + core1 tud_task
│   ├── boot_mode.c          # read flash config byte → rich|simple
│   ├── usb_descriptors.c    # two descriptor sets, chosen at init
│   ├── usb_hid_out.c        # outbound HID report assembly (report ID 1/2)
│   ├── bt_init.c            # cyw43_arch BT-only, BTstack bring-up
│   ├── bt_classic_hid.c     # L2CAP HID host (control + interrupt PSMs)
│   ├── bt_ble_hogp.c        # GATT client, HID-over-GATT
│   ├── bt_bonds.c           # bond table ↔ flash, directed reconnect
│   ├── flash_store.c        # 4KB sector read / write / erase
│   ├── cli.c                # CDC keyword parser
│   ├── msc_disk.c           # read-only FAT12 image, holds btb scripts
│   ├── led.c                # 4-state rhythm FSM, event-driven
│   └── button.c             # BOOTSEL tap / 3s / 10s, post-boot
└── companion/
    ├── btb.ps1
    └── btb.sh
```

## 10. Out of scope

- WiFi. Disabled at compile time.
- USB host mode. Device side only.
- Audio profiles (A2DP, HFP). HID only.
- More than 4 bonded peripherals.
