#include "movement_clock.h"

bool movement_clock_parse(const char *data, size_t length, int64_t received_at_us,
                          movement_clock_sample_t *sample)
{
    if (!length || length > MOVEMENT_PHONE_TIME_MAX_DIGITS || received_at_us < 0) {
        return false;
    }

    uint64_t milliseconds = 0;
    for (size_t i = 0; i < length; ++i) {
        if (data[i] < '0' || data[i] > '9') {
            return false;
        }
        milliseconds = milliseconds * 10 + (unsigned)(data[i] - '0');
    }
    uint64_t stamp = milliseconds / 1000;
    if (stamp > UINT32_MAX || !movement_stamp_valid((uint32_t)stamp)) {
        return false;
    }

    // Align the monotonic anchor to the beginning of the reported second.
    sample->stamp = (uint32_t)stamp;
    sample->started_at_us = received_at_us - (int64_t)(milliseconds % 1000) * 1000;
    return true;
}

bool movement_clock_at(movement_clock_sample_t sample, int64_t at_us, uint32_t *stamp)
{
    if (at_us < sample.started_at_us) {
        return false;
    }
    uint64_t elapsed_us = (uint64_t)at_us - (uint64_t)sample.started_at_us;
    uint64_t current = sample.stamp + elapsed_us / UINT64_C(1000000);
    if (current > UINT32_MAX || !movement_stamp_valid((uint32_t)current)) {
        return false;
    }
    *stamp = (uint32_t)current;
    return true;
}
