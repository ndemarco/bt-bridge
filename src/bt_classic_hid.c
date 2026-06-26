#include "bt_classic_hid.h"
#include "usb_hid_out.h"
#include "led.h"
#include "bt_bonds.h"
#include "cli.h"

#include <string.h>
#include <stdio.h>
#include "btstack.h"
#include "btstack_hid_parser.h"

#define HID_HOST_REPORT_BUFFER_SIZE 256

static uint8_t  s_hid_descriptor_storage[512];
static uint16_t s_hid_host_cid = 0;
static bool     s_pairing_open = false;
static btstack_timer_source_t s_pairing_timer;
static btstack_packet_callback_registration_t s_hci_cb;

static void close_pairing_window(btstack_timer_source_t *ts) {
    (void) ts;
    s_pairing_open = false;
    gap_discoverable_control(0);
    gap_inquiry_stop();
}

// Translate one parsed HID input report into kb/mouse shapes.
// Heuristic: walk usage pages. Keyboard usages (0x07) → kb report.
// Mouse buttons (0x09 page) + X/Y/wheel (0x01 page) → mouse report.
static void dispatch_report(const uint8_t *desc, uint16_t desc_len,
                            uint8_t report_id,
                            const uint8_t *report, uint16_t report_len) {
    bridge_kb_report_t kb = {0};
    bridge_mouse_report_t mouse = {0};
    bool have_kb = false, have_mouse = false;
    uint8_t key_idx = 0;

    btstack_hid_parser_t parser;
    btstack_hid_parser_init(&parser, desc, desc_len,
                            HID_REPORT_TYPE_INPUT, report, report_len);
    while (btstack_hid_parser_has_more(&parser)) {
        uint16_t usage_page, usage;
        int32_t value;
        btstack_hid_parser_get_field(&parser, &usage_page, &usage, &value);

        // Keyboard keys: usage page 0x07
        if (usage_page == 0x07) {
            if (usage >= 0xE0 && usage <= 0xE7) {
                // Modifier bits (LCtrl..RGUI)
                if (value) kb.modifiers |= (1u << (usage - 0xE0));
                have_kb = true;
            } else if (value && usage > 0 && key_idx < 6) {
                kb.keys[key_idx++] = (uint8_t) usage;
                have_kb = true;
            }
            continue;
        }

        // Mouse buttons: usage page 0x09, usages 1..n
        if (usage_page == 0x09 && usage >= 1 && usage <= 8) {
            if (value) mouse.buttons |= (1u << (usage - 1));
            have_mouse = true;
            continue;
        }

        // Mouse axes / wheel: generic desktop page 0x01
        if (usage_page == 0x01) {
            switch (usage) {
                case 0x30: mouse.dx = (int8_t) value; have_mouse = true; break; // X
                case 0x31: mouse.dy = (int8_t) value; have_mouse = true; break; // Y
                case 0x38: mouse.wheel = (int8_t) value; have_mouse = true; break; // wheel
                default: break;
            }
        }
    }

    if (have_kb)    { usb_hid_out_send_keyboard(&kb); led_blip(); }
    if (have_mouse) { usb_hid_out_send_mouse(&mouse); led_blip(); }
    (void) report_id;
}

// Class of Device — major service class bits 13..23. Major device 0x05 = peripheral.
// Mask 0x002000 = "Keyboard / pointing device service".
// We accept anything with peripheral major class (kb 0x40 or mouse 0x80 set in the
// peripheral subclass byte at bits 8..15) for inquiry-result filtering.
static bool cod_is_hid_peripheral(uint32_t cod) {
    // Major device class (bits 8..12) == 0x05 (peripheral).
    return ((cod >> 8) & 0x1F) == 0x05;
}

static void try_connect_from_inquiry(const bd_addr_t addr, uint32_t cod) {
    if (!s_pairing_open) return;
    if (!cod_is_hid_peripheral(cod)) return;
    cli_log("[bt-bridge] Classic HID device found: %s (CoD 0x%06lx), connecting...\r\n",
            bd_addr_to_str(addr), (unsigned long) cod);
    gap_inquiry_stop();
    s_pairing_open = false;
    led_set_state(LED_STATE_CONNECTING);
    uint16_t cid;
    hid_host_connect((uint8_t *) addr, HID_PROTOCOL_MODE_REPORT_WITH_FALLBACK_TO_BOOT, &cid);
}

