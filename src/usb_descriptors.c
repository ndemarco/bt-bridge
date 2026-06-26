// USB descriptors — two complete sets, chosen at init by boot mode.
//
// RICH: composite — 1 HID (kb + mouse via report IDs) + CDC + MSC.
// SIMPLE: two boot-protocol HID interfaces (kb + mouse), no report IDs,
//         no CDC, no MSC. BIOS / KVM / 1996-PC safe.

#include "tusb.h"

typedef enum {
    BOOT_MODE_RICH = 0x00,
    BOOT_MODE_SIMPLE = 0x01,
} boot_mode_t;
extern boot_mode_t boot_mode_get(void);

// ---- Device descriptor (shared, runtime PID swap) ----
#define USB_VID   0xCafe   // TODO: assign or use pid.codes
#define USB_PID_RICH    0x4001
#define USB_PID_SIMPLE  0x4002
#define USB_BCD         0x0200

tusb_desc_device_t const desc_device = {
    .bLength            = sizeof(tusb_desc_device_t),
    .bDescriptorType    = TUSB_DESC_DEVICE,
    .bcdUSB             = USB_BCD,
    .bDeviceClass       = 0x00,
    .bDeviceSubClass    = 0x00,
    .bDeviceProtocol    = 0x00,
    .bMaxPacketSize0    = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor           = USB_VID,
    .idProduct          = USB_PID_RICH,   // patched at runtime
    .bcdDevice          = 0x0100,
    .iManufacturer      = 0x01,
    .iProduct           = 0x02,
    .iSerialNumber      = 0x03,
    .bNumConfigurations = 0x01,
};

uint8_t const * tud_descriptor_device_cb(void) {
    static tusb_desc_device_t d;
    d = desc_device;
    d.idProduct = (boot_mode_get() == BOOT_MODE_SIMPLE) ? USB_PID_SIMPLE : USB_PID_RICH;
    return (uint8_t const *) &d;
}

// =================================================================
// RICH MODE HID report descriptor — composite kb + mouse, report IDs
// =================================================================
enum { RICH_REPORT_ID_KB = 1, RICH_REPORT_ID_MOUSE = 2 };

uint8_t const desc_hid_report_rich[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(HID_REPORT_ID(RICH_REPORT_ID_KB)),
    TUD_HID_REPORT_DESC_MOUSE   (HID_REPORT_ID(RICH_REPORT_ID_MOUSE)),
};

// =================================================================
// SIMPLE MODE HID report descriptors — BOOT PROTOCOL, no report IDs
// =================================================================
// Boot keyboard: fixed 8-byte report [mods, reserved, key1..key6].
uint8_t const desc_hid_report_simple_kb[] = {
    TUD_HID_REPORT_DESC_KEYBOARD(),   // no report ID arg = no report ID byte
};
// Boot mouse: fixed 3-byte report [buttons, dx, dy].
uint8_t const desc_hid_report_simple_mouse[] = {
    TUD_HID_REPORT_DESC_MOUSE(),
};

uint8_t const * tud_hid_descriptor_report_cb(uint8_t itf) {
    if (boot_mode_get() == BOOT_MODE_SIMPLE) {
        return (itf == 0) ? desc_hid_report_simple_kb : desc_hid_report_simple_mouse;
    }
    return desc_hid_report_rich;  // single HID interface in Rich, only itf=0
}

// =================================================================
// Configuration descriptors
// =================================================================

// ---- Rich: HID(composite) + CDC + MSC ----
enum {
    RICH_ITF_HID = 0,
    RICH_ITF_CDC,
    RICH_ITF_CDC_DATA,
    RICH_ITF_MSC,
    RICH_ITF_COUNT,
};
#define RICH_EPNUM_HID      0x81
#define RICH_EPNUM_CDC_NOTIF 0x82
#define RICH_EPNUM_CDC_OUT  0x03
#define RICH_EPNUM_CDC_IN   0x83
#define RICH_EPNUM_MSC_OUT  0x04
#define RICH_EPNUM_MSC_IN   0x84

