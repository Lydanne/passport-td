#pragma once

#include <stdint.h>

// Queue feedback from the app task. Zero volume leaves the speaker silent.
void movement_sound_saved(uint8_t volume);
void movement_sound_blocked(uint8_t volume);
