// Outbound USB HID report assembly. Routes to the correct TinyUSB interface
// based on boot mode (Rich = composite HID with report IDs; Simple = two
// separate boot HID interfaces). All API takes the canonical boot-protocol
// shapes — translation to whatever Rich-mode wrapping is needed happens here.

#ifndef BT_BRIDGE_USB_HID_OUT_H
#define BT_BRIDGE_USB_HID_OUT_H

#include <stdint.h>
#include <stdbool.h>

// Boot-protocol keyboard report shape: modifier byte, reserved, 6 keys (HID usage codes).
// Same shape used in both modes; only the wrapping differs.
typedef struct {
    uint8_t modifiers;
    uint8_t reserved;
    uint8_t keys[6];
} bridge_kb_report_t;

// Boot-protocol mouse report shape.
typedef struct {
    uint8_t buttons;
    int8_t  dx;
    int8_t  dy;
    int8_t  wheel;     // ignored in pure boot mouse, sent in Rich
} bridge_mouse_report_t;

void usb_hid_out_send_keyboard(const bridge_kb_report_t *r);
void usb_hid_out_send_mouse(const bridge_mouse_report_t *r);

// Returns true when the USB host has us configured + ready to accept reports.
bool usb_hid_out_ready(void);

#endif // BT_BRIDGE_USB_HID_OUT_H
