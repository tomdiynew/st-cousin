#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "freertos/FreeRTOS.h"

/* Four front keys: OK (BOARD_BTN, also BOOT) and left / right / back.
 * OK: short press (reported at release), long press (fires while still held, after BUTTON_LONG_MS).
 * Left / right / back: one event per press.
 * Games use the raw OK edges (BUTTON_DOWN / BUTTON_UP, no delay), button_held_ms() and button_is_down(). */

#define BUTTON_LONG_MS   1000

typedef enum {
    BUTTON_NONE = 0,
    BUTTON_DOWN,
    BUTTON_UP,
    BUTTON_SHORT,
    BUTTON_LONG,
    BUTTON_LEFT,  // one event per press
    BUTTON_RIGHT,
    BUTTON_BACK,
} button_event_t;

/* Configure the pin and start the polling task */
void button_init(void);

/* Next event, waiting up to `timeout` ticks (0 = just check); BUTTON_NONE if there is none */
button_event_t button_get(TickType_t timeout);

/* Drop queued events, and ignore the press in progress (if any) until the key is released */
void button_flush(void);

/* How long the key has been held down, 0 when up (or when the press is being ignored) */
uint32_t button_held_ms(void);

/* Is the key down right now (debounced)? BUTTON_LEFT / BUTTON_RIGHT / BUTTON_BACK, anything else = OK */
bool button_is_down(button_event_t key);
