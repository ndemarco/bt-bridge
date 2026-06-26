# Boot modes

bt-bridge boots in one of two modes. The mode is stored in flash and
selected on power-up.

## Rich mode (default)

USB composite device with three interfaces:

| Interface | Purpose |
|-----------|---------|
| HID (one composite, two report IDs) | Outbound keyboard + mouse to the host |
| CDC (serial) | This management console |
| MSC (mass storage) | The `BT-BRIDGE` drive with companion files |

Modern operating systems (Windows, Linux, macOS, FreeBSD) handle this
without driver installs. This is the everyday mode.

## Simple mode

USB device with two HID interfaces only:

| Interface | Subclass | Protocol | Report layout |
|-----------|----------|----------|---------------|
| Boot keyboard | 0x01 (Boot) | 0x01 (Keyboard) | Standard 8-byte `[mod, reserved, k1..k6]` |
| Boot mouse | 0x01 (Boot) | 0x02 (Mouse) | Standard 3-byte `[buttons, dx, dy]` |

No CDC. No MSC. Pure Boot Protocol HID — designed for hosts with limited
USB stacks:

- 1996-era PC BIOSes (USB Legacy Support via SMM-emulated PS/2)
- UEFI setup screens
- KVM switches
- Industrial terminals
- Hostile motherboards that refuse anything but boot HID

The `Set_Protocol(Boot)` and `Set_Idle` USB requests are handled. No
report IDs are emitted — pure standard layouts.

## Switching modes

From the CDC console (Rich mode):

```
btb bootmode simple
btb bootmode rich
```

Either command writes the choice to flash. Reboot to apply.

## Lockout recovery

If you switch to Simple mode and lose access to the CDC console, the
recovery path is:

1. **5 fast taps on the BOOTSEL button** post-boot. The bridge debounces
   taps and on the 5th within a 3-second window wipes flash and reverts
   to Rich.

The flash wipe also clears all bonds — a true factory reset.

## Workflow for BIOS / KVM targets

The intended workflow for a BIOS-only target machine:

1. **On any normal PC** (Rich mode): pair your peripheral. Receive random
   passkey on the CDC console.
2. (Optional) `btb passkey set NNNNNN` to choose a memorable fixed code
   for any later Simple-mode re-pair situations.
3. `btb bootmode simple`, then power-cycle.
4. Move the bridge to the target BIOS machine. Bonded peripheral
   auto-reconnects. BIOS sees a standard boot-protocol HID kb / mouse.

See [bios-setup.md](bios-setup.md) for the detailed walkthrough.
