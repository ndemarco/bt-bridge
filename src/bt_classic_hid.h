// Classic Bluetooth HID host. Uses BTstack's hid_host (L2CAP HID Control PSM
// 0x11 + Interrupt PSM 0x13). Translates inbound HID input reports to the
// canonical boot-protocol shapes consumed by usb_hid_out.

#ifndef BT_BRIDGE_BT_CLASSIC_HID_H
#define BT_BRIDGE_BT_CLASSIC_HID_H

// Header avoids btstack.h to keep this includable alongside tusb.h.
// .c file pulls in btstack types directly.

#include <stdint.h>

void bt_classic_hid_init(void);

// Initiate connection to a bonded Classic peripheral.
// Called from bt_bonds_reconnect_all() at boot, or after pairing.
void bt_classic_hid_connect(const uint8_t addr[6]);

// Open discoverable + inquiry window so a new peripheral can pair.
// `timeout_ms` = 0 → no timeout (stays open until first device pairs).
// Called from `btb pair` (30000) and auto-pair-on-boot (0).
void bt_classic_hid_open_pairing(uint32_t timeout_ms);

#endif // BT_BRIDGE_BT_CLASSIC_HID_H
