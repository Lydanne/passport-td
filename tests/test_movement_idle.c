#include "movement_idle.h"

#include <assert.h>
#include <stdio.h>

static void test_home_hold(void)
{
    movement_idle_t idle = {0};
    const unsigned center = 2;
    int64_t at = 1000000;

    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_PRESS, at, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_RELEASE, at + 100000, true) == MOVEMENT_KEY_SHORT_ACTION);
    assert(!movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US));

    at += 2000000;
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_PRESS, at, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_LONG, at + 500000, true) == MOVEMENT_KEY_NONE);
    assert(!movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US - 1));
    // A release just before the deadline goes back once, even if the queue is processed late.
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_RELEASE, at + MOVEMENT_HOME_HOLD_US - 1, true) ==
           MOVEMENT_KEY_LONG_ACTION);
    assert(!movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US));

    at += 2000000;
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_PRESS, at, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_PRESS, at + 1, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_LONG, at + 500000, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US));
    assert(!movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US + 1));
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_RELEASE, at + 1750000, false) == MOVEMENT_KEY_NONE);

    at += 2000000;
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_PRESS, at, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_LONG, at + 500000, true) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_RELEASE, at + MOVEMENT_HOME_HOLD_US, true) ==
           MOVEMENT_KEY_HOME_ACTION);
    assert(!movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US));

    at += 2000000;
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_PRESS, at, false) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_LONG, at + 500000, false) == MOVEMENT_KEY_LONG_ACTION);
    assert(!movement_idle_poll_home(&idle, at + MOVEMENT_HOME_HOLD_US));
    assert(movement_idle_key(&idle, center, MOVEMENT_KEY_RELEASE, at + 1750000, true) == MOVEMENT_KEY_NONE);
}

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
        bool home_hold = key == 2;
        int64_t wake_at = idle.last_input_us + MOVEMENT_SLEEP_AFTER_US;
        movement_idle_update(&idle, wake_at);
        assert(idle.screen == MOVEMENT_SCREEN_OFF);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_PRESS, wake_at, home_hold) == MOVEMENT_KEY_NONE);
        assert(idle.screen == MOVEMENT_SCREEN_BRIGHT);
        // A held or duplicate wake press cannot trigger an action.
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_PRESS, wake_at + 1, home_hold) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_LONG, wake_at + 500000, home_hold) == MOVEMENT_KEY_NONE);
        assert(!movement_idle_poll_home(&idle, wake_at + MOVEMENT_HOME_HOLD_US));
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_RELEASE, wake_at + 1700000, home_hold) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_PRESS, wake_at + 1800000, home_hold) == MOVEMENT_KEY_NONE);
        assert(movement_idle_key(&idle, key, MOVEMENT_KEY_RELEASE, wake_at + 1900000, home_hold) ==
               MOVEMENT_KEY_SHORT_ACTION);
    }

    int64_t at = idle.last_input_us + MOVEMENT_DIM_AFTER_US;
    movement_idle_update(&idle, at);
    assert(idle.screen == MOVEMENT_SCREEN_DIM);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_PRESS, at, false) == MOVEMENT_KEY_NONE);
    // A gesture started while dimmed still acts even when held past the idle timeout.
    movement_idle_update(&idle, at + MOVEMENT_SLEEP_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_BRIGHT);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_LONG, at + MOVEMENT_SLEEP_AFTER_US, false) == MOVEMENT_KEY_LONG_ACTION);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_RELEASE, at + MOVEMENT_SLEEP_AFTER_US + 1, false) == MOVEMENT_KEY_NONE);
    assert(movement_idle_key(&idle, 2, MOVEMENT_KEY_RELEASE, at + MOVEMENT_SLEEP_AFTER_US + 2, false) == MOVEMENT_KEY_NONE);
    movement_idle_update(&idle, idle.last_input_us + MOVEMENT_SLEEP_AFTER_US);
    assert(idle.screen == MOVEMENT_SCREEN_OFF);

    test_home_hold();
    puts("Movement standby, back and home gestures: PASS");
}
