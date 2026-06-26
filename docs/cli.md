# CLI command reference

All commands are issued over the CDC serial port (115200 8N1) when the
bridge is in Rich mode. Identical commands are exposed through the
WebSerial Web UI (`BTB.HTM`) and the companion scripts (`BTB.PS1` /
`BTB.SH`).

## Output conventions

Every line follows one of these forms:

| Prefix | Meaning |
|--------|---------|
| `OK <message>` | Command succeeded |
| `ERR <message>` | Command failed |
| `[INFO] [CAT] <message>` | Asynchronous state change |
| `[OK] [CAT] <message>` | Successful state transition |
| `[ERR] [CAT] <message>` | Error event |
| `[WARN] [CAT] <message>` | Non-fatal warning |
| `[PASSKEY] [CAT] NNNNNN` | 6-digit pairing passkey to type on the peripheral |
| `[DBG] [CAT] <message>` | Diagnostic (only when `btb debug on`) |

`CAT` is one of `BLE`, `CLASSIC`, `BOND`, `USB`, `BOOT`, `CLI`.

## Commands

### `btb list`

Print the bonded peripheral table — 4 slots maximum.

```
slot active transport dev  addr               name
0    1      BLE      kb    e6:0b:31:a6:85:d9  ble-hogp
1    1      Classic  kb    f4:73:35:08:12:ea  classic-hid
2    0      Classic  ?     00:00:00:00:00:00
3    0      Classic  ?     00:00:00:00:00:00
```

Empty slots show all zeros and `active=0`.

### `btb pair`

Open a 30-second pairing window for both transports simultaneously
(Classic discoverable + inquiry; BLE active scan).

The window closes automatically on either:
- Successful bond of one peripheral, or
- 30-second timeout

Put your peripheral in pair mode within the window. For Logitech Easy-Switch
peripherals: long-press the slot button until the slot LED flashes rapidly.

**Note:** If no bonds exist at boot, the bridge opens an indefinite pair
window automatically. You don't need `btb pair` for the first peripheral.

### `btb remove <slot>`

Wipe the bond at slot `<slot>` (0..3). Drops any active connection to that
peer, erases our slot entry, and tells BTstack to forget the link key.

The peripheral itself still has the bridge stored. To re-pair, factory-reset
the peripheral's slot first.

### `btb bootmode <rich|simple>`

Change which USB descriptor set the bridge presents on next power-up.
Persisted in flash. Reboot to apply.

- `rich` — HID (composite) + CDC (this console) + MSC (the `BT-BRIDGE` drive)
- `simple` — Two boot-protocol HID interfaces only (keyboard + mouse).
  Compatible with strict-USB-Legacy hosts: 1996-era BIOSes, UEFI setup,
  KVM switches.

Lockout recovery from Simple (no CDC): 5 fast taps on the BOOTSEL button
post-boot wipes flash and returns to Rich.

### `btb passkey [set <NNNNNN>|reset]`

Manage the fixed passkey used during BLE pairing in Simple mode.

- `btb passkey` — show current value
- `btb passkey set NNNNNN` — set new value, 0..999999
- `btb passkey reset` — return to default 112233

In **Rich** mode the passkey is randomly generated per pair and displayed
via this CDC stream; the stored value is ignored.

In **Simple** mode there's no display surface, so the stored fixed value is
shown to the peripheral instead.

**Pre-pairing tip:** pair in Rich mode (random passkey) once, then switch
to Simple mode for the BIOS target. The bond survives the mode switch — no
re-pair needed at the BIOS machine.

### `btb debug [on|off]`

Toggle verbose diagnostic logs. Default off. With `on`:

- Per-advertising-report logs during pair scan (deduped by address + 8 dBm RSSI delta)
- GATT service / characteristic discovery dumps
- CCCD writes per input characteristic
- HID report kind detection

Useful when a peripheral won't pair and you want to see what's happening
at the radio level.

### `btb clearall`

Factory reset. Wipes:

- Our flash slot table (4 slots, magic header, passkey, mode)
- BTstack's TLV bond storage (Classic link keys, BLE LTK / IRK)

Active connections drop. Boot mode resets to Rich. Passkey resets to 112233.

After `clearall`, the bridge enters auto-pair mode — the next HID
peripheral that advertises is paired automatically.

### `btb help [<command>]`

- No argument: prints the full manpage-style help (every command, plus
  files / boot modes / factory-reset procedures).
- With argument: prints just that command's detailed section.

Bare `?` and bare `btb` (no command) print a short cheat-sheet of
one-line descriptions.

## Short cheat-sheet

The shortest invocation that prints the command list — no `btb` prefix:

```
?
```
