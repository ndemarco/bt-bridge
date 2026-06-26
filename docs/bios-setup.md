# Using the bridge with a BIOS / UEFI / KVM target

The primary use case: configure a target machine via Bluetooth keyboard
even when its USB stack only supports the boot HID protocol — old BIOSes,
UEFI setup, KVM switches, embedded terminals.

## Workflow

### Step 1 — Pair on a normal PC

Plug the bridge into any modern PC. The bridge boots in Rich mode by
default. Pair your keyboard normally (see [pairing.md](pairing.md)).

Verify the pair worked: in the Web UI or `btb list`, the keyboard should
appear in a slot with `active=1`.

### Step 2 — (Optional) Set a memorable fixed passkey

If you anticipate needing to re-pair while connected to the BIOS target,
set a known passkey now while the CDC console is still available:

```
btb passkey set 654321
```

Default is `112233` if you skip this step.

### Step 3 — Switch to Simple mode

```
btb bootmode simple
```

Power-cycle the bridge.

### Step 4 — Move to the target

Plug the bridge into the BIOS target's USB port. Wait ~3 seconds for the
bonded peripheral to auto-reconnect. The bridge LED goes solid when
connected.

Now type / move as usual. The BIOS sees a standard boot keyboard / mouse.

## When the workflow doesn't apply

### Pairing fresh on the target (no normal PC available)

Possible but more awkward. The bridge has no display surface in Simple
mode, so:

1. Put the peripheral in pair mode.
2. The bridge accepts the pair using the stored fixed passkey (default
   `112233`).
3. Type that 6-digit code on the keyboard.

This requires the user to know the fixed passkey in advance. Set it on a
prior PC if you can.

## Coming back

To return to Rich mode for management:

- From the BIOS target: 5 fast taps on the BOOTSEL button → full factory
  reset, mode resets to Rich.
- Or unplug, plug into a normal PC, but the bridge is still in Simple
  mode. The 5-tap reset is the only Simple-mode escape hatch.

## Limitations

- **No mouse acceleration** — boot protocol mouse is raw delta only.
- **No media keys / consumer control** — boot protocol doesn't carry them.
  The BIOS wouldn't understand them anyway.
- **One bonded peripheral per type, effectively** — you can have multiple
  bonded slots, but the BIOS only enumerates one keyboard + one mouse at
  a time. The first responder wins.

## Tested targets

(Update this section as you verify additional hardware.)

| Target | Result | Notes |
|--------|--------|-------|
| (your target) | — | — |
