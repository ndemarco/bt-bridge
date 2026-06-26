# CDC line protocol reference

For developers writing tooling (alternative companion scripts, alternative
UIs, automation) that talks to the bridge over its CDC serial port.

## Transport

- Baud rate: **115200**
- Format: **8N1**
- Line terminator: **`\r\n`** (both directions)
- Encoding: ASCII

## Host → bridge (commands)

Send a command line + `\r\n`. Commands are case-sensitive. Whitespace
between command tokens may be any number of spaces or tabs. Lines longer
than 128 bytes are silently truncated.

Each input character is echoed back as you type (suitable for line-buffered
terminal use). Backspace (0x08) and DEL (0x7F) erase the previous
character.

See [cli.md](cli.md) for the full command list.

## Bridge → host (responses + events)

Every output line uses one of these prefix forms:

### Synchronous command responses

```
OK <free-form message>
ERR <free-form message>
```

Issued immediately after the command's dispatch. Multi-line responses
(like `btb list` or `btb help`) emit several lines before the final
`OK` / `ERR` (or, for some commands, no terminal status line — see below).

### Asynchronous status events

Bracketed dual-prefix format:

```
[LEVEL] [CATEGORY] <free-form message>
```

| LEVEL | Color hint | Meaning |
|-------|-----------|---------|
| `INFO` | neutral / blue | State change |
| `OK` | green | Successful step in a multi-step sequence |
| `WARN` | amber | Non-fatal warning |
| `ERR` | red | Error event |
| `PASSKEY` | yellow / bold | 6-digit pairing code, the *only* line whose payload is just `NNNNNN` |
| `DBG` | dim gray | Diagnostic (only when `btb debug on`) |

| CATEGORY | Source |
|----------|--------|
| `BLE` | BLE-side events (SMP, HOGP, GATT) |
| `CLASSIC` | Classic-side events (SSP, L2CAP HID) |
| `BOND` | Slot table activity |
| `USB` | USB enumeration / HID forwarding |
| `BOOT` | Startup |
| `CLI` | Command parser feedback |

## Special line formats worth parsing

### Slot table (after `btb list`)

```
slot active transport dev  addr               name
0    1      BLE      kb    e6:0b:31:a6:85:d9  ble-hogp
1    1      Classic  kb    f4:73:35:08:12:ea  classic-hid
2    0      Classic  ?     00:00:00:00:00:00
3    0      Classic  ?     00:00:00:00:00:00
```

Regex per row: `^(\d+)\s+(\d+)\s+(Classic|BLE)\s+(kb|mouse|combo|\?)\s+([0-9a-f:]{17})\s*(.*)$`

The first row is always the header. Slot index 0..3, active flag 0/1,
transport, dev type, address in lowercase hex with colons, optional name.

### Passkey display

```
[PASSKEY] [BLE] 991713
```

Web UI / scripts should display this prominently. The user types the
digits on the peripheral and presses Enter. The passkey value is in the
range 000000–999999, zero-padded to 6 digits.

### Pair lifecycle (in order)

```
[INFO] [BLE] device found e6:0b:31:a6:85:d9
[INFO] [BLE] link up, requesting pairing
[INFO] [BLE] pairing started
[PASSKEY] [BLE] 991713
[INFO] [BLE] encryption enabled
[OK]   [BLE] pairing complete
[OK]   [BLE] HOGP ready
```

A pair attempt that fails will show:

```
[ERR] [BLE] pairing failed status=0x08 reason=0x00
[INFO] [BLE] disconnected reason=0x13
```

## State you can derive

| Question | How to answer |
|----------|--------------|
| Is the bridge alive? | Send `btb list`; expect `OK` line or table within ~200 ms |
| What's the boot mode? | Read CDC banner on connect (or `btb help` and parse) |
| How many bonds? | Send `btb list`; count rows with `active=1` |
| Is a passkey waiting? | Watch for `[PASSKEY]` line, hide on `[OK] [BLE] pairing complete` |
| Is debug on? | Send `btb debug` with no arg; reply is `OK debug on` or `OK debug off` |

## Note on character encoding

The bridge emits 8-bit ASCII only. UTF-8 / non-ASCII bytes are not used
in any output. Tools may assume `latin1` or `ascii` decoders safely.

## Versioning

There is no version negotiation. The protocol evolves additively —
commands and event categories may be added but existing ones won't change
shape. A `btb version` command is planned (see project TODOs); until
then, infer features from presence / absence of commands and event prefixes.
