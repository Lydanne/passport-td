#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    MOVEMENT_HEART_PCM_HZ = 16000,
    MOVEMENT_HEART_ENVELOPE_HZ = 100,
    MOVEMENT_HEART_WINDOW_SECONDS = 4,
    MOVEMENT_HEART_WINDOW = MOVEMENT_HEART_WINDOW_SECONDS * MOVEMENT_HEART_ENVELOPE_HZ,
    MOVEMENT_HEART_ANALYSIS_INTERVAL_SECONDS = 1,
    MOVEMENT_HEART_ANALYSIS_FRAMES = MOVEMENT_HEART_ANALYSIS_INTERVAL_SECONDS * MOVEMENT_HEART_ENVELOPE_HZ,
    MOVEMENT_HEART_WINDOW_TRACKS = MOVEMENT_HEART_WINDOW / MOVEMENT_HEART_ANALYSIS_FRAMES,
    MOVEMENT_HEART_MIN_BPM = 115,
    MOVEMENT_HEART_MAX_BPM = 190,
    MOVEMENT_HEART_RECENT_WINDOWS = 4,
    MOVEMENT_HEART_REQUIRED_WINDOWS = 3,
    MOVEMENT_HEART_REQUIRED_CLEAR_WINDOWS = 2,
    MOVEMENT_HEART_REQUIRED_PAIRS = 2,
    MOVEMENT_LEGACY_HEART_CAPACITY = 24,
    MOVEMENT_HEART_HISTORY_ROWS = 6,
    MOVEMENT_HEART_TREND_POINTS = 12,
    MOVEMENT_HEART_SESSION_MINUTES = 60,
    MOVEMENT_HEART_RECORD_INTERVAL_SECONDS = 60,
    MOVEMENT_HEART_WAVEFORM_HZ = 20,
    MOVEMENT_HEART_WAVEFORM_SECONDS = 8,
    MOVEMENT_HEART_WAVEFORM_POINTS = MOVEMENT_HEART_WAVEFORM_HZ * MOVEMENT_HEART_WAVEFORM_SECONDS,
};

typedef struct {
    int64_t end_us, next_record_us, paused_us;
} movement_heart_session_t;

// The session clock is monotonic. A disabled or expired session has zero minutes left.
void movement_heart_session_begin(movement_heart_session_t *session, int64_t now_us);
bool movement_heart_session_pause(movement_heart_session_t *session, int64_t now_us);
void movement_heart_session_resume(movement_heart_session_t *session, int64_t now_us);
unsigned movement_heart_session_seconds_left(const movement_heart_session_t *session, int64_t now_us);
// Limit regular BPM records without delaying individual movement candidates.
bool movement_heart_session_record_estimate(movement_heart_session_t *session, int64_t at_us,
                                           bool suspected_movement);

typedef struct {
    unsigned analyzed_windows;
    uint16_t seconds;
    uint16_t input_peak, band_mean, clipped_samples;
    uint8_t candidate_bpm, stable_bpm, agreeing_windows, paired_windows;
    uint8_t inferred_beats;
} movement_heart_diagnostics_t;

typedef struct {
    uint16_t heart_band, low_band;
} movement_heart_wave_point_t;

typedef struct {
    movement_heart_wave_point_t points[MOVEMENT_HEART_WAVEFORM_POINTS];
    unsigned count;
} movement_heart_waveform_t;

typedef struct {
    uint8_t bpm;
    bool paired;
    bool clear_pair;
} movement_heart_candidate_t;

typedef struct {
    float highpass[2];
    float lowpass[2];
    float notch_50[2];
    float notch_60[2];
    float smoothed[2];
    float smoothed_difference[2];
    float envelope[MOVEMENT_HEART_WINDOW];
    uint8_t band_shape[MOVEMENT_HEART_WINDOW];
    float frame_energy, frame_difference, previous_band_sample;
    int32_t sample_sum;
    unsigned frame_samples;
    unsigned frame_index;
    unsigned clipped_by_interval[MOVEMENT_HEART_WINDOW_TRACKS];
    unsigned clip_slot;
    movement_heart_candidate_t candidates[MOVEMENT_HEART_RECENT_WINDOWS * MOVEMENT_HEART_WINDOW_TRACKS];
    unsigned next_candidate, missed_candidates;
    movement_heart_diagnostics_t diagnostics;
    bool suspected_movement;
    unsigned meter_frames, meter_peak, meter_clipped;
    float meter_sum;
    movement_heart_waveform_t waveform;
    movement_heart_wave_point_t wave_peak;
    unsigned wave_next, wave_frames;
    struct {
        float dc, lowpass, low_sum, residual_sum, baseline;
        unsigned baseline_frames, event_frames, dominant_frames, quiet_frames;
        bool frame_clipped, event_clipped;
    } motion;
} movement_heart_detector_t;

// Initialize the detector to zero before starting capture. Process every sample
// and return the latest confirmed BPM in the block, or zero if there was none.
int movement_heart_push(movement_heart_detector_t *detector, const int16_t *pcm, size_t count);
// Reconfirm the rhythm after missing samples while retaining the waveform and counters.
void movement_heart_reset_analysis(movement_heart_detector_t *detector);
bool movement_heart_take_suspected_movement(movement_heart_detector_t *detector);
// Copy the most recent measured peaks in time order, oldest first.
void movement_heart_copy_waveform(const movement_heart_detector_t *detector, movement_heart_waveform_t *waveform);
