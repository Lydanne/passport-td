#include "movement_heart.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

enum {
    DECIMATE = 4,
    FRAME_SAMPLES = MOVEMENT_HEART_PCM_HZ / MOVEMENT_HEART_ENVELOPE_HZ,
    FRAMES_PER_MINUTE = 60 * MOVEMENT_HEART_ENVELOPE_HZ,
    MIN_LAG = FRAMES_PER_MINUTE / MOVEMENT_HEART_MAX_BPM,
    MAX_LAG = FRAMES_PER_MINUTE / MOVEMENT_HEART_MIN_BPM + 1,
    SLOW_LAG = 120, // Compare against slower periods down to 50 BPM.
    MAX_RATE_DELTA_BPM = 4,
};

typedef struct {
    float b0, b1, b2, a1, a2;
} biquad_t;

// Second-order Butterworth high/low passes at 32 and 120 Hz, at 4 kHz.
static const biquad_t heart_highpass = {0.9650809863f, -1.9301619727f, 0.9650809863f, -1.9289422633f, 0.9313816821f};
static const biquad_t heart_lowpass = {0.0078202080f, 0.0156404161f, 0.0078202080f, -1.7347257688f, 0.7660066009f};
// Narrow Q=20 notches for mains hum at the same sample rate.
static const biquad_t mains_50 = {0.9980423625f, -1.9899314619f, 0.9980423625f, -1.9899314619f, 0.9960847249f};
static const biquad_t mains_60 = {0.9976528144f, -1.9864503918f, 0.9976528144f, -1.9864503918f, 0.9953056288f};

static float filter_sample(const biquad_t *filter, float state[2], float sample)
{
    float output = filter->b0 * sample + state[0];
    state[0] = filter->b1 * sample - filter->a1 * output + state[1];
    state[1] = filter->b2 * sample - filter->a2 * output;
    return output;
}

static float correlation(const int16_t envelope[], unsigned lag, int32_t total_energy)
{
    int32_t cross = 0;
    for (unsigned i = 0; i < MOVEMENT_HEART_WINDOW - lag; ++i) {
        cross += envelope[i] * envelope[i + lag];
    }
    int32_t a_energy = total_energy, b_energy = total_energy;
    for (unsigned i = 0; i < lag; ++i) {
        int a = envelope[MOVEMENT_HEART_WINDOW - 1 - i], b = envelope[i];
        a_energy -= a * a;
        b_energy -= b * b;
    }
    float energy = sqrtf((float)a_energy * (float)b_energy);
    return energy > 0 ? cross / energy : 0;
}

static bool has_heart_sound_pair(const float envelope[], unsigned period)
{
    // Fold whole cycles together so a repeated S1/S2-like pattern survives.
    float cycle[MAX_LAG] = {0};
    for (unsigned i = 0; i + period <= MOVEMENT_HEART_WINDOW; i += period) {
        for (unsigned phase = 0; phase < period; ++phase) {
            cycle[phase] += envelope[i + phase];
        }
    }
    unsigned primary = 0;
    float mean = 0;
    for (unsigned phase = 0; phase < period; ++phase) {
        mean += cycle[phase];
        if (cycle[phase] > cycle[primary]) {
            primary = phase;
        }
    }
    mean /= period;
    float prominence = cycle[primary] - mean;
    unsigned separation = period / 5;
    float trough = cycle[primary];
    for (unsigned offset = 1; offset <= period - separation; ++offset) {
        unsigned phase = (primary + offset) % period;
        float level = cycle[phase];
        trough = fminf(trough, level);
        if (offset < separation || level < mean + 0.20f * prominence ||
            level - trough < 0.18f * prominence ||
            level <= cycle[(phase + period - 1) % period] ||
            level < cycle[(phase + 1) % period]) {
            continue;
        }
        for (unsigned after = offset + 1; after < period; ++after) {
            if (level - cycle[(primary + after) % period] >= 0.18f * prominence) {
                return true;
            }
        }
    }
    return false;
}

