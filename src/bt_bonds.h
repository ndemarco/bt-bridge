// Slot identity table for bonded peripherals. Bond cryptography lives in
// BTstack's TLV bank (configured by bt_init); this module owns the
// human-meaningful identity layer (which slot, transport, dev type,
// friendly name) backed by flash_store.

#ifndef BT_BRIDGE_BT_BONDS_H
#define BT_BRIDGE_BT_BONDS_H

// This header deliberately does NOT include btstack.h. Including btstack.h
// and tusb.h in the same translation unit causes a duplicate definition of
// hid_report_type_t. .c files that need btstack types include it directly.

#include "flash_store.h"

// Load slot table from flash. Call before bt_init power-on so the slot table
// is available when HCI comes up.
void bt_bonds_init(void);

// Iterate active slots and trigger directed reconnect attempts. Call from the
// BTSTACK_EVENT_STATE → HCI_STATE_WORKING handler.
void bt_bonds_reconnect_all(void);

// Record a new bond after successful pairing. Finds first empty slot;
// returns slot index 0..3 on success, -1 if all slots full.
// Caller provides transport, dev_type, addr (+ addr_type for BLE), and the
// friendly name observed during discovery (truncated to BOND_NAME_LEN-1).
int bt_bonds_record(bond_transport_t transport, bond_dev_type_t dev_type,
                    uint8_t addr_type, const uint8_t addr[6], const char *name);

// Remove a slot by index. Also tells BTstack to delete the bond from its TLV.
// Returns true if slot was active and removed.
bool bt_bonds_remove(uint8_t slot_idx);

// Read-only access to the current slot table (for `btb list`).
const bond_slot_t *bt_bonds_slot(uint8_t idx);

// Factory reset: wipe flash_store sector + clear BTstack TLV.
void bt_bonds_factory_reset(void);

#endif // BT_BRIDGE_BT_BONDS_H
