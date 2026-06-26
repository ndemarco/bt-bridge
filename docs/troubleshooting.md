# Troubleshooting

## Diagnosis tools

The single most useful diagnostic is `btb debug on`. With it enabled
you'll see per-advertising-report logs, GATT discovery dumps, and CCCD
write status. Turn it back off (`btb debug off`) when done — the logs
are noisy.

## Symptoms and fixes

### Bridge doesn't enumerate as USB

- Verify the firmware actually flashed: hold BOOTSEL while plugging in;
  the `RPI-RP2` drive should appear (boot ROM mode). Drop the .uf2 again.
- Check the Pico's onboard LED — solid green means flash succeeded but
  early init failed. Cyclic flicker means a reset loop. Either way: the
  firmware is corrupted, re-flash.

### Keyboard pairs but no keys reach the host

1. Check `btb list` — is the slot `active=1`?
2. Check the bridge LED — solid on means the bridge thinks it's connected.
3. With debug on, watch for `[INFO] [BLE] adv ...` lines from the
   keyboard's address. If those flow but no input reports appear, the
   keyboard is connected but Protocol Mode wasn't set to Boot — see the
   "report mode mismatch" section below.
4. Easy-Switch slot: confirm the keyboard's slot LED matches the one you
   paired. If you paired on slot 2 but the kb is now on slot 1, no input
   flows.

### Keyboard won't pair

Almost always a peripheral-side issue:

- The peripheral's slot is bonded to a different host. **Long-press the
  slot button for 5+ seconds** until rapid flash — that fresh-pair
  gesture also clears the slot's prior bond.
- Battery low — many BLE peripherals stop advertising at low battery.
- Use a phone Bluetooth scanner app (nRF Connect, BLE Scanner) to verify
  the peripheral is actually broadcasting. If the phone doesn't see it,
  the bridge can't either.

### Report mode mismatch (keyboard connects but is silent)

Some HID-over-GATT peripherals expose only Report-mode input reports with
a custom Report Map, not the standard Boot Keyboard Input Report. When
forced to Boot mode the peripheral sends nothing.

If you suspect this:

1. `btb debug on`
2. Re-pair the peripheral.
3. Look for the "HOGP: char vh=... uuid=..." lines during discovery.
4. If you see UUID `0x2A22` (Boot Keyboard Input Report) listed, Boot
   mode should work.
5. If you see only UUID `0x2A4D` (Report) entries, the peripheral may not
   support Boot mode at all. Open an issue with the discovery dump.

### USB drive shows but vanishes after a few seconds

Was a known issue in early builds caused by a BOOTSEL polling race with
core1 USB execution. If you see this with current firmware, it's a
regression — file a bug with steps to reproduce. As a workaround,
unplug + replug while NOT holding BOOTSEL.

### Pairing succeeds, then disconnects with reason `0x13`

Reason `0x13` = "Remote User Terminated Connection." The peripheral
kicked us. Almost always means our pair handshake completed before
encryption was established (Logitech MX Keys class enforce this).

Current firmware delays GATT operations until after `ENCRYPTION_CHANGE`
fires, which fixes this. If you still see `0x13`, check that the
firmware is current.

### Web UI shows "Connect failed" or doesn't list a COM port

- WebSerial requires a Chromium-based browser. Firefox and Safari don't
  expose the API. Use Chrome, Edge, Brave, or Opera.
- For `file://` access, some Chromium versions require enabling
  `chrome://flags/#enable-experimental-web-platform-features`.
- The CDC port must be a COM / `/dev/ttyACM` device. If the OS hasn't
  enumerated it yet (sometimes takes 1-2 seconds after plug), wait and
  click Connect again.

### Logs spam the CDC stream

Either:
- `btb debug off` — turns off verbose discovery output. The default-off
  state is quiet.
- Active scan + neighboring devices broadcasting. Without `debug on`
  these aren't logged at all.
- If a bonded peripheral is rapidly disconnecting / reconnecting, you'll
  see frequent `[INFO] [BLE] Disconnected reason 0x...` lines. The
  3-second reconnect debounce keeps it from being a tight loop, but
  battery or range issues will produce a few lines per cycle.

## Filing a bug

Useful info to include:

- Output of `btb debug on; btb pair` (a fresh pair attempt with debug on)
- Output of `btb list`
- Peripheral make / model
- Host OS + version
- Bridge LED state during the failure
- Firmware version (the build timestamp in the `bt_bridge.uf2` filename
  if your CI tags it)