#define RICH_CONFIG_TOTAL_LEN \
    (TUD_CONFIG_DESC_LEN + \
     TUD_HID_DESC_LEN + \
     TUD_CDC_DESC_LEN + \
     TUD_MSC_DESC_LEN)

uint8_t const desc_configuration_rich[] = {
    TUD_CONFIG_DESCRIPTOR(1, RICH_ITF_COUNT, 0, RICH_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    TUD_HID_DESCRIPTOR(RICH_ITF_HID, 0, HID_ITF_PROTOCOL_NONE,
                       sizeof(desc_hid_report_rich), RICH_EPNUM_HID,
                       CFG_TUD_HID_EP_BUFSIZE, 1),
    TUD_CDC_DESCRIPTOR(RICH_ITF_CDC, 4, RICH_EPNUM_CDC_NOTIF, 8,
                       RICH_EPNUM_CDC_OUT, RICH_EPNUM_CDC_IN, 64),
    TUD_MSC_DESCRIPTOR(RICH_ITF_MSC, 5, RICH_EPNUM_MSC_OUT, RICH_EPNUM_MSC_IN, 64),
};

// ---- Simple: two boot HID interfaces (kb + mouse), nothing else ----
enum {
    SIMPLE_ITF_KB = 0,
    SIMPLE_ITF_MOUSE,
    SIMPLE_ITF_COUNT,
};
#define SIMPLE_EPNUM_KB     0x81
#define SIMPLE_EPNUM_MOUSE  0x82
#define SIMPLE_CONFIG_TOTAL_LEN \
    (TUD_CONFIG_DESC_LEN + 2 * TUD_HID_DESC_LEN)

uint8_t const desc_configuration_simple[] = {
    TUD_CONFIG_DESCRIPTOR(1, SIMPLE_ITF_COUNT, 0, SIMPLE_CONFIG_TOTAL_LEN,
                          TUSB_DESC_CONFIG_ATT_REMOTE_WAKEUP, 100),
    // Boot keyboard interface
    TUD_HID_DESCRIPTOR(SIMPLE_ITF_KB, 0,
                       HID_ITF_PROTOCOL_KEYBOARD,        // boot protocol kb
                       sizeof(desc_hid_report_simple_kb), SIMPLE_EPNUM_KB,
                       CFG_TUD_HID_EP_BUFSIZE, 10),
    // Boot mouse interface
    TUD_HID_DESCRIPTOR(SIMPLE_ITF_MOUSE, 0,
                       HID_ITF_PROTOCOL_MOUSE,           // boot protocol mouse
                       sizeof(desc_hid_report_simple_mouse), SIMPLE_EPNUM_MOUSE,
                       CFG_TUD_HID_EP_BUFSIZE, 10),
};

uint8_t const * tud_descriptor_configuration_cb(uint8_t index) {
    (void) index;
    return (boot_mode_get() == BOOT_MODE_SIMPLE)
           ? desc_configuration_simple
           : desc_configuration_rich;
}

// =================================================================
// String descriptors
// =================================================================
char const * string_desc_arr[] = {
    (const char[]) { 0x09, 0x04 },   // 0: language = English (0x0409)
    "nickydoes",                     // 1: manufacturer
    "bt-bridge",                     // 2: product
    "000000000001",                  // 3: serial (TODO: derive from flash unique ID)
    "bt-bridge CLI",                 // 4: CDC iface (Rich only)
    "bt-bridge storage",             // 5: MSC iface (Rich only)
};

static uint16_t _desc_str[32 + 1];

uint16_t const * tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
    (void) langid;
    uint8_t chr_count;

    if (index == 0) {
        memcpy(&_desc_str[1], string_desc_arr[0], 2);
        chr_count = 1;
    } else {
        if (index >= sizeof(string_desc_arr) / sizeof(string_desc_arr[0])) return NULL;
        const char* str = string_desc_arr[index];
        chr_count = (uint8_t) strlen(str);
        if (chr_count > 31) chr_count = 31;
        for (uint8_t i = 0; i < chr_count; i++) _desc_str[1 + i] = str[i];
    }

    _desc_str[0] = (uint16_t) ((TUSB_DESC_STRING << 8) | (2 * chr_count + 2));
    return _desc_str;
}
