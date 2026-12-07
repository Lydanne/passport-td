#include "movement_idle.h"

#include <assert.h>
#include <stdio.h>

int main(void)
{
    movement_idle_t idle = {0};
    movement_idle_update(&idle, MOVEMENT_DIM_AFTER_US - 1);
    assert(idle.screen == MOVEMENT_SCREEN_BRIGHT);
    movement_idle_update(&idle, MOVEMENT_DIM_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_DIM);
    movement_idle_update(&idle, MOVEMENT_SLEEP_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_OFF);

    for (unsigned key = 0; key < 3; ++key) {
        int64_t wake_at = (key + 1) * (MOVEMENT_SLEEP_AFTER_US + 1000000);
        movement_idle_update(&idle, wake_at);
        assert(idle.screen == MOVEMENT_SCREEN_OFF);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_PRESS, wake_at) == MOVEMENT_KEY_NONE);
        assert(idle.screen == MOVEMENT_SCREEN_BRIGHT);
        // A held or duplicate wake press cannot trigger an action.
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_PRESS, wake_at + 1) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_LONG, wake_at + 500000) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_RELEASE, wake_at + 600000) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_PRESS, wake_at + 700000) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_RELEASE, wake_at + 800000) == MOVEMENT_KEY_SHORT_ACTION);
    }

    int64_t at = idle.last_input_us + MOVEMENT_DIM_AFTER_US;
    movement_idle_update(&idle, at);
    assert(idle.screen == MOVEMENT_SCREEN_DIM);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_PRESS, at) == MOVEMENT_KEY_NONE);
    // A gesture started while dimmed still acts even when held past the idle timeout.
    movement_idle_update(&idle, at + MOVEMENT_SLEEP_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_BRIGHT);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_LONG, at + MOVEMENT_SLEEP_AFTER_US) == MOVEMENT_KEY_LONG_ACTION);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_RELEASE, at + MOVEMENT_SLEEP_AFTER_US + 1) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_RELEASE, at + MOVEMENT_SLEEP_AFTER_US + 2) == MOVEMENT_KEY_NONE);
    movement_idle_update(&idle, idle.last_input_us + MOVEMENT_SLEEP_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_OFF);

    puts("Movement standby and wake gestures: PASS");
}
