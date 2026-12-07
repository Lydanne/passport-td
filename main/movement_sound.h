#pragma once

#include "movement_heart.h"

#include <stdbool.h>
#include <stdint.h>

// Queue feedback from the app task. Zero volume leaves the speaker silent.
void movement_sound_saved(uint8_t volume);
void movement_sound_blocked(uint8_t volume);

enum {
    MOVEMENT_HEART_PENDING = 0,
    MOVEMENT_HEART_NO_SIGNAL = -1,
    MOVEMENT_HEART_AUDIO_ERROR = -2,
};

// Called by the app task. The same worker owns capture and tone playback.
bool movement_sound_start_heart_check(void);
void movement_sound_cancel_heart_check(void);
movement_heart_diagnostics_t movement_sound_heart_diagnostics(void);
// Take the result once. Positive values are estimated BPM.
int movement_sound_take_heart_result(void);
