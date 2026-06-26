// Custom HOGP (HID-over-GATT) central. We bypass BTstack's hids_client
// because its dispatch path requires the peripheral to expose the Boot
// Keyboard / Boot Mouse Input Report characteristics (UUIDs 0x2A22 /
// 0x2A33). Many real-world BLE keyboards (Logitech MX Keys etc.) only
// expose the Report characteristic (UUID 0x2A4D) with a Report Map, even
// when the host requests Boot mode. BTstack then silently drops every
// notification because no boot-typed report is tracked.
//
// What we do instead:
//   1. Wait for LE link + encryption.
//   2. Discover the HID Primary Service (UUID 0x1812).
//   3. Discover its characteristics.
//   4. Track Input characteristics by UUID:
//        - 0x2A22 Boot Keyboard Input Report
//        - 0x2A33 Boot Mouse Input Report
//        - 0x2A4D Report  (we treat as INPUT — most kbs' first Report char IS input)
//      Track Protocol Mode (0x2A4E) handle if present.
//      Track HID Control Point (0x2A4C) handle if present.
//   5. Write Protocol Mode = BOOT (0x00) — gets the kb into a known fixed
//      layout we can parse without a Report Map.
//   6. Write CCCD = NOTIFY (0x0001) on each tracked input characteristic.
//   7. On notifications: dispatch standard boot keyboard / mouse layouts
//      to usb_hid_out.

#include "bt_ble_hogp.h"
#include "usb_hid_out.h"
#include "led.h"
#include "bt_bonds.h"
#include "cli.h"

#include <string.h>
#include <stdio.h>
#include "btstack.h"

// ---- BLE UUIDs we care about ----
#define UUID_HID_SERVICE               0x1812
#define UUID_BOOT_KEYBOARD_INPUT       0x2A22
#define UUID_BOOT_MOUSE_INPUT          0x2A33
#define UUID_REPORT                    0x2A4D
#define UUID_REPORT_MAP                0x2A4B
#define UUID_PROTOCOL_MODE             0x2A4E
#define UUID_HID_CONTROL_POINT         0x2A4C

#define MAX_TRACKED_INPUTS  6

typedef enum {
    REPORT_KIND_KB,
    REPORT_KIND_MOUSE,
    REPORT_KIND_UNKNOWN,
} report_kind_t;

typedef struct {
    uint16_t      value_handle;
    report_kind_t kind;
    gatt_client_characteristic_t characteristic;  // for CCCD write
} tracked_input_t;

typedef enum {
    HOGP_IDLE,
    HOGP_W4_SERVICE,
    HOGP_W4_CHARS,
    HOGP_W4_CCCD,
    HOGP_READY,
} hogp_state_t;

// ---- Module state ----
static bool                    s_pairing_open  = false;
static btstack_timer_source_t  s_pairing_timer;

static bd_addr_t        s_last_le_addr;
static uint8_t          s_last_le_addr_type;
static hci_con_handle_t s_le_handle = HCI_CON_HANDLE_INVALID;
static bool             s_walker_started = false;

static hogp_state_t           s_state = HOGP_IDLE;
static gatt_client_service_t  s_hid_service;
static tracked_input_t        s_inputs[MAX_TRACKED_INPUTS];
static uint8_t                s_num_inputs;
static uint8_t                s_subscribe_idx;
static uint16_t               s_protocol_mode_handle;     // 0 if not present
static gatt_client_notification_t s_notification;

// Forward decls
static void hogp_gatt_handler(uint8_t packet_type, uint16_t channel, uint8_t *packet, uint16_t size);
static void hogp_kick_off(void);
static void hogp_subscribe_next(void);
static void hogp_finish(void);

// ============================================================
// Pairing window helpers
// ============================================================

static void close_pairing_window(btstack_timer_source_t *ts) {
    (void) ts;
    s_pairing_open = false;
    gap_stop_scan();
}

static bool adv_contains_hid_service(const uint8_t *packet) {
    const uint8_t *ad_data = gap_event_advertising_report_get_data(packet);
    uint8_t        ad_len  = gap_event_advertising_report_get_data_length(packet);
    return ad_data_contains_uuid16(ad_len, ad_data,
                                   ORG_BLUETOOTH_SERVICE_HUMAN_INTERFACE_DEVICE);
}

// ============================================================
// Custom HOGP walker
// ============================================================

