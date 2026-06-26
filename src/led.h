// 4-state LED rhythm FSM. Driven by a BTstack run-loop timer firing every
// LED_TICK_MS. The LED is the onboard green LED on the CYW43 chip (Pico W).
//
// States (spec §6):
//   SCANNING/PAIRING : fast 50% duty flash
//   CONNECTING       : "dum-dum" double-pulse, pause, repeat
//   CONNECTED        : solid ON
//   (transient)      : activity blip — solid ON → 30ms OFF → solid ON
//
// Other modules set the steady-state via led_set_state(); transient activity
// blips via led_blip().

#ifndef BT_BRIDGE_LED_H
#define BT_BRIDGE_LED_H

typedef enum {
    LED_STATE_SCANNING = 0,
    LED_STATE_CONNECTING,
    LED_STATE_CONNECTED,
} led_state_t;

// Register a 10ms run-loop timer. Call after btstack_run_loop is initialized
// (i.e. after bt_init).
void led_init(void);

void led_set_state(led_state_t s);

// Fire a one-shot 30ms inversion blip on top of current state. No-op if not
// currently in CONNECTED state (blips don't make sense during connect/scan
// — those rhythms are busy enough).
void led_blip(void);

#endif // BT_BRIDGE_LED_H
