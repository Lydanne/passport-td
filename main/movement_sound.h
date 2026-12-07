#pragma once

#include <stdint.h>

// Queue one confirmation tone after a record is saved. Zero volume is silent.
void movement_sound_saved(uint8_t volume);
