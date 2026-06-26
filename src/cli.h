// CDC keyword parser. Reads commands sent over USB CDC by btb.ps1 / btb.sh,
// dispatches to bt_bonds + bt_classic_hid + bt_ble_hogp. Rich mode only —
// Simple mode omits the CDC interface entirely.
//
// Polled from a BTstack run-loop timer; tud_task() pumps the USB IRQ side
// on core1, so we just drain the RX FIFO whenever it has data.

#ifndef BT_BRIDGE_CLI_H
#define BT_BRIDGE_CLI_H

#include <stdbool.h>

void cli_init(void);

// Async log to CDC. No-op if CDC not mounted. Safe from any handler.
// Used for pairing-passkey display, status messages, etc.
void cli_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// Gated by `btb debug on`. Use for high-volume or diagnostic-only output.
void cli_dbg(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

bool cli_debug_enabled(void);

#endif // BT_BRIDGE_CLI_H
