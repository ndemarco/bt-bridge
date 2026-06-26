// bt-bridge — Bluetooth HID (Classic + BLE) → USB HID bridge for Pico W / Pico 2 W.
// core0: BTstack run loop, flash I/O, CDC CLI, LED FSM, button FSM.
// core1: tud_task() only.
// See spec.md.

#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/flash.h"          // flash_safe_execute_core_init
#include "pico/cyw43_arch.h"

#include "flash_store.h"
#include "bt_init.h"
#include "bt_bonds.h"
#include "bt_classic_hid.h"
#include "bt_ble_hogp.h"
#include "led.h"
#include "button.h"
#include "cli.h"

// We deliberately don't include tusb.h or btstack.h here — they each define
// `hid_report_type_t` and `HID_REPORT_TYPE_*` and including both in one TU
// is a hard error. Forward-declare the real underlying functions we use.
// tusb_init() is a macro and tud_task() is a static inline; their concrete
// implementations are tusb_rhport_init() and tud_task_ext().
extern bool tusb_rhport_init(uint8_t rhport, const void *rh_init);
extern void tud_task_ext(uint32_t timeout_ms, bool in_isr);
extern void btstack_run_loop_execute(void);

// ---- Boot mode (decided at init from flash config byte) ----
typedef enum {
    BOOT_MODE_RICH = 0x00,
    BOOT_MODE_SIMPLE = 0x01,
} boot_mode_t;

static boot_mode_t g_boot_mode = BOOT_MODE_RICH;

// Visible to usb_descriptors.c so it can pick the right descriptor set.
boot_mode_t boot_mode_get(void) { return g_boot_mode; }

// Forward declaration — definition at end of file.
static void pairing_open_both(void);

// ---- Boot-stage LED diagnostic ----
// Pulses LED `n` times (200ms period) then pauses 800ms. Watch the count to
// see how far init progressed:
//   1 = after cyw43_arch_init           (radio chip + LED accessible)
//   2 = after multicore_launch_core1    (USB task running on core1)
//   3 = after bt_bonds_init             (flash slot table loaded)
//   4 = after bt_init                   (BTstack subsystems up, HCI power on queued)
//   5 = after bt_classic_hid_init       (Classic HID host registered)
//   6 = after bt_ble_hogp_init          (BLE HOGP central registered)
//   7 = entered btstack_run_loop_execute (from here, normal LED FSM takes over)
//   Solid stuck = halt at that stage. Cyclic reset = something later faults.
#define DIAG_BOOT_STAGES 0
#if DIAG_BOOT_STAGES
static void diag_stage(int n) {
    for (int i = 0; i < n; i++) {
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 1);
        sleep_ms(100);
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, 0);
        sleep_ms(100);
    }
    sleep_ms(800);
}
#else
#define diag_stage(n) ((void) 0)
#endif

// ---- core1: USB device task ----
static void core1_entry(void) {
    // Allow core0 to safely run flash_range_erase/program via flash_safe_execute.
    // Without this, a flash op on core0 would fault core1 (it's XIP'd from flash).
    flash_safe_execute_core_init();
    tusb_rhport_init(0, NULL);
    while (true) {
        tud_task_ext(UINT32_MAX, false);
        // tud_task_ext blocks internally on USB IRQ events; no sleep needed.
    }
}

// ---- core0: BTstack + everything else ----
int main(void) {
    stdio_init_all();   // no-op for USB/UART since we disabled them in CMake

    // Validate reserved flash sector + read boot mode from flash.
    flash_store_init();
    persistent_storage_t ps;
    flash_store_read(&ps);
    g_boot_mode = (ps.boot_mode == 0x01) ? BOOT_MODE_SIMPLE : BOOT_MODE_RICH;

    // Bring up CYW43 in BT-only mode (no WiFi country/init).
    if (cyw43_arch_init() != 0) {
        // LED stays off; nothing we can do. Halt.
        while (1) tight_loop_contents();
    }
    diag_stage(1);

    // Hand USB off to core1. From this point core1 owns tud_task().
    multicore_launch_core1(core1_entry);
    diag_stage(2);

    // Slot identity table needs to be in RAM before BT comes up — the
    // HCI_STATE_WORKING handler reaches into it to issue directed reconnects.
    bt_bonds_init();
    diag_stage(3);

    // BTstack bring-up (Classic + BLE). Powers controller on asynchronously;
    // HCI_STATE_WORKING fires later from the run loop.
    if (!bt_init()) {
        while (1) tight_loop_contents();
    }
    diag_stage(4);

    // HID host (Classic) + HOGP central (BLE) — register handlers before
    // entering the run loop so they catch post-power-on events.
    bt_classic_hid_init();
    diag_stage(5);
    bt_ble_hogp_init();
    diag_stage(6);

    // UX layer: LED rhythm + BOOTSEL button.
    led_init();
    led_set_state(LED_STATE_SCANNING);
    diag_stage(7);

    static const button_callbacks_t btn_cbs = {
        .on_wake          = bt_bonds_reconnect_all,
        .on_pairing_open  = pairing_open_both,
        .on_factory_reset = bt_bonds_factory_reset,
    };
    (void) btn_cbs;
    // button_init(&btn_cbs);   // TEMP DISABLED: BOOTSEL-vs-core1 race not yet resolved.
                                // Use `btb pair` / `btb clearall` over CDC instead.

    // CLI is CDC-backed; Simple mode doesn't expose CDC.
    if (g_boot_mode == BOOT_MODE_RICH) cli_init();

    // Enter the BTstack run loop. Never returns. All further work happens
    // via packet handlers, timers, and data sources registered above.
    btstack_run_loop_execute();
    return 0;
}

// Open both Classic + BLE pairing windows simultaneously (button 3s-hold).
static void pairing_open_both(void) {
    bt_classic_hid_open_pairing(30000);
    bt_ble_hogp_open_pairing(30000);
}
