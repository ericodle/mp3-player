#include "buttons.h"

#define DEBOUNCE_MS 15
#define REPEAT_MS   250

btn_event_t button_update(button_t *b, bool pressed, uint32_t now, uint32_t hold_ms)
{
    if (pressed == b->down) {
        b->t_change = now;
    } else if (now - b->t_change >= DEBOUNCE_MS) {
        b->down = pressed;
        b->t_change = now;
        if (pressed) {
            b->t_down = now;
            b->held = false;
        } else if (!b->held) {
            return BTN_CLICK;
        }
    }
    if (!b->down) return BTN_NONE;
    if (!b->held && now - b->t_down >= hold_ms) {
        b->held = true;
        b->t_repeat = now;
        return BTN_HOLD;
    }
    if (b->held && now - b->t_repeat >= REPEAT_MS) {
        b->t_repeat = now;
        return BTN_REPEAT;
    }
    return BTN_NONE;
}
