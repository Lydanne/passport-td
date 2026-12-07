#pragma once

#include <stdint.h>

typedef enum {
    MOVEMENT_THEME_PINK,
    MOVEMENT_THEME_DARK,
} movement_theme_t;

typedef struct {
    movement_theme_t theme;
    uint8_t volume;
    uint8_t brightness;
} movement_settings_t;

enum { MOVEMENT_BRIGHTNESS_MIN = 20 };

#define MOVEMENT_SETTINGS_DEFAULT { .theme = MOVEMENT_THEME_PINK, .volume = 70, .brightness = 65 }
