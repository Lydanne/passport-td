#include "movement_idle.h"

void movement_idle_update(movement_idle_t *idle, int64_t now_us)
{
    int64_t inactive_us = now_us - idle->last_input_us;
    if (idle->pressed) {
        return;
    }
    if (inactive_us >= MOVEMENT_SLEEP_AFTER_US) {
        idle->screen = MOVEMENT_SCREEN_OFF;
    } else if (inactive_us >= MOVEMENT_DIM_AFTER_US) {
        idle->screen = MOVEMENT_SCREEN_DIM;
    } else {
        idle->screen = MOVEMENT_SCREEN_BRIGHT;
    }
}

movement_key_action_t movement_idle_key(movement_idle_t *idle, unsigned button,
                                        movement_key_event_t event, int64_t at_us)
{
    uint32_t bit = UINT32_C(1) << button;
    if (event == MOVEMENT_KEY_PRESS) {
        if (idle->pressed & bit) {
            return MOVEMENT_KEY_NONE;
        }
        if (idle->screen == MOVEMENT_SCREEN_OFF) {
            // Consume the entire wake gesture, including its long press and release.
            idle->consumed |= bit;
        } else {
            idle->consumed &= ~bit;
        }
        idle->pressed |= bit;
        idle->last_input_us = at_us;
        idle->screen = MOVEMENT_SCREEN_BRIGHT;
        return MOVEMENT_KEY_NONE;
    }
    if (!(idle->pressed & bit)) {
        return MOVEMENT_KEY_NONE;
    }
    idle->last_input_us = at_us;
    if (event == MOVEMENT_KEY_RELEASE) {
        idle->pressed &= ~bit;
        return idle->consumed & bit ? MOVEMENT_KEY_NONE : MOVEMENT_KEY_SHORT_ACTION;
    }
    if (idle->consumed & bit) {
        return MOVEMENT_KEY_NONE;
    }
    idle->consumed |= bit;
    return MOVEMENT_KEY_LONG_ACTION;
}
