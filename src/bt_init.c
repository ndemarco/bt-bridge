#include "bt_init.h"
#include "cli.h"
#include "flash_store.h"
#include "bt_bonds.h"
#include "bt_classic_hid.h"
#include "bt_ble_hogp.h"

#include <stdio.h>
#include <string.h>

#include "btstack.h"
#include "pico/cyw43_arch.h"

// Provided by main.c. Same typedef pattern used in usb_descriptors.c.
typedef enum { BOOT_MODE_RICH = 0x00, BOOT_MODE_SIMPLE = 0x01 } boot_mode_t;
extern boot_mode_t boot_mode_get(void);

// Helper — return true if any bonded slot is active.
static bool bonds_any_active(void) {
    for (uint8_t i = 0; i < BOND_SLOT_COUNT; i++) {
        const bond_slot_t *s = bt_bonds_slot(i);
        if (s && s->active) return true;
    }
    return false;
}

// The Pico SDK's btstack_cyw43_init() runs automatically inside
// cyw43_arch_init() when CYW43_ENABLE_BLUETOOTH=1. It also wires the TLV
// bond storage (Classic link key db + BLE device db) on flash. Offset and
// size are controlled by PICO_FLASH_BANK_STORAGE_OFFSET / TOTAL_SIZE —
// overridden in CMakeLists.txt so they don't collide with flash_store's
// reserved last sector.

static bool s_ready = false;

// Debounce reconnect attempts. When BLE link flaps or a pair attempt to a
// third device fails, we get a burst of HCI_EVENT_DISCONNECTION_COMPLETE
// events. Calling bt_bonds_reconnect_all() on each one stacks up gap_connect
// requests faster than BTstack can drain, causing visible thrash. We
// collapse all disconnect events within a 3s window into a single retry.
#define RECONNECT_DEBOUNCE_MS 3000
static btstack_timer_source_t s_reconnect_timer;
static void reconnect_timer_fired(btstack_timer_source_t *ts);

static void schedule_reconnect_or_pair(void) {
    // Reset the timer each time; if more disconnects arrive within the
    // window, we extend rather than fire repeatedly.
    btstack_run_loop_remove_timer(&s_reconnect_timer);
    s_reconnect_timer.process = reconnect_timer_fired;
    btstack_run_loop_set_timer(&s_reconnect_timer, RECONNECT_DEBOUNCE_MS);
    btstack_run_loop_add_timer(&s_reconnect_timer);
}

static void reconnect_timer_fired(btstack_timer_source_t *ts) {
    (void) ts;
    if (bonds_any_active()) {
        cli_log("[bt-bridge] retrying reconnect to bonded devices\r\n");
        bt_bonds_reconnect_all();
    } else {
        cli_log("[bt-bridge] no bonds; re-opening pair window\r\n");
        bt_classic_hid_open_pairing(0);
        bt_ble_hogp_open_pairing(0);
    }
}

// HCI event handler — watches stack state + pairing events.
// HID-specific handlers live in bt_classic_hid.c and bt_ble_hogp.c.
static void hci_packet_handler(uint8_t packet_type, uint16_t channel,
                               uint8_t *packet, uint16_t size) {
    (void) channel;
    (void) size;
    if (packet_type != HCI_EVENT_PACKET) return;

    uint8_t type = hci_event_packet_get_type(packet);
    switch (type) {
        case BTSTACK_EVENT_STATE:
            if (btstack_event_state_get_state(packet) == HCI_STATE_WORKING) {
                s_ready = true;
                cli_log("[bt-bridge] HCI working\r\n");

                // Try to reconnect everything we already know about.
                bt_bonds_reconnect_all();

                // If no bonded peripherals yet, open the pair window
                // indefinitely so the user can just plug in + pair without
                // needing to issue `btb pair` from a terminal.
                if (!bonds_any_active()) {
                    cli_log("[bt-bridge] No bonded devices, auto-pair mode\r\n");
                    bt_classic_hid_open_pairing(0);
                    bt_ble_hogp_open_pairing(0);
                }
            } else {
                s_ready = false;
            }
            break;

        case HCI_EVENT_DISCONNECTION_COMPLETE:
            cli_log("[bt-bridge] Disconnected (reason 0x%02x)\r\n",
                    hci_event_disconnection_complete_get_reason(packet));
            // Debounce: schedule a single reconnect attempt 3s from now.
            // Repeated disconnects within the window reset the timer,
            // collapsing flap bursts into one retry.
            schedule_reconnect_or_pair();
            break;

        case HCI_EVENT_PIN_CODE_REQUEST:
            // Legacy Classic pairing — we never accept PIN-based pairing
            // (modern peripherals all use SSP). Reject.
            {
                bd_addr_t addr;
                hci_event_pin_code_request_get_bd_addr(packet, addr);
                gap_pin_code_negative(addr);
            }
            break;

        case HCI_EVENT_USER_CONFIRMATION_REQUEST:
            // SSP numeric comparison "Just Works" path — auto-confirm.
            {
                bd_addr_t addr;
                hci_event_user_confirmation_request_get_bd_addr(packet, addr);
                gap_ssp_confirmation_response(addr);
            }
            break;

        case HCI_EVENT_USER_PASSKEY_NOTIFICATION:
            // SSP Passkey Entry path — peripheral is keyboard, we display
            // the 6-digit code, user types it on the keyboard.
            {
                uint32_t passkey = hci_event_user_passkey_notification_get_numeric_value(packet);
                cli_log("\r\n[bt-bridge] PAIRING PASSKEY: %06lu\r\n"
                        "Type this on the peripheral, then press Enter.\r\n",
                        (unsigned long) passkey);
            }
            break;

        case HCI_EVENT_AUTHENTICATION_COMPLETE:
            cli_log("[bt-bridge] Classic auth complete status 0x%02x\r\n",
                    hci_event_authentication_complete_get_status(packet));
            break;
        case HCI_EVENT_ENCRYPTION_CHANGE:
            cli_log("[bt-bridge] Encryption change status 0x%02x enabled %d\r\n",
                    hci_event_encryption_change_get_status(packet),
                    hci_event_encryption_change_get_encryption_enabled(packet));
            break;

        case SM_EVENT_PASSKEY_DISPLAY_NUMBER:
            // BLE SMP Passkey Entry — same role, BLE side. We display, the
            // user types on the peripheral.
            {
                uint32_t passkey = sm_event_passkey_display_number_get_passkey(packet);
                cli_log("\r\n[bt-bridge] PAIRING PASSKEY (BLE): %06lu\r\n"
                        "Type this on the peripheral, then press Enter.\r\n",
                        (unsigned long) passkey);
            }
            break;

        case SM_EVENT_JUST_WORKS_REQUEST:
            // BLE Just Works — auto-accept.
            sm_just_works_confirm(sm_event_just_works_request_get_handle(packet));
            break;

        case SM_EVENT_PAIRING_STARTED:
            cli_log("[bt-bridge] BLE pairing started\r\n");
            break;

        case SM_EVENT_PAIRING_COMPLETE:
            {
                uint8_t status = sm_event_pairing_complete_get_status(packet);
                uint8_t reason = sm_event_pairing_complete_get_reason(packet);
                cli_log("[bt-bridge] BLE pairing %s (status 0x%02x reason 0x%02x)\r\n",
                        status == ERROR_CODE_SUCCESS ? "OK" : "FAILED", status, reason);
            }
            break;

        case SM_EVENT_REENCRYPTION_STARTED:
            cli_log("[bt-bridge] BLE re-encryption started (existing bond)\r\n");
            break;
        case SM_EVENT_REENCRYPTION_COMPLETE:
            cli_log("[bt-bridge] BLE re-encryption status 0x%02x\r\n",
                    sm_event_reencryption_complete_get_status(packet));
            break;

        default:
            break;
    }
}

