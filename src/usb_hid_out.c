#include "usb_hid_out.h"
#include "tusb.h"

// boot_mode_t from main.c
typedef enum { BOOT_MODE_RICH = 0x00, BOOT_MODE_SIMPLE = 0x01 } boot_mode_t;
extern boot_mode_t boot_mode_get(void);

// Report IDs used in Rich mode's composite HID descriptor (see usb_descriptors.c).
#define RICH_REPORT_ID_KB     1
#define RICH_REPORT_ID_MOUSE  2

// Interface indexes for Simple mode (boot kb + boot mouse).
#define SIMPLE_ITF_KB     0
#define SIMPLE_ITF_MOUSE  1

bool usb_hid_out_ready(void) {
    return tud_mounted() && tud_hid_ready();
}

void usb_hid_out_send_keyboard(const bridge_kb_report_t *r) {
    if (!tud_mounted()) return;
    if (boot_mode_get() == BOOT_MODE_SIMPLE) {
        // Simple: send to interface 0 (boot keyboard), no report ID.
        if (!tud_hid_n_ready(SIMPLE_ITF_KB)) return;
        tud_hid_n_keyboard_report(SIMPLE_ITF_KB, 0, r->modifiers, r->keys);
    } else {
        // Rich: single HID interface, report ID 1.
        if (!tud_hid_n_ready(0)) return;
        tud_hid_n_keyboard_report(0, RICH_REPORT_ID_KB, r->modifiers, r->keys);
    }
}

void usb_hid_out_send_mouse(const bridge_mouse_report_t *r) {
    if (!tud_mounted()) return;
    if (boot_mode_get() == BOOT_MODE_SIMPLE) {
        if (!tud_hid_n_ready(SIMPLE_ITF_MOUSE)) return;
        // Simple boot mouse: 3-byte report, no wheel/pan.
        tud_hid_n_mouse_report(SIMPLE_ITF_MOUSE, 0,
                               r->buttons, r->dx, r->dy, 0, 0);
    } else {
        if (!tud_hid_n_ready(0)) return;
        tud_hid_n_mouse_report(0, RICH_REPORT_ID_MOUSE,
                               r->buttons, r->dx, r->dy, r->wheel, 0);
    }
}

// ---- TinyUSB callbacks ----
// We don't accept input reports from host (no LED state for caps lock yet).
// Stubs satisfy the linker; real LED-state forwarding can be added later.
uint16_t tud_hid_get_report_cb(uint8_t itf, uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t* buffer, uint16_t reqlen) {
    (void) itf; (void) report_id; (void) report_type; (void) buffer; (void) reqlen;
    return 0;
}

void tud_hid_set_report_cb(uint8_t itf, uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const* buffer, uint16_t bufsize) {
    (void) itf; (void) report_id; (void) report_type; (void) buffer; (void) bufsize;
    // TODO: capture OUT report (caps/num/scroll lock LED state) and forward
    // to bonded keyboard if it has indicators.
}
