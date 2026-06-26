#include "led.h"
#include "pico/cyw43_arch.h"
#include "btstack_run_loop.h"

#define LED_TICK_MS  10

static led_state_t   s_state      = LED_STATE_SCANNING;
static uint32_t      s_tick       = 0;       // ms since state entered
static int32_t       s_blip_until = -1;      // s_tick value at which blip ends, or -1

static btstack_timer_source_t s_timer;

static void apply(bool on) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on ? 1 : 0);
}

// Compute desired LED-on bool for current state + tick.
static bool compute(void) {
    // Activity blip overrides any state — 30ms OFF window starting at blip time.
    if (s_blip_until >= 0 && (int32_t)s_tick < s_blip_until) {
        return false;
    }

    switch (s_state) {
        case LED_STATE_SCANNING:
            // Fast 50% duty, 250ms period (125 on / 125 off).
            return (s_tick % 250) < 125;

        case LED_STATE_CONNECTING:
            // "dum-dum dum-dum": two 80ms pulses 80ms apart, then 600ms off. Period = 920ms.
            {
                uint32_t p = s_tick % 920;
                if (p < 80) return true;     // pulse 1
                if (p < 160) return false;   // gap
                if (p < 240) return true;    // pulse 2
                return false;                // long off
            }

        case LED_STATE_CONNECTED:
        default:
            return true;
    }
}

static void led_tick(btstack_timer_source_t *ts) {
    s_tick += LED_TICK_MS;
    if (s_blip_until >= 0 && (int32_t)s_tick >= s_blip_until) {
        s_blip_until = -1;
    }
    apply(compute());
    btstack_run_loop_set_timer(ts, LED_TICK_MS);
    btstack_run_loop_add_timer(ts);
}

void led_init(void) {
    s_timer.process = led_tick;
    btstack_run_loop_set_timer(&s_timer, LED_TICK_MS);
    btstack_run_loop_add_timer(&s_timer);
}

void led_set_state(led_state_t s) {
    if (s == s_state) return;
    s_state = s;
    s_tick = 0;
    s_blip_until = -1;
}

void led_blip(void) {
    if (s_state != LED_STATE_CONNECTED) return;
    s_blip_until = (int32_t)s_tick + 30;
}
