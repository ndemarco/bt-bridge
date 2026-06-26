# Pairing

bt-bridge supports both Bluetooth Classic and Bluetooth Low Energy
peripherals simultaneously. They use different protocols and slightly
different pair flows.

## Pair flow at a glance

```
        ┌───────────────────────────┐
        │ User issues `btb pair`    │
        │ or auto-pair on boot      │
        └─────────────┬─────────────┘
                      │
        ┌─────────────┴─────────────┐
        │  Bridge opens windows:    │
        │   - Classic discoverable  │
        │     + inquiry             │
        │   - BLE active scan       │
        └─────────────┬─────────────┘
                      │
        ┌─────────────┴─────────────┐
        │ User puts peripheral in   │
        │ pair mode (long-press)    │
        └─────────────┬─────────────┘
                      │
            ┌─────────┴─────────┐
            ▼                   ▼
       Classic path         BLE path
       (SSP)                (SMP)
            │                   │
            ▼                   ▼
       Just Works          Passkey Entry
       (no input)          (display 6 digits,
                            type on kb)
            │                   │
            ▼                   ▼
       Link key derived    LTK + IRK derived
            │                   │
            ▼                   ▼
       Stored in TLV       Stored in TLV
            │                   │
            └─────────┬─────────┘
                      ▼
            Slot identity recorded
            in flash (transport,
            address, name)
                      │
                      ▼
              Reports flow
              → USB HID
```

## Bluetooth Classic (Bluetooth 2.1+)

Older keyboards and most boot-keyboard-capable devices use Bluetooth
Classic. Pairing uses **Secure Simple Pairing (SSP)**.

Our IO capability: `DISPLAY_ONLY` in Rich mode.

| Peripheral declares | SSP association model used |
|---------------------|----------------------------|
| `NoInputNoOutput` (typical mouse) | Just Works |
| `KeyboardOnly` (typical keyboard) | Passkey Entry |

Just Works = no user interaction. Passkey Entry would display a 6-digit
code on our side; we don't currently display this for Classic SSP (the
BTstack API doesn't expose a deterministic passkey for Classic), so most
modern Classic keyboards either Just-Works pair or use a chip-generated
number we can't override.

In practice: Classic keyboards mostly Just-Works pair. If yours requires
a code, see the workaround in [bios-setup.md](bios-setup.md).

## Bluetooth Low Energy (BLE 4.2 LE Secure Connections)

Modern Bluetooth keyboards and mice (Logitech MX series, Microsoft Designer,
Apple Magic, etc.) use BLE with the HID-over-GATT Profile (HOGP).

Our IO capability: `DISPLAY_ONLY` in both modes.

| Peripheral declares | SMP association model used |
|---------------------|----------------------------|
| `NoInputNoOutput` (typical mouse) | Just Works |
| `KeyboardOnly` (typical keyboard) | Passkey Entry |

For keyboards: a 6-digit code is displayed on the bridge side; the user
types it on the keyboard and presses Enter.

### Where the passkey appears

- **Rich mode**: random 6-digit code printed via the CDC stream and shown
  in the Web UI in a big yellow box.
- **Simple mode**: fixed passkey stored in flash (default `112233`,
  settable with `btb passkey set NNNNNN` from Rich mode beforehand).

## Bond persistence

After successful pairing the bridge stores two things:

1. **Cryptographic material** — link key (Classic) or LTK+IRK (BLE) —
   in BTstack's TLV flash bank (two flash sectors).
2. **Slot identity** — address, transport, device type, friendly name —
   in our own 4 KB flash sector (slot 0..3).

On reboot the bridge tries to reconnect each active slot. On a peripheral
sleep / wake the bridge auto-reconnects with a 3-second debounce.

To forget a peripheral, use `btb remove <slot>` (or the Web UI remove
button). To forget all, use `btb clearall`.

## Common gotchas

### "My keyboard won't pair"

Most often: the keyboard's slot is bonded to another host. Force-fresh-pair
by long-pressing the slot button **5+ seconds** until the LED enters fast
flash. A short press just tries to reconnect to the last host.

### "Passkey doesn't appear"

The peripheral hasn't reached the Passkey Entry phase yet. Either:
- The peripheral is using Just Works (no passkey needed; pair completes
  silently)
- Pairing failed before the passkey step — check the `[ERR]` lines

### "It bonds but no keys reach the host"

The bridge forces Boot Protocol Mode on BLE peripherals (writes
`HID_PROTOCOL_MODE_BOOT = 0x00` to the HID Service's Protocol Mode
characteristic). If the peripheral has only a Report-mode Input
characteristic with no Boot Keyboard Input Report counterpart, this
fallback won't catch keystrokes. Rare — most modern keyboards support both.