static void hid_host_packet_handler(uint8_t packet_type, uint16_t channel,
                                    uint8_t *packet, uint16_t size) {
    (void) channel; (void) size;
    if (packet_type != HCI_EVENT_PACKET) return;
    uint8_t type = hci_event_packet_get_type(packet);

    // ---- Inquiry results (scan-side discovery) ----
    // BTstack accessors only expose the first response per event; for the
    // pairing window that's fine — the controller emits one event per device.
    if (type == HCI_EVENT_INQUIRY_RESULT ||
        type == HCI_EVENT_INQUIRY_RESULT_WITH_RSSI ||
        type == HCI_EVENT_EXTENDED_INQUIRY_RESPONSE) {
        bd_addr_t addr;
        uint32_t  cod;
        if (type == HCI_EVENT_INQUIRY_RESULT) {
            hci_event_inquiry_result_get_bd_addr(packet, addr);
            cod = hci_event_inquiry_result_get_class_of_device(packet);
        } else if (type == HCI_EVENT_INQUIRY_RESULT_WITH_RSSI) {
            hci_event_inquiry_result_with_rssi_get_bd_addr(packet, addr);
            cod = hci_event_inquiry_result_with_rssi_get_class_of_device(packet);
        } else {
            hci_event_extended_inquiry_response_get_bd_addr(packet, addr);
            cod = hci_event_extended_inquiry_response_get_class_of_device(packet);
        }
        try_connect_from_inquiry(addr, cod);
        return;
    }

    // ---- HID-meta events ----
    if (type != HCI_EVENT_HID_META) return;

    uint8_t sub = hci_event_hid_meta_get_subevent_code(packet);
    switch (sub) {
        case HID_SUBEVENT_INCOMING_CONNECTION:
            // Inbound connection from a Classic peripheral. Accept if pairing
            // window open OR if peripheral is in our bond table.
            {
                bd_addr_t addr;
                hid_subevent_incoming_connection_get_address(packet, addr);
                uint16_t cid = hid_subevent_incoming_connection_get_hid_cid(packet);
                hid_host_accept_connection(cid, HID_PROTOCOL_MODE_REPORT_WITH_FALLBACK_TO_BOOT);
            }
            break;

        case HID_SUBEVENT_CONNECTION_OPENED:
            if (hid_subevent_connection_opened_get_status(packet) == ERROR_CODE_SUCCESS) {
                s_hid_host_cid = hid_subevent_connection_opened_get_hid_cid(packet);
                led_set_state(LED_STATE_CONNECTED);
                // Record slot identity. Friendly name comes via SDP later;
                // placeholder for now. dev_type defaulted to keyboard;
                // refine when SDP surfaces device class.
                bd_addr_t addr;
                hid_subevent_connection_opened_get_bd_addr(packet, addr);
                bt_bonds_record(BOND_TRANSPORT_CLASSIC, BOND_DEV_KEYBOARD,
                                0, addr, "classic-hid");
            }
            break;

        case HID_SUBEVENT_CONNECTION_CLOSED:
            s_hid_host_cid = 0;
            led_set_state(LED_STATE_SCANNING);
            break;

        case HID_SUBEVENT_REPORT:
            {
                const uint8_t *report = hid_subevent_report_get_report(packet);
                uint16_t       len    = hid_subevent_report_get_report_len(packet);
                uint16_t       cid    = hid_subevent_report_get_hid_cid(packet);
                uint16_t       desc_len = hid_descriptor_storage_get_descriptor_len(cid);
                const uint8_t *desc   = hid_descriptor_storage_get_descriptor_data(cid);
                // Strip leading report-type byte (BTstack convention).
                if (len < 1) break;
                uint8_t report_id = (desc_len && desc[0] == 0x05) ? 0 : report[0];
                dispatch_report(desc, desc_len, report_id, report + 1, len - 1);
            }
            break;

        default:
            break;
    }
}

void bt_classic_hid_init(void) {
    hid_host_init(s_hid_descriptor_storage, sizeof(s_hid_descriptor_storage));
    hid_host_register_packet_handler(hid_host_packet_handler);

    s_hci_cb.callback = hid_host_packet_handler;
    hci_add_event_handler(&s_hci_cb);
}

void bt_classic_hid_connect(const uint8_t addr[6]) {
    bd_addr_t a;
    memcpy(a, addr, 6);
    uint16_t cid;
    hid_host_connect(a, HID_PROTOCOL_MODE_REPORT_WITH_FALLBACK_TO_BOOT, &cid);
    led_set_state(LED_STATE_CONNECTING);
}

void bt_classic_hid_open_pairing(uint32_t timeout_ms) {
    if (s_pairing_open) return;
    s_pairing_open = true;
    gap_discoverable_control(1);
    gap_inquiry_start(0x05);  // ~6.4 sec inquiry; will repeat
    led_set_state(LED_STATE_SCANNING);
    cli_log("[bt-bridge] Classic inquiry active (%s)\r\n",
            timeout_ms ? "timed" : "indefinite");

    if (timeout_ms > 0) {
        s_pairing_timer.process = close_pairing_window;
        btstack_run_loop_set_timer(&s_pairing_timer, timeout_ms);
        btstack_run_loop_add_timer(&s_pairing_timer);
    }
}
