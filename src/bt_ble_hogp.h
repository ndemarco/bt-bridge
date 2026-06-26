// BLE HID-over-GATT central (HOGP client). Connects to bonded BLE peripherals,
// discovers the HID service (0x1812), subscribes to report characteristics,
// and forwards inbound reports to usb_hid_out.

#ifndef BT_BRIDGE_BT_BLE_HOGP_H
#define BT_BRIDGE_BT_BLE_HOGP_H

// Header avoids btstack.h to keep this includable alongside tusb.h.

#include <stdint.h>

void bt_ble_hogp_init(void);

// Initiate connection to a bonded BLE peripheral.
void bt_ble_hogp_connect(const uint8_t addr[6], uint8_t addr_type);

// Start passive scan window so a new BLE peripheral can be discovered and
// paired. `timeout_ms` = 0 → no timeout (stays open until first device
// pairs). Called from `btb pair` (30000) and auto-pair-on-boot (0).
void bt_ble_hogp_open_pairing(uint32_t timeout_ms);

#endif // BT_BRIDGE_BT_BLE_HOGP_H
