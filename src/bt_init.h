// Bluetooth bring-up — wires CYW43 HCI transport to BTstack, configures both
// Classic (HID host) and BLE (HOGP central client) subsystems, registers an
// HCI event handler, and powers the controller on.
//
// Must be called AFTER cyw43_arch_init(). After bt_init() returns, the
// caller must enter btstack_run_loop_execute() — that's where all dispatch
// happens.

#ifndef BT_BRIDGE_BT_INIT_H
#define BT_BRIDGE_BT_INIT_H

#include <stdbool.h>

// Initialize BTstack on both transports. Idempotent: safe to call once.
// Returns true if HCI brought up; false on any subsystem init failure.
bool bt_init(void);

// Returns true once the HCI stack has reached HCI_STATE_WORKING.
// Other modules can poll this before initiating connections.
bool bt_is_ready(void);

#endif // BT_BRIDGE_BT_INIT_H
