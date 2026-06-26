# Getting started

## What you need

- A Raspberry Pi Pico W or Pico 2 W (RP2040 / RP2350 with onboard CYW43439 radio)
- A Bluetooth peripheral — keyboard or mouse, Classic or BLE
- A USB host (PC, BIOS machine, KVM, etc.)
- Optionally: a Chromium-based browser for the WebSerial UI

## 1. Flash the firmware

1. Hold the BOOTSEL button on the Pico while plugging it into a PC. A drive
   named `RPI-RP2` appears.
2. Drag the `bt_bridge.uf2` file onto that drive.
3. The Pico reboots into the new firmware. The `RPI-RP2` drive disappears
   and is replaced by a `BT-BRIDGE` drive in Rich mode (the default).

## 2. First pair

Because no peripheral is bonded yet, the bridge automatically opens a
pairing window on boot — no need to issue a command.

1. Put your peripheral in Bluetooth pairing mode. For Logitech Easy-Switch
   keyboards: long-press the slot button (1 / 2 / 3) for 3–5 seconds until
   the slot LED flashes rapidly.
2. The bridge LED switches from fast-blink (scanning) to "dum-dum" pulse
   (connecting) to solid on (connected).
3. For BLE keyboards that enforce Passkey Entry: a 6-digit code will be
   displayed via the CDC console or the Web UI. Type those digits on the
   keyboard and press Enter.

## 3. Using the bridge day-to-day

Once bonded the peripheral auto-reconnects whenever it's in range and the
bridge is powered. Type / move / click as usual — the bridge re-emits the
HID reports over USB to the host.

## 4. Interacting with the bridge

Three options for management commands (list bonds, add another peripheral,
factory reset, etc.):

### Web UI (recommended, cross-platform)

Open the `BT-BRIDGE` mass storage drive in your file manager and
double-click `BTB.HTM`. A Chromium-based browser (Chrome, Edge, Brave,
Opera) opens with a graphical UI. Click "Connect to bt-bridge", pick the
serial port, and the UI takes over.

### PowerShell (Windows)

```powershell
.\BTB.PS1 list
.\BTB.PS1 pair
.\BTB.PS1 remove 0
```

### Bash (Linux / macOS / FreeBSD)

```bash
./btb.sh list
./btb.sh pair
./btb.sh remove 0
```

### Serial terminal (any OS)

Open the bridge's CDC serial port at 115200 baud (PuTTY, screen, TeraTerm,
etc.). You'll see a banner and prompt. Type `?` for a cheat sheet or
`btb help` for full documentation.

## 5. Next steps

- [cli.md](cli.md) — every command in detail
- [boot-modes.md](boot-modes.md) — switch to Simple mode for BIOS / KVM use
- [bios-setup.md](bios-setup.md) — using the bridge with a target legacy machine
