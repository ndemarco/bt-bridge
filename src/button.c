#include "button.h"
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "hardware/sync.h"
#include "hardware/structs/ioqspi.h"
#include "hardware/structs/sio.h"
#include "btstack_run_loop.h"

// Poll every 50ms — fast enough for human interaction, slow enough that
// the per-tick core1 lockout (~60us) is negligible (~0.1% USB blocking).
#define POLL_MS              50
#define DEBOUNCE_MS          60
#define LONG_HOLD_MS         3000
#define RESET_TAP_COUNT      5
#define RESET_WINDOW_MS      3000

static const button_callbacks_t *s_cb;
static btstack_timer_source_t s_timer;

// Sample state
static bool     s_last_raw      = false;
static uint32_t s_last_change   = 0;
static bool     s_pressed       = false;  // debounced
static uint32_t s_press_started = 0;
static bool     s_long_fired    = false;

// 5-tap counter
static uint8_t  s_tap_count       = 0;
static uint32_t s_first_tap_at    = 0;
static bool     s_reset_armed     = true;

static uint32_t s_now = 0;  // synthesised ms counter ticking with POLL_MS

// Read BOOTSEL by temporarily flipping the QSPI CS into input mode.
// Flash access is disabled during the read, so core1 (which XIPs from flash)
// MUST be locked out for the duration — otherwise it fetches garbage opcodes.
// Both cores enabled as lockout victims by *_core_init in main / core1_entry.
// __not_in_flash_func keeps this routine itself in SRAM.
static bool __not_in_flash_func(read_bootsel_unsafe)(void) {
    const uint CS_PIN_INDEX = 1;
    uint32_t flags = save_and_disable_interrupts();
    hw_write_masked(&ioqspi_hw->io[CS_PIN_INDEX].ctrl,
                    GPIO_OVERRIDE_LOW << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
    for (volatile int i = 0; i < 1000; i++) { }
    bool button_state = !(sio_hw->gpio_hi_in & (1u << CS_PIN_INDEX));
    hw_write_masked(&ioqspi_hw->io[CS_PIN_INDEX].ctrl,
                    GPIO_OVERRIDE_NORMAL << IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_LSB,
                    IO_QSPI_GPIO_QSPI_SS_CTRL_OEOVER_BITS);
    restore_interrupts(flags);
    return button_state;
}

static bool read_bootsel(void) {
    multicore_lockout_start_blocking();
    bool b = read_bootsel_unsafe();
    multicore_lockout_end_blocking();
    return b;
}

static void on_press_edge(void) {
    // Wake fires unconditionally on every debounced press.
    if (s_cb && s_cb->on_wake) s_cb->on_wake();

    // 5-tap reset window.
    if (s_tap_count == 0 || (s_now - s_first_tap_at) > RESET_WINDOW_MS) {
        s_tap_count = 1;
        s_first_tap_at = s_now;
        s_reset_armed = true;
    } else {
        s_tap_count++;
        if (s_reset_armed && s_tap_count >= RESET_TAP_COUNT) {
            if (s_cb && s_cb->on_factory_reset) s_cb->on_factory_reset();
            s_reset_armed = false;   // disarm until idle window expires
        }
    }
}

static void on_release_edge(void) {
    s_long_fired = false;
}

static void tick(btstack_timer_source_t *ts) {
    s_now += POLL_MS;

    bool raw = read_bootsel();
    if (raw != s_last_raw) {
        s_last_raw = raw;
        s_last_change = s_now;
    }

    // Debounce
    if ((s_now - s_last_change) >= DEBOUNCE_MS && s_last_raw != s_pressed) {
        s_pressed = s_last_raw;
        if (s_pressed) {
            s_press_started = s_now;
            on_press_edge();
        } else {
            on_release_edge();
        }
    }

    // Long-hold detection while pressed (one-shot)
    if (s_pressed && !s_long_fired && (s_now - s_press_started) >= LONG_HOLD_MS) {
        s_long_fired = true;
        if (s_cb && s_cb->on_pairing_open) s_cb->on_pairing_open();
    }

    // Reset 5-tap counter if window has lapsed
    if (s_tap_count > 0 && (s_now - s_first_tap_at) > RESET_WINDOW_MS) {
        s_tap_count = 0;
        s_reset_armed = true;
    }

    btstack_run_loop_set_timer(ts, POLL_MS);
    btstack_run_loop_add_timer(ts);
}

void button_init(const button_callbacks_t *cbs) {
    s_cb = cbs;
    s_timer.process = tick;
    btstack_run_loop_set_timer(&s_timer, POLL_MS);
    btstack_run_loop_add_timer(&s_timer);
}