static void hogp_kick_off(void) {
    s_state = HOGP_W4_SERVICE;
    s_num_inputs = 0;
    s_protocol_mode_handle = 0;
    memset(&s_hid_service, 0, sizeof(s_hid_service));

    // Wildcard notification listener — fires for every notification on this
    // connection. We filter by tracked value handle inside the handler.
    gatt_client_listen_for_characteristic_value_updates(
        &s_notification, hogp_gatt_handler, s_le_handle, NULL);

    cli_dbg("[bt-bridge] HOGP: discovering HID service (UUID 0x1812)...\r\n");
    uint8_t r = gatt_client_discover_primary_services_by_uuid16(
        hogp_gatt_handler, s_le_handle, UUID_HID_SERVICE);
    if (r != ERROR_CODE_SUCCESS) {
        cli_log("[bt-bridge] HOGP: service discovery failed 0x%02x\r\n", r);
        s_state = HOGP_IDLE;
    }
}

static void hogp_subscribe_next(void) {
    while (s_subscribe_idx < s_num_inputs) {
        tracked_input_t *t = &s_inputs[s_subscribe_idx];
        uint8_t r = gatt_client_write_client_characteristic_configuration(
            hogp_gatt_handler, s_le_handle,
            &t->characteristic,
            GATT_CLIENT_CHARACTERISTICS_CONFIGURATION_NOTIFICATION);
        if (r == ERROR_CODE_SUCCESS) {
            cli_dbg("[bt-bridge] HOGP: CCCD write -> vh=0x%04x (idx %u/%u)...\r\n",
                    t->value_handle, s_subscribe_idx + 1, s_num_inputs);
            return;
        }
        cli_log("[bt-bridge] HOGP: CCCD write at vh=0x%04x rejected (0x%02x), skipping\r\n",
                t->value_handle, r);
        s_subscribe_idx++;
    }
    hogp_finish();
}

static void hogp_finish(void) {
    cli_log("[bt-bridge] HOGP ready (%u input chars tracked)\r\n", s_num_inputs);
    for (uint8_t i = 0; i < s_num_inputs; i++) {
        cli_dbg("    [%u] vh=0x%04x kind=%s\r\n", i, s_inputs[i].value_handle,
                s_inputs[i].kind == REPORT_KIND_KB    ? "kb" :
                s_inputs[i].kind == REPORT_KIND_MOUSE ? "mouse" : "unknown");
    }
    s_state = HOGP_READY;
    led_set_state(LED_STATE_CONNECTED);
    bt_bonds_record(BOND_TRANSPORT_BLE, BOND_DEV_KEYBOARD,
                    s_last_le_addr_type, s_last_le_addr, "ble-hogp");
}

// Parse incoming notification into a standard boot kb / mouse report and
// forward to USB. The kb has been forced into BOOT mode (if it has a
// Protocol Mode characteristic), so reports follow the spec layout:
//   kb:    8 bytes [mod, reserved, k1..k6]
//   mouse: 3 bytes [buttons, dx, dy]
static void dispatch_input(report_kind_t kind, const uint8_t *val, uint16_t len) {
    if (kind == REPORT_KIND_KB || (kind == REPORT_KIND_UNKNOWN && len >= 8)) {
        if (len < 8) return;
        bridge_kb_report_t kb = { .modifiers = val[0] };
        for (int i = 0; i < 6; i++) kb.keys[i] = val[2 + i];   // val[1] = reserved
        usb_hid_out_send_keyboard(&kb);
        led_blip();
    } else if (kind == REPORT_KIND_MOUSE && len >= 3) {
        bridge_mouse_report_t mouse = {
            .buttons = val[0],
            .dx = (int8_t) val[1],
            .dy = (int8_t) val[2],
        };
        usb_hid_out_send_mouse(&mouse);
        led_blip();
    }
}

