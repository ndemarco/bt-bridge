// Persistent storage in the last 4KB flash sector. See spec.md §5.
//
// Holds boot mode + slot identity table only. Bond cryptography (link keys,
// IRKs, LTKs) lives in BTstack's TLV flash bank — the two sectors before
// this one. BTstack indexes those by Bluetooth address; we only store
// identity (address + friendly name + dev type) here.
//
// Layout (144B used in a 4096B sector):
//   [0..3]   magic    = 0x42544252 ("BTBR")
//   [4]      version  = 0x01
//   [5]      boot_mode= 0x00 RICH | 0x01 SIMPLE
//   [6..15]  reserved
//   [16..143] 4 × bond_slot_t @ 32B each
//
// Erased flash reads 0xFF. magic mismatch → caller gets a zero-initialized
// struct with default boot_mode = RICH.

#ifndef BT_BRIDGE_FLASH_STORE_H
#define BT_BRIDGE_FLASH_STORE_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#define BT_BRIDGE_FLASH_MAGIC    0x42544252u  // 'BTBR'
#define BT_BRIDGE_FLASH_VERSION  0x01u

// Default fixed passkey shown to a peripheral pairing in Simple mode (no
// CDC = no random-passkey display surface). Overridable via `btb passkey
// set <NNNNNN>`. Six digits = 0..999999.
#define BT_BRIDGE_DEFAULT_PASSKEY  112233u

#define BOND_SLOT_COUNT   4
#define BOND_SLOT_SIZE    32
#define BOND_NAME_LEN     20   // friendly name from peripheral, null-terminated

typedef enum {
    BOND_TRANSPORT_CLASSIC = 0x00,
    BOND_TRANSPORT_BLE     = 0x01,
} bond_transport_t;

typedef enum {
    BOND_DEV_KEYBOARD = 0x01,
    BOND_DEV_MOUSE    = 0x02,
    BOND_DEV_COMBO    = 0x03,
} bond_dev_type_t;

typedef struct __attribute__((packed)) {
    uint8_t  active;        // 0x00 empty, 0x01 in use
    uint8_t  transport;     // bond_transport_t
    uint8_t  dev_type;      // bond_dev_type_t
    uint8_t  addr_type;     // BLE: 0 public / 1 random; ignored for Classic
    uint8_t  addr[6];       // BD_ADDR (Classic) or device address (BLE)
    char     name[BOND_NAME_LEN];   // friendly name, null-terminated. For `btb list`.
    uint8_t  reserved[2];
} bond_slot_t;
_Static_assert(sizeof(bond_slot_t) == BOND_SLOT_SIZE, "bond_slot_t must be 32 bytes");

typedef struct __attribute__((packed)) {
    uint32_t    magic;
    uint8_t     version;
    uint8_t     boot_mode;          // 0x00 RICH, 0x01 SIMPLE
    uint32_t    fixed_passkey;      // 0..999999 for Simple-mode SMP display.
                                    // 0xFFFFFFFF (erased flash) → default.
    uint8_t     reserved[6];
    bond_slot_t slots[BOND_SLOT_COUNT];
} persistent_storage_t;
_Static_assert(sizeof(persistent_storage_t) == 16 + BOND_SLOT_COUNT * BOND_SLOT_SIZE,
               "persistent_storage_t = 16B header + 4×32B slots = 144B");
_Static_assert(sizeof(persistent_storage_t) <= 4096,
               "must fit in one 4KB flash sector");

// Init: validates the reserved sector doesn't overlap program flash. Panics
// at boot if the binary has grown into our sector. Otherwise no-op (XIP makes
// the sector readable as plain memory).
void flash_store_init(void);

// Read current state. If magic/version don't match (erased or corrupt),
// returns zero-initialized struct with valid magic/version and boot_mode = RICH.
// Cheap — straight XIP memcpy.
void flash_store_read(persistent_storage_t *out);

// Write full sector. Returns true on success, false on lockout/timeout.
// Blocks for ~50ms while flash erase+program runs (core1 lockout active).
bool flash_store_write(const persistent_storage_t *in);

// Wipe sector to 0xFF. Equivalent to spec's "factory reset" / "clearall".
// Next flash_store_read() will return defaults.
bool flash_store_factory_reset(void);

#endif // BT_BRIDGE_FLASH_STORE_H
