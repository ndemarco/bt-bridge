#ifndef TUSB_CONFIG_H
#define TUSB_CONFIG_H

#ifdef __cplusplus
extern "C" {
#endif

// ---- MCU + RHPort ----
#define CFG_TUSB_MCU                  OPT_MCU_RP2040
#define CFG_TUSB_OS                   OPT_OS_PICO
#define CFG_TUD_ENDPOINT0_SIZE        64

// ---- Device only (no host mode) ----
#define CFG_TUSB_RHPORT0_MODE         OPT_MODE_DEVICE
#define BOARD_TUD_RHPORT              0
#define BOARD_TUD_MAX_SPEED           OPT_MODE_FULL_SPEED

// ---- Class counts ----
// Rich mode: 1 HID (composite kb+mouse) + 1 CDC + 1 MSC.
// Simple mode: 2 HID (boot-kb + boot-mouse), CDC/MSC disabled at runtime.
// Allocate worst case at compile time; runtime picks descriptor set.
#define CFG_TUD_HID                   2
#define CFG_TUD_CDC                   1
#define CFG_TUD_MSC                   1
#define CFG_TUD_VENDOR                0
#define CFG_TUD_MIDI                  0
#define CFG_TUD_AUDIO                 0

// ---- Buffer sizes ----
#define CFG_TUD_HID_EP_BUFSIZE        16
#define CFG_TUD_CDC_RX_BUFSIZE        256
#define CFG_TUD_CDC_TX_BUFSIZE        256
#define CFG_TUD_MSC_EP_BUFSIZE        512

// ---- Debug ----
#define CFG_TUSB_DEBUG                0

#ifdef __cplusplus
}
#endif

#endif // TUSB_CONFIG_H
