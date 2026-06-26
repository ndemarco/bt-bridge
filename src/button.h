// BOOTSEL button FSM. RP2040 doesn't expose BOOTSEL as a regular GPIO, so we
// read it via SIO chip-select bypass — see get_bootsel_button(). Spec §7.
//
// Recognized gestures (post-boot, while user firmware is running):
//   - Single tap (<1s)                  → on_wake()
//   - 3s hold                           → on_pairing_open()
//   - 5 fast taps within 3s window      → on_factory_reset()
//
// Every debounced press fires on_wake() (idempotent: peripherals just re-poll).
// Tap counter increments and resets on 3s idle. 5th press also fires
// on_factory_reset() and cancels further counting until next idle.

#ifndef BT_BRIDGE_BUTTON_H
#define BT_BRIDGE_BUTTON_H

typedef struct {
    void (*on_wake)(void);
    void (*on_pairing_open)(void);
    void (*on_factory_reset)(void);
} button_callbacks_t;

void button_init(const button_callbacks_t *cbs);

#endif // BT_BRIDGE_BUTTON_H
