#pragma once

#include "movement_log.h"

enum { MOVEMENT_PHONE_TIME_MAX_DIGITS = 13 };

typedef struct {
    uint32_t stamp;
    int64_t started_at_us;
} movement_clock_sample_t;

// The phone sends civil milliseconds since 2020-01-01 as decimal digits.
bool movement_clock_parse(const char *data, size_t length, int64_t received_at_us,
                          movement_clock_sample_t *sample);
bool movement_clock_at(movement_clock_sample_t sample, int64_t at_us, uint32_t *stamp);
