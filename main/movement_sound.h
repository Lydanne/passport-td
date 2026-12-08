#pragma once

#include "movement_heart.h"

#include <stdbool.h>
#include <stdint.h>

// Queue feedback from the app task. Zero volume leaves the speaker silent.
void movement_sound_saved(uint8_t volume);
void movement_sound_blocked(uint8_t volume);

typedef enum {
    MOVEMENT_SOUND_HEART_IDLE,
    MOVEMENT_SOUND_HEART_RUNNING,
    MOVEMENT_SOUND_HEART_STOPPING,
    MOVEMENT_SOUND_HEART_ERROR,
} movement_sound_heart_state_t;

typedef struct {
    int64_t at_us;
    uint8_t bpm;
    bool suspected_movement;
} movement_heart_estimate_t;

// Called by the app task. The same worker owns capture and tone playback.
void movement_sound_set_heart_movement_min_bpm(uint8_t minimum_bpm);
bool movement_sound_start_heart_check(int64_t deadline_us);
void movement_sound_cancel_heart_check(void);
void movement_sound_heart_stopped(uint8_t volume);
void movement_sound_clear_heart_signal(void);
movement_sound_heart_state_t movement_sound_heart_state(void);
movement_heart_diagnostics_t movement_sound_heart_diagnostics(void);
void movement_sound_heart_waveform(movement_heart_waveform_t *waveform);
bool movement_sound_take_heart_estimate(movement_heart_estimate_t *estimate);