static int estimate_window(const movement_heart_detector_t *detector)
{
    const float *envelope = detector->envelope;
    float mean = 0, peak = 0, energy = 0;
    for (unsigned i = 0; i < MOVEMENT_HEART_WINDOW; ++i) {
        float level = envelope[i];
        mean += level;
        peak = fmaxf(peak, level);
        energy += level * level;
    }
    mean /= MOVEMENT_HEART_WINDOW;
    energy /= MOVEMENT_HEART_WINDOW;
    // Reject nearly flat envelopes, clipping and isolated handling transients.
    if (mean < 1.5f || peak > 14 * mean || energy < 1.04f * mean * mean ||
        detector->clipped >= FRAME_SAMPLES) {
        return 0;
    }

    // Bound samples to +/-1024 so every 400-frame sum fits in int32_t.
    // The ESP32-C3 can then correlate with integer multiplies between DMA reads.
    int16_t centered[MOVEMENT_HEART_WINDOW];
    float scale = 1024.0f / peak;
    int32_t total_energy = 0;
    for (unsigned i = 0; i < MOVEMENT_HEART_WINDOW; ++i) {
        int sample = (int)((envelope[i] - mean) * scale);
        centered[i] = (int16_t)sample;
        total_energy += sample * sample;
    }
    float scores[SLOW_LAG + 2];
    for (unsigned lag = MIN_LAG - 1; lag <= SLOW_LAG + 1; ++lag) {
        scores[lag] = correlation(centered, lag, total_energy);
    }
    unsigned best = 0;
    float strength = 0.35f;
    for (unsigned lag = MIN_LAG; lag <= MAX_LAG; ++lag) {
        float score = scores[lag];
        if (score > strength && score > scores[lag - 1] && score >= scores[lag + 1]) {
            best = lag;
            strength = score;
        }
    }
    if (!best) {
        return 0;
    }
    for (unsigned lag = MIN_LAG; lag <= SLOW_LAG; ++lag) {
        float score = scores[lag];
        unsigned nearest_multiple = (lag + best / 2) / best;
        int difference = (int)lag - (int)(nearest_multiple * best);
        if (difference >= -3 && difference <= 3) {
            // A much stronger longer cycle suggests alternating beats or double counting.
            if (nearest_multiple > 1 && score > strength + 0.12f) {
                return 0;
            }
        } else if (score >= strength - 0.06f && score > scores[lag - 1] && score >= scores[lag + 1]) {
            return 0;
        }
    }
    // Interpolate around the maximum to avoid quantizing BPM to whole frames.
    float left = scores[best - 1], right = scores[best + 1];
    float offset = 0.5f * (left - right) / (left - 2 * strength + right);
    int bpm = (int)(FRAMES_PER_MINUTE / (best + offset) + 0.5f);
    if (bpm < MOVEMENT_HEART_MIN_BPM || bpm > MOVEMENT_HEART_MAX_BPM) {
        return 0;
    }
    if (has_heart_sound_pair(envelope, best)) {
        return bpm;
    }
    // A strong period with an obscured second sound can support a rate, but
    // only windows showing the sound pair count toward shape confirmation.
    return strength >= 0.50f ? -bpm : 0;
}

static int confirm_rate(movement_heart_detector_t *detector, int candidate)
{
    detector->rates[detector->next_rate] = candidate;
    detector->next_rate = (detector->next_rate + 1) % MOVEMENT_HEART_RECENT_WINDOWS;
    int bpm = abs(candidate);
    detector->diagnostics.candidate_bpm = (uint8_t)bpm;
    detector->diagnostics.agreeing_windows = 0;
    detector->diagnostics.paired_windows = 0;
    if (!candidate) {
        return 0;
    }
    int sum = 0, agreeing = 0, paired = 0;
    for (unsigned i = 0; i < MOVEMENT_HEART_RECENT_WINDOWS; ++i) {
        int rate = detector->rates[i];
        if (abs(abs(rate) - bpm) <= MAX_RATE_DELTA_BPM) {
            sum += abs(rate);
            ++agreeing;
            paired += rate > 0;
        }
    }
    detector->diagnostics.agreeing_windows = (uint8_t)agreeing;
    detector->diagnostics.paired_windows = (uint8_t)paired;
    if (agreeing < MOVEMENT_HEART_REQUIRED_WINDOWS || paired < MOVEMENT_HEART_REQUIRED_PAIRS) {
        return 0;
    }
    return (sum + agreeing / 2) / agreeing;
}

static void update_meter(movement_heart_detector_t *detector, float frame)
{
    detector->meter_sum += frame;
    if (++detector->meter_frames != MOVEMENT_HEART_ENVELOPE_HZ) {
        return;
    }
    ++detector->diagnostics.seconds;
    detector->diagnostics.input_peak = (uint16_t)detector->meter_peak;
    float mean = detector->meter_sum / MOVEMENT_HEART_ENVELOPE_HZ;
    detector->diagnostics.band_mean = (uint16_t)fminf(mean + 0.5f, UINT16_MAX);
    detector->diagnostics.clipped_samples = (uint16_t)detector->meter_clipped;
    detector->meter_frames = detector->meter_peak = detector->meter_clipped = 0;
    detector->meter_sum = 0;
}

int movement_heart_push(movement_heart_detector_t *detector, const int16_t *pcm, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        int sample = pcm[i];
        unsigned magnitude = (unsigned)abs(sample);
        if (magnitude > detector->meter_peak) {
            detector->meter_peak = magnitude;
        }
        if (magnitude >= 32760) {
            ++detector->clipped;
            ++detector->meter_clipped;
        }
        detector->sample_sum += sample;
        if (++detector->frame_samples % DECIMATE == 0) {
            float filtered = detector->sample_sum / (float)DECIMATE;
            filtered = filter_sample(&heart_highpass, detector->highpass, filtered);
            filtered = filter_sample(&heart_lowpass, detector->lowpass, filtered);
            filtered = filter_sample(&mains_50, detector->notch_50, filtered);
            filtered = filter_sample(&mains_60, detector->notch_60, filtered);
            detector->frame_energy += fabsf(filtered);
            detector->sample_sum = 0;
        }
        if (detector->frame_samples != FRAME_SAMPLES) {
            continue;
        }
        float frame = detector->frame_energy / (FRAME_SAMPLES / DECIMATE);
        update_meter(detector, frame);
        // Smooth the rectified envelope over tens of milliseconds before comparing cycles.
        detector->smoothed[0] += 0.42f * (frame - detector->smoothed[0]);
        detector->smoothed[1] += 0.42f * (detector->smoothed[0] - detector->smoothed[1]);
        detector->envelope[detector->frame_index++] = detector->smoothed[1];
        detector->frame_samples = 0;
        detector->frame_energy = 0;
        if (detector->frame_index == MOVEMENT_HEART_WINDOW) {
            int bpm = confirm_rate(detector, estimate_window(detector));
            detector->frame_index = 0;
            detector->clipped = 0;
            if (bpm) {
                return bpm;
            }
        }
    }
    return 0;
}
