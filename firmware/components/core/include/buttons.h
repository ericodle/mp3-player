// Debounce and press/hold detection for one button, polled every few ms.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { BTN_NONE, BTN_CLICK, BTN_HOLD, BTN_REPEAT } btn_event_t;
typedef struct { bool down, held; uint32_t t_change, t_down, t_repeat; } button_t;

// BTN_CLICK fires on release, BTN_HOLD once after hold_ms, then BTN_REPEAT.
btn_event_t button_update(button_t *b, bool pressed, uint32_t now_ms, uint32_t hold_ms);