bool bt_init(void) {
    // CYW43 already brought up in main(). The SDK has also wired the BTstack
    // TLV bond storage (Classic link key db + BLE device db) on flash at this
    // point — see btstack_cyw43.c::setup_tlv. We just init subsystems.

    l2cap_init();

    sm_init();
    if (boot_mode_get() == BOOT_MODE_SIMPLE) {
        // Simple mode (no CDC → no random-passkey display surface).
        // BLE: declare DISPLAY_ONLY + fix the passkey to a stored value
        //      (default 112233, settable in Rich mode via `btb passkey`).
        // Classic SSP: NoInputNoOutput → Just Works (best-effort). Classic
        //      kbs that enforce MITM can't fresh-pair in Simple mode; pre-
        //      pair them in Rich mode first.
        persistent_storage_t ps;
        flash_store_read(&ps);
        sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);
        sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION
                                           | SM_AUTHREQ_BONDING
                                           | SM_AUTHREQ_MITM_PROTECTION);
        sm_use_fixed_passkey_in_display_role(ps.fixed_passkey);
        gap_ssp_set_io_capability(SSP_IO_CAPABILITY_NO_INPUT_NO_OUTPUT);
        gap_ssp_set_authentication_requirement(SSP_IO_AUTHREQ_MITM_PROTECTION_NOT_REQUIRED_GENERAL_BONDING);
    } else {
        // Rich mode: random passkey per pair, displayed via CDC.
        // Universal compatibility — handles MITM-strict peripherals too.
        sm_set_io_capabilities(IO_CAPABILITY_DISPLAY_ONLY);
        sm_set_authentication_requirements(SM_AUTHREQ_SECURE_CONNECTION
                                           | SM_AUTHREQ_BONDING
                                           | SM_AUTHREQ_MITM_PROTECTION);
        gap_ssp_set_io_capability(SSP_IO_CAPABILITY_DISPLAY_ONLY);
        gap_ssp_set_authentication_requirement(SSP_IO_AUTHREQ_MITM_PROTECTION_NOT_REQUIRED_GENERAL_BONDING);
    }

    // Register SM event handler so we receive BLE passkey events.
    static btstack_packet_callback_registration_t sm_cb;
    sm_cb.callback = hci_packet_handler;   // same dispatcher; SM events filter inside
    sm_add_event_handler(&sm_cb);

    // BLE GATT client (we're central, peripheral talks to us).
    gatt_client_init();

    // Classic SDP — required for HID host service discovery.
    sdp_init();

    // GAP: connectable but not discoverable by default.
    // Pairing mode (button 3s hold) toggles discoverable.
    gap_discoverable_control(0);
    gap_connectable_control(1);
    gap_set_local_name("bt-bridge 00:00:00:00:00:00");
    gap_set_class_of_device(0x002540);  // peripheral / pointing device class

    // BLE: scan params (used by HOGP client when paging bonded peripherals).
    // Will be tuned once bt_bonds drives directed advertisements.
    gap_set_scan_parameters(0, 0x0030, 0x0030);  // passive scan, 30ms / 30ms

    // Register top-level HCI event handler.
    static btstack_packet_callback_registration_t hci_cb;
    hci_cb.callback = hci_packet_handler;
    hci_add_event_handler(&hci_cb);

    // Power the controller on. Triggers BTSTACK_EVENT_STATE asynchronously.
    if (hci_power_control(HCI_POWER_ON) != ERROR_CODE_SUCCESS) {
        return false;
    }

    return true;
}

bool bt_is_ready(void) {
    return s_ready;
}