static void hogp_gatt_handler(uint8_t packet_type, uint16_t channel,
                              uint8_t *packet, uint16_t size) {
    (void) channel; (void) size;
    if (packet_type != HCI_EVENT_PACKET) return;
    uint8_t event_type = hci_event_packet_get_type(packet);

    switch (event_type) {

        case GATT_EVENT_SERVICE_QUERY_RESULT:
            if (s_state == HOGP_W4_SERVICE) {
                gatt_event_service_query_result_get_service(packet, &s_hid_service);
                cli_dbg("[bt-bridge] HOGP: HID service handles %u..%u\r\n",
                        s_hid_service.start_group_handle, s_hid_service.end_group_handle);
            }
            break;

        case GATT_EVENT_CHARACTERISTIC_QUERY_RESULT:
            if (s_state == HOGP_W4_CHARS) {
                gatt_client_characteristic_t c;
                gatt_event_characteristic_query_result_get_characteristic(packet, &c);
                cli_dbg("[bt-bridge] HOGP: char vh=0x%04x uuid=0x%04x props=0x%02x\r\n",
                        c.value_handle, c.uuid16, c.properties);

                report_kind_t kind = REPORT_KIND_UNKNOWN;
                bool is_input = false;
                switch (c.uuid16) {
                    case UUID_BOOT_KEYBOARD_INPUT: kind = REPORT_KIND_KB;    is_input = true; break;
                    case UUID_BOOT_MOUSE_INPUT:    kind = REPORT_KIND_MOUSE; is_input = true; break;
                    case UUID_REPORT:              kind = REPORT_KIND_UNKNOWN; is_input = true; break;
                    case UUID_PROTOCOL_MODE:       s_protocol_mode_handle = c.value_handle; break;
                    default: break;
                }
                if (is_input && (c.properties & ATT_PROPERTY_NOTIFY) &&
                    s_num_inputs < MAX_TRACKED_INPUTS) {
                    s_inputs[s_num_inputs].value_handle  = c.value_handle;
                    s_inputs[s_num_inputs].kind          = kind;
                    s_inputs[s_num_inputs].characteristic = c;
                    s_num_inputs++;
                }
            }
            break;

        case GATT_EVENT_QUERY_COMPLETE:
            if (s_state == HOGP_W4_SERVICE) {
                if (s_hid_service.start_group_handle == 0) {
                    cli_log("[bt-bridge] HOGP: no HID service found\r\n");
                    s_state = HOGP_IDLE;
                    break;
                }
                s_state = HOGP_W4_CHARS;
                gatt_client_discover_characteristics_for_service(
                    hogp_gatt_handler, s_le_handle, &s_hid_service);
            } else if (s_state == HOGP_W4_CHARS) {
                cli_dbg("[bt-bridge] HOGP: found %u input char(s), protocol_mode=%s\r\n",
                        s_num_inputs, s_protocol_mode_handle ? "yes" : "no");
                // Force BOOT mode if the kb exposes a Protocol Mode char.
                // Boot mode means standard byte layouts on the Input chars.
                if (s_protocol_mode_handle) {
                    uint8_t boot = HID_PROTOCOL_MODE_BOOT;   // 0x00
                    gatt_client_write_value_of_characteristic_without_response(
                        s_le_handle, s_protocol_mode_handle, 1, &boot);
                    cli_dbg("[bt-bridge] HOGP: wrote Protocol Mode = BOOT\r\n");
                }
                s_state = HOGP_W4_CCCD;
                s_subscribe_idx = 0;
                hogp_subscribe_next();
            } else if (s_state == HOGP_W4_CCCD) {
                s_subscribe_idx++;
                hogp_subscribe_next();
            }
            break;

        case GATT_EVENT_NOTIFICATION: {
            uint16_t vh = gatt_event_notification_get_value_handle(packet);
            const uint8_t *val = gatt_event_notification_get_value(packet);
            uint16_t vlen = gatt_event_notification_get_value_length(packet);
            for (uint8_t i = 0; i < s_num_inputs; i++) {
                if (s_inputs[i].value_handle == vh) {
                    dispatch_input(s_inputs[i].kind, val, vlen);
                    return;
                }
            }
            // Untracked handle — ignore. (Battery, vendor channels, etc.)
            break;
        }

        default:
            break;
    }
}

// ============================================================
// Top-level HCI / GAP / SM event handler
// ============================================================

