#include "movement_heart.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef enum { SILENCE, TONE, SINGLE_PULSE, PAIRED_PULSES, CLIPPED } signal_t;

static double pulse(double time, double duration, double hz, double amplitude)
{
    const double turn = 6.283185307179586;
    if (time < 0 || time >= duration) {
        return 0;
    }
    double window = 0.5 * (1 - cos(turn * time / duration));
    return amplitude * window * sin(turn * hz * time);
}

static int feed(movement_heart_detector_t *detector, unsigned seconds, int bpm, signal_t signal)
{
    int16_t chunk[137];
    unsigned total = seconds * MOVEMENT_HEART_PCM_HZ;
    uint32_t noise = 129;
    for (unsigned base = 0; base < total; base += 137) {
        unsigned count = total - base < 137 ? total - base : 137;
        for (unsigned i = 0; i < count; ++i) {
            double time = (double)(base + i) / MOVEMENT_HEART_PCM_HZ;
            double phase = fmod(time, 60.0 / bpm);
            double value = 0;
            switch (signal) {
            case SILENCE:
                break;
            case TONE:
                value = 2500 * sin(6.283185307179586 * 60 * time);
                break;
            case SINGLE_PULSE:
                value = pulse(phase, 0.038, 52, 2600);
                break;
            case PAIRED_PULSES:
                noise = noise * UINT32_C(1664525) + UINT32_C(1013904223);
                value = pulse(phase, 0.050, 52, 2600) + pulse(phase - 0.135, 0.032, 78, 1800) +
                        ((int)(noise >> 24) - 128);
                break;
            case CLIPPED:
                value = phase < 0.04 ? INT16_MAX : pulse(phase - 0.135, 0.032, 78, 1800);
                break;
            }
            chunk[i] = (int16_t)value;
        }
        int result = movement_heart_push(detector, chunk, count);
        if (result) {
            return result;
        }
    }
    return 0;
}

static void test_stable_estimates(void)
{
    const int rates[] = {118, 145, 184};
    for (unsigned i = 0; i < sizeof(rates) / sizeof(rates[0]); ++i) {
        movement_heart_detector_t detector = {0};
        int result = feed(&detector, 12, rates[i], PAIRED_PULSES);
        assert(result > 0 && abs(result - rates[i]) <= 2);
        assert(detector.diagnostics.seconds == 12 && detector.diagnostics.input_peak > 1000);
        assert(detector.diagnostics.band_mean > 0 && !detector.diagnostics.clipped_samples);
        assert(abs(detector.diagnostics.candidate_bpm - rates[i]) <= 2);
        assert(detector.diagnostics.agreeing_windows >= MOVEMENT_HEART_REQUIRED_WINDOWS);
        assert(detector.diagnostics.paired_windows >= MOVEMENT_HEART_REQUIRED_PAIRS);
    }
}

static void test_non_qualifying_signals(void)
{
    const signal_t rejected[] = {SILENCE, TONE, SINGLE_PULSE, CLIPPED};
    for (unsigned i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        movement_heart_detector_t detector = {0};
        assert(feed(&detector, 24, 150, rejected[i]) == 0);
    }
    movement_heart_detector_t detector = {0};
    assert(feed(&detector, 24, 75, PAIRED_PULSES) == 0);
}

static void test_stability_resets(void)
{
    movement_heart_detector_t detector = {0};
    assert(feed(&detector, 8, 145, PAIRED_PULSES) == 0);
    assert(feed(&detector, 8, 145, SILENCE) == 0);
    assert(feed(&detector, 8, 145, PAIRED_PULSES) == 0);
    assert(feed(&detector, 4, 160, PAIRED_PULSES) == 0);
    assert(abs(feed(&detector, 8, 160, PAIRED_PULSES) - 160) <= 2);
}

static void test_meter_uses_completed_seconds(void)
{
    static int16_t samples[MOVEMENT_HEART_PCM_HZ];
    movement_heart_detector_t detector = {0};
    samples[100] = INT16_MIN;
    samples[120] = INT16_MAX;
    assert(movement_heart_push(&detector, samples, MOVEMENT_HEART_PCM_HZ / 2) == 0);
    assert(detector.diagnostics.seconds == 0);
    assert(movement_heart_push(&detector, samples + MOVEMENT_HEART_PCM_HZ / 2, MOVEMENT_HEART_PCM_HZ / 2) == 0);
    assert(detector.diagnostics.seconds == 1 && detector.diagnostics.input_peak == 32768);
    assert(detector.diagnostics.clipped_samples == 2 && detector.diagnostics.band_mean > 0);
    samples[100] = samples[120] = 0;
    assert(movement_heart_push(&detector, samples, MOVEMENT_HEART_PCM_HZ) == 0);
    assert(detector.diagnostics.seconds == 2 && detector.diagnostics.input_peak == 0);
    assert(detector.diagnostics.clipped_samples == 0);
}

int main(void)
{
    test_stable_estimates();
    test_non_qualifying_signals();
    test_stability_resets();
    test_meter_uses_completed_seconds();
    puts("Experimental heart estimates, artifact rejection, stability and signal diagnostics: PASS");
}
