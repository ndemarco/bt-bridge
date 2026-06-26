#ifndef BTSTACK_CONFIG_H
#define BTSTACK_CONFIG_H

// ---- Transports ----
#define ENABLE_CLASSIC
#define ENABLE_BLE
#define ENABLE_LE_CENTRAL                  // We are central for BLE peripherals (kb/mouse).
#define ENABLE_LE_PERIPHERAL               // Not used at runtime; BTstack's shared HCI/GAP
                                           // run code touches peripheral-only struct fields
                                           // even in central builds. Compile-only.
#define ENABLE_LE_SECURE_CONNECTIONS

// ---- HID host roles ----
#define ENABLE_HID_HOST                    // Classic HID host (kb/mouse).
#define ENABLE_GATT_CLIENT                 // BLE GATT client for HOGP.
#define ENABLE_SDP_CLIENT                  // Service discovery for Classic HID.
#define ENABLE_L2CAP_ENHANCED_RETRANSMISSION_MODE

// ---- Sizing: 4 bonded peripherals max (spec §5) ----
#define MAX_NR_HCI_CONNECTIONS              4
#define MAX_NR_L2CAP_SERVICES               4
#define MAX_NR_L2CAP_CHANNELS               8
#define MAX_NR_RFCOMM_MULTIPLEXERS          0
#define MAX_NR_RFCOMM_SERVICES              0
#define MAX_NR_RFCOMM_CHANNELS              0
#define MAX_NR_BNEP_SERVICES                0
#define MAX_NR_BNEP_CHANNELS                0
#define MAX_NR_HFP_CONNECTIONS              0
#define MAX_NR_WHITELIST_ENTRIES            4
#define MAX_NR_LE_DEVICE_DB_ENTRIES         4
#define MAX_NR_SM_LOOKUP_ENTRIES            3
#define MAX_NR_SERVICE_RECORD_ITEMS         4
#define MAX_NR_GATT_CLIENTS                 4
#define MAX_NR_HIDS_CLIENTS                 4
#define NVM_NUM_DEVICE_DB_ENTRIES           4
#define NVM_NUM_LINK_KEYS                   4

// ---- HCI / ACL ----
#define HCI_ACL_PAYLOAD_SIZE                1024
#define HCI_INCOMING_PRE_BUFFER_SIZE        14
#define HCI_OUTGOING_PRE_BUFFER_SIZE        4
#define HCI_ACL_CHUNK_SIZE_ALIGNMENT        4   // required by CYW43 HCI transport

// ---- ATT DB ----
#define MAX_ATT_DB_SIZE                     512

// ---- TLV (persistent storage for BTstack bonds — separate from our flash slot table) ----
// We'll use BTstack's flash-backed TLV for link keys/IRKs, then mirror addresses
// + dev_type metadata into our own 4KB sector via bt_bonds.c.
#define ENABLE_TLV_FLASH_EXPLICIT_DELETE_FIELD

// ---- Logging (off in release; flip on for bring-up) ----
// #define ENABLE_LOG_INFO
// #define ENABLE_LOG_ERROR
// #define ENABLE_LOG_DEBUG
#define ENABLE_PRINTF_HEXDUMP

// ---- Misc ----
#define HAVE_BTSTACK_STDIN                  0   // CLI is our own over CDC, not BTstack's
#define HAVE_MALLOC                         1
#define HAVE_ASSERT

#endif // BTSTACK_CONFIG_H