static void hci_event_handler(uint8_t packet_type, uint16_t channel,
                              uint8_t *packet, uint16_t size) {
    (void) channel; (void) size;
    if (packet_type != HCI_EVENT_PACKET) return;
    uint8_t type = hci_event_packet_get_type(packet);

    if (type == GAP_EVENT_ADVERTISING_REPORT) {
        if (!s_pairing_open) return;

        bd_addr_t addr;
        gap_event_advertising_report_get_address(packet, addr);
        bool is_hid = adv_contains_hid_service(packet);
        if (cli_debug_enabled()) {
            int8_t rssi = (int8_t) gap_event_advertising_report_get_rssi(packet);
            // Dedupe: log only the first time we see an address per pair
            // window, or when RSSI shifts by >=8 dBm (a real distance/state
            // change rather than antenna noise).
            #define ADV_DEDUPE_MAX 16
            #define ADV_RSSI_DELTA 8
            static struct { bd_addr_t a; int8_t r; bool used; } s_dedup[ADV_DEDUPE_MAX];
            bool log_this = true;
            int empty = -1;
            for (int i = 0; i < ADV_DEDUPE_MAX; i++) {
                if (!s_dedup[i].used) { if (empty < 0) empty = i; continue; }
                if (memcmp(s_dedup[i].a, addr, 6) == 0) {
                    int d = rssi - s_dedup[i].r; if (d < 0) d = -d;
                    if (d < ADV_RSSI_DELTA) { log_this = false; }
                    s_dedup[i].r = rssi;
                    empty = -1;
                    break;
                }
            }
            if (log_this && empty >= 0) {
                memcpy(s_dedup[empty].a, addr, 6);
                s_dedup[empty].r = rssi;
                s_dedup[empty].used = true;
            }
            // Filter ambient noise after dedupe: only HID-tagged ads, or
            // very-close devices (kb you're holding next to the bridge).
            if (log_this && (is_hid || rssi > -50)) {
                cli_dbg("[bt-bridge] adv %s rssi=%d hid=%d\r\n",
                        bd_addr_to_str(addr), rssi, is_hid ? 1 : 0);
            }
        }
        if (!is_hid) return;

        uint8_t addr_type = gap_event_advertising_report_get_address_type(packet);

        cli_log("[bt-bridge] BLE HID device found: %s, connecting...\r\n",
                bd_addr_to_str(addr));

        gap_stop_scan();
        s_pairing_open = false;
        led_set_state(LED_STATE_CONNECTING);

        memcpy(s_last_le_addr, addr, 6);
        s_last_le_addr_type = addr_type;
        gap_connect(addr, (bd_addr_type_t) addr_type);
        return;
    }

    if (type == HCI_EVENT_LE_META &&
        hci_event_le_meta_get_subevent_code(packet) == HCI_SUBEVENT_LE_CONNECTION_COMPLETE) {
        s_le_handle = hci_subevent_le_connection_complete_get_connection_handle(packet);
        s_last_le_addr_type = hci_subevent_le_connection_complete_get_peer_address_type(packet);
        hci_subevent_le_connection_complete_get_peer_address(packet, s_last_le_addr);
        s_walker_started = false;
        cli_log("[bt-bridge] BLE link up, requesting pairing (discovery deferred until encrypted)...\r\n");
        sm_request_pairing(s_le_handle);
        return;
    }

    if (type == HCI_EVENT_ENCRYPTION_CHANGE) {
        hci_con_handle_t h = hci_event_encryption_change_get_connection_handle(packet);
        uint8_t status     = hci_event_encryption_change_get_status(packet);
        uint8_t enabled    = hci_event_encryption_change_get_encryption_enabled(packet);
        if (h == s_le_handle && status == 0 && enabled && !s_walker_started) {
            s_walker_started = true;
            // Ask kb for fast connection params before we kick off discovery.
            gap_request_connection_parameter_update(s_le_handle, 6, 12, 0, 200);
            hogp_kick_off();
        }
        return;
    }

    if (type == SM_EVENT_REENCRYPTION_COMPLETE) {
        if (sm_event_reencryption_complete_get_status(packet) == ERROR_CODE_SUCCESS &&
            !s_walker_started) {
            s_walker_started = true;
            hogp_kick_off();
        }
        return;
    }
}

// ============================================================
// Public API
// ============================================================

void bt_ble_hogp_init(void) {
    static btstack_packet_callback_registration_t cb;
    cb.callback = hci_event_handler;
    hci_add_event_handler(&cb);
}

void bt_ble_hogp_connect(const uint8_t addr[6], uint8_t addr_type) {
    bd_addr_t a;
    memcpy(a, addr, 6);
    gap_connect(a, (bd_addr_type_t) addr_type);
    led_set_state(LED_STATE_CONNECTING);
}

void bt_ble_hogp_open_pairing(uint32_t timeout_ms) {
    if (s_pairing_open) return;
    s_pairing_open = true;
    // Active scan: bridge sends SCAN_REQ on each ad, peripheral replies with
    // SCAN_RSP. Some Logitech BLE kbs (K380 etc.) put the HID service UUID
    // 0x1812 only in SCAN_RSP, not ADV_IND — passive scan would miss them.
    gap_set_scan_parameters(1, 0x0030, 0x0030);
    gap_start_scan();
    led_set_state(LED_STATE_SCANNING);
    cli_log("[bt-bridge] BLE scan active (%s)\r\n",
            timeout_ms ? "timed" : "indefinite");

    if (timeout_ms > 0) {
        s_pairing_timer.process = close_pairing_window;
        btstack_run_loop_set_timer(&s_pairing_timer, timeout_ms);
        btstack_run_loop_add_timer(&s_pairing_timer);
    }
}
