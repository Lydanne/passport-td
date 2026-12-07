#pragma once

#include <stddef.h>
#include <stdint.h>

enum {
    MOVEMENT_HEART_PCM_HZ = 16000,
    MOVEMENT_HEART_ENVELOPE_HZ = 100,
    MOVEMENT_HEART_WINDOW = 4 * MOVEMENT_HEART_ENVELOPE_HZ,
    MOVEMENT_HEART_MIN_BPM = 115,
    MOVEMENT_HEART_MAX_BPM = 190,
    MOVEMENT_HEART_RECENT_WINDOWS = 4,
    MOVEMENT_HEART_CAPTURE_SECONDS = 24,
    MOVEMENT_HEART_REQUIRED_WINDOWS = 3,
    MOVEMENT_HEART_REQUIRED_PAIRS = 2,
    MOVEMENT_LEGACY_HEART_CAPACITY = 24,
    MOVEMENT_HEART_HISTORY_ROWS = 6,
};

typedef struct {
    uint16_t seconds;
    uint16_t input_peak, band_mean, clipped_samples;
    uint8_t candidate_bpm, agreeing_windows, paired_windows;
} movement_heart_diagnostics_t;

typedef struct {
    float highpass[2];
    float lowpass[2];
    float notch_50[2];
    float notch_60[2];
    float smoothed[2];
    float envelope[MOVEMENT_HEART_WINDOW];
    float frame_energy;
    int32_t sample_sum;
    unsigned frame_samples;
    unsigned frame_index;
    unsigned clipped;
    int rates[MOVEMENT_HEART_RECENT_WINDOWS];
    unsigned next_rate;
    movement_heart_diagnostics_t diagnostics;
    unsigned meter_frames, meter_peak, meter_clipped;
    float meter_sum;
} movement_heart_detector_t;

// Initialize the detector to zero before each session. A positive experimental
// rate estimate ends the session. Zero means keep sampling.
int movement_heart_push(movement_heart_detector_t *detector, const int16_t *pcm, size_t count);
