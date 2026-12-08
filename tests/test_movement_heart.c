#include "movement_heart.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

typedef enum {
    SILENCE, TONE, SINGLE_PULSE, ISOLATED_PAIR, PAIRED_PULSES, JITTERED_PAIRS,
    PAIRED_PULSES_WEAK_SECOND, QUIET_PAIRED_PULSES, PAIRED_PULSES_WITH_MOTION,
    PAIRED_PULSES_WITH_CLIP, CLIPPED, MISSING_ONE_OF_FIVE, MISSING_ALTERNATE,
    WEAK_ALTERNATE, NOISY_GAP, NOISY_GAP_WITH_SPIKE, SLOW_PAIRS_NEAR_HALF_PERIOD, SLOW_PAIRS_WITH_ECHO,
} signal_t;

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
    static const double beat_delays[] = {0.15, 0.72, 0.48, 0.04, 0.94, 0.71, 0.36, 0.16,
                                         0.35, 0.89, 0.45, 0.64, 0.07, 0.77, 0.28, 0.13,
                                         0.04, 0.50, 0.31, 0.81, 0.33, 0.57, 0.71, 0.09,
                                         0.29, 0.49, 0.46, 0.91, 0.61, 0.36, 0.68, 0.14};
    int16_t chunk[137];
    unsigned total = seconds * MOVEMENT_HEART_PCM_HZ;
    uint32_t noise = 129;
    int estimate = 0;
    for (unsigned base = 0; base < total; base += 137) {
        unsigned count = total - base < 137 ? total - base : 137;
        for (unsigned i = 0; i < count; ++i) {
            double time = (double)(base + i) / MOVEMENT_HEART_PCM_HZ;
            const double period = 60.0 / bpm;
            double phase = fmod(time, period);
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
            case ISOLATED_PAIR:
                value = pulse(time - 2.5, 0.050, 52, 2600) + pulse(time - 2.635, 0.032, 78, 1800);
                break;
            case PAIRED_PULSES:
            case JITTERED_PAIRS:
            case PAIRED_PULSES_WEAK_SECOND:
            case QUIET_PAIRED_PULSES:
            case PAIRED_PULSES_WITH_MOTION:
            case PAIRED_PULSES_WITH_CLIP:
            case MISSING_ONE_OF_FIVE:
            case MISSING_ALTERNATE:
            case WEAK_ALTERNATE:
            case NOISY_GAP:
            case NOISY_GAP_WITH_SPIKE:
            case SLOW_PAIRS_WITH_ECHO:
            case SLOW_PAIRS_NEAR_HALF_PERIOD: {
                unsigned beat = (unsigned)(time / period);
                if (signal == JITTERED_PAIRS) {
                    phase -= 0.045 * beat_delays[beat % (sizeof(beat_delays) / sizeof(beat_delays[0]))];
                }
                noise = noise * UINT32_C(1664525) + UINT32_C(1013904223);
                double second_amplitude = signal == PAIRED_PULSES_WEAK_SECOND ? 780 : 1800;
                double second_delay = signal == SLOW_PAIRS_NEAR_HALF_PERIOD ? 0.370 : 0.135;
                double strength = signal == WEAK_ALTERNATE && beat % 2 ? 0.30 : 1;
                if ((signal == MISSING_ONE_OF_FIVE && beat % 5 == 0) ||
                    (signal == MISSING_ALTERNATE && beat % 2 == 0) ||
                    (signal == NOISY_GAP && time >= 10 && time < 15) ||
                    (signal == NOISY_GAP_WITH_SPIKE && time >= 66)) {
                    strength = 0;
                }
                if (signal == SLOW_PAIRS_WITH_ECHO) {
                    second_delay = bpm == 80 ? 0.50 * period : 0.54 * period;
                    second_amplitude = 1560;
                }
                value = strength * (pulse(phase, 0.050, 52, 2600) +
                                    pulse(phase - second_delay, 0.032, 78, second_amplitude));
                double background = (int)(noise >> 24) - 128;
                if (signal == SLOW_PAIRS_WITH_ECHO) {
                    double delay = bpm == 80 ? 0.080 : 0.100;
                    value += 0.65 * (pulse(phase - delay, 0.050, 52, 2600) +
                                     pulse(phase - delay - second_delay, 0.032, 78, second_amplitude));
                    background /= 4;
                }
                if (signal == NOISY_GAP_WITH_SPIKE) {
                    value += pulse(time - 67.5, 0.050, 52, 1700);
                    background /= 4;
                }
                value += background;
                if (signal == QUIET_PAIRED_PULSES) {
                    value /= 160;
                }
                if (signal == PAIRED_PULSES_WITH_MOTION) {
                    value += pulse(time - 17.0, 0.62, 11, 1800);
                }
                if (signal == PAIRED_PULSES_WITH_CLIP && time >= 1.1 && time < 1.12) {
                    value = (base + i) % 2 ? INT16_MIN : INT16_MAX;
                }
                break;
            }
            case CLIPPED:
                value = phase < 0.04 ? INT16_MAX : pulse(phase - 0.135, 0.032, 78, 1800);
                break;
            }
            chunk[i] = (int16_t)value;
        }
        int result = movement_heart_push(detector, chunk, count);
        if (result) {
            estimate = result;
        }
    }
    return estimate;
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
        assert(!movement_heart_take_suspected_movement(&detector));
        assert(abs(detector.diagnostics.candidate_bpm - rates[i]) <= 2);
        assert(detector.diagnostics.agreeing_windows >= MOVEMENT_HEART_REQUIRED_WINDOWS);
        assert(detector.diagnostics.paired_windows >= MOVEMENT_HEART_REQUIRED_PAIRS);
    }
}

static void test_overlapping_analysis(void)
{
    movement_heart_detector_t detector = {0};
    assert(!feed(&detector, 6, 145, PAIRED_PULSES));
    assert(detector.diagnostics.analyzed_windows == 3);
    assert(detector.diagnostics.candidate_bpm == 145 && detector.diagnostics.agreeing_windows == 1);
    assert(abs(feed(&detector, 4, 145, PAIRED_PULSES) - 145) <= 2);
    assert(detector.diagnostics.analyzed_windows == 7);
    assert(detector.diagnostics.agreeing_windows == 2);
    assert(abs(feed(&detector, 2, 145, PAIRED_PULSES) - 145) <= 2);
    assert(detector.diagnostics.analyzed_windows == 9);

    movement_heart_detector_t quiet = {0};
    assert(!feed(&quiet, 6, 145, SILENCE) && quiet.diagnostics.analyzed_windows == 3);

    movement_heart_detector_t weak = {0};
    assert(abs(feed(&weak, 16, 145, PAIRED_PULSES_WEAK_SECOND) - 145) <= 2);
    assert(!movement_heart_take_suspected_movement(&weak));
}

static void test_quiet_heart_sounds(void)
{
    movement_heart_detector_t quiet = {0};
    assert(abs(feed(&quiet, 12, 145, QUIET_PAIRED_PULSES) - 145) <= 2);
    assert(quiet.diagnostics.band_mean == 1);
    assert(!movement_heart_take_suspected_movement(&quiet));
}

static void test_inferred_beat_between_observations(void)
{
    movement_heart_detector_t detector = {0};
    assert(feed(&detector, 20, 145, MISSING_ONE_OF_FIVE) == 145);
    assert(detector.diagnostics.stable_bpm == 145 && detector.diagnostics.inferred_beats == 1);
    movement_heart_reset_analysis(&detector);
    assert(!detector.diagnostics.inferred_beats);
}

static void test_alternating_strength_keeps_the_correct_rate(void)
{
    movement_heart_detector_t weak = {0};
    assert(feed(&weak, 16, 145, WEAK_ALTERNATE) == 145);
    assert(!weak.diagnostics.inferred_beats);

    movement_heart_detector_t missing = {0};
    assert(!feed(&missing, 24, 145, MISSING_ALTERNATE));
    assert(!missing.diagnostics.inferred_beats);

    movement_heart_detector_t slow = {0};
    assert(!feed(&slow, 24, 75, SLOW_PAIRS_NEAR_HALF_PERIOD));
}

static void test_heart_rate_stops_when_only_background_remains(void)
{
    movement_heart_detector_t detector = {0};
    assert(feed(&detector, 11, 145, NOISY_GAP) == 145);
    assert(detector.diagnostics.stable_bpm == 0 && detector.diagnostics.inferred_beats == 0);

    detector = (movement_heart_detector_t){0};
    assert(feed(&detector, 24, 145, NOISY_GAP) == 145);
    assert(detector.diagnostics.stable_bpm == 145);
}

static void test_isolated_pulse_cannot_reconfirm_an_old_rate(void)
{
    movement_heart_detector_t detector = {0};
    // The spike arrives just before the next regular save would be due.
    assert(feed(&detector, 68, 145, NOISY_GAP_WITH_SPIKE) == 145);
    assert(!detector.diagnostics.candidate_bpm && !detector.diagnostics.stable_bpm);
}

static void test_echoes_cannot_double_a_slower_rhythm(void)
{
    movement_heart_detector_t echo = {0};
    assert(!feed(&echo, 20, 80, SLOW_PAIRS_WITH_ECHO));

    echo = (movement_heart_detector_t){0};
    assert(!feed(&echo, 20, 75, SLOW_PAIRS_WITH_ECHO));
}

static void test_clear_pairs_confirm_earlier(void)
{
    movement_heart_detector_t clear = {0};
    assert(abs(feed(&clear, 8, 145, PAIRED_PULSES) - 145) <= 2);
    assert(clear.diagnostics.analyzed_windows == 5);
    assert(clear.diagnostics.agreeing_windows == MOVEMENT_HEART_REQUIRED_CLEAR_WINDOWS);

    movement_heart_detector_t irregular = {0};
    assert(!feed(&irregular, 8, 145, JITTERED_PAIRS));
    assert(irregular.diagnostics.agreeing_windows == MOVEMENT_HEART_REQUIRED_CLEAR_WINDOWS);
    assert(irregular.diagnostics.paired_windows == MOVEMENT_HEART_REQUIRED_PAIRS);

    irregular = (movement_heart_detector_t){0};
    assert(abs(feed(&irregular, 12, 145, JITTERED_PAIRS) - 145) <= 2);
    assert(irregular.diagnostics.agreeing_windows == MOVEMENT_HEART_REQUIRED_WINDOWS);
}

static void test_waveform_rolls_in_time_order(void)
{
    movement_heart_detector_t detector = {0};
    movement_heart_waveform_t waveform = {0};
    movement_heart_copy_waveform(&detector, &waveform);
    assert(waveform.count == 0);
    assert(!feed(&detector, 6, 145, SILENCE));
    assert(!feed(&detector, 4, 145, PAIRED_PULSES));
    movement_heart_copy_waveform(&detector, &waveform);
    assert(waveform.count == MOVEMENT_HEART_WAVEFORM_POINTS);
    unsigned heart_peak = 0, low_peak = 0;
    for (unsigned i = 0; i < waveform.count; ++i) {
        movement_heart_wave_point_t point = waveform.points[i];
        if (i < waveform.count / 2) {
            assert(point.heart_band == 0 && point.low_band == 0);
        }
        heart_peak = point.heart_band > heart_peak ? point.heart_band : heart_peak;
        low_peak = point.low_band > low_peak ? point.low_band : low_peak;
    }
    assert(heart_peak > 100 && low_peak > 0);
}

static bool estimates_motion(double duration, double hz, double amplitude)
{
    movement_heart_detector_t detector = {0};
    int16_t pcm[160];
    for (unsigned frame = 0; frame < 650; ++frame) {
        for (unsigned i = 0; i < 160; ++i) {
            double time = (frame * 160 + i) / (double)MOVEMENT_HEART_PCM_HZ;
            double value = pulse(time - 2.5, duration, hz, amplitude);
            pcm[i] = (int16_t)fmax(INT16_MIN, fmin(INT16_MAX, value));
        }
        assert(!movement_heart_push(&detector, pcm, 160));
    }
    return movement_heart_take_suspected_movement(&detector);
}

static void test_movement_candidates(void)
{
    assert(estimates_motion(0.62, 11, 42));
    assert(estimates_motion(0.62, 11, 600));
    assert(!estimates_motion(0.035, 11, 600));
    assert(!estimates_motion(2.5, 11, 600));
    assert(!estimates_motion(0.62, 80, 600));
    assert(!estimates_motion(0.62, 11, 50000));

    movement_heart_detector_t faster = {0};
    assert(abs(feed(&faster, 25, 154, PAIRED_PULSES_WITH_MOTION) - 154) <= 2);
    assert(movement_heart_take_suspected_movement(&faster));

    movement_heart_detector_t detector = {0};
    assert(abs(feed(&detector, 24, 145, PAIRED_PULSES_WITH_MOTION) - 145) <= 2);
    assert(movement_heart_take_suspected_movement(&detector));
    assert(!movement_heart_take_suspected_movement(&detector));
    assert(detector.diagnostics.seconds == 24);
    assert(abs(feed(&detector, 48, 145, PAIRED_PULSES_WITH_MOTION) - 145) <= 2);
    assert(detector.diagnostics.seconds == 72 && detector.diagnostics.stable_bpm > 0);
    assert(movement_heart_take_suspected_movement(&detector));
    assert(feed(&detector, 4, 145, SILENCE) == 0 && detector.diagnostics.stable_bpm == 0);
}

static void test_non_qualifying_signals(void)
{
    const signal_t rejected[] = {SILENCE, TONE, SINGLE_PULSE, ISOLATED_PAIR, CLIPPED};
    for (unsigned i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        movement_heart_detector_t detector = {0};
        assert(feed(&detector, 24, 150, rejected[i]) == 0);
    }
    movement_heart_detector_t detector = {0};
    assert(feed(&detector, 24, 75, PAIRED_PULSES) == 0);
}

static void test_clipping_stays_until_it_leaves_the_window(void)
{
    movement_heart_detector_t detector = {0};
    assert(!feed(&detector, 5, 145, PAIRED_PULSES_WITH_CLIP));
    assert(detector.diagnostics.clipped_samples == 0 && detector.diagnostics.candidate_bpm == 0);

    detector = (movement_heart_detector_t){0};
    assert(!feed(&detector, 6, 145, PAIRED_PULSES_WITH_CLIP));
    assert(detector.diagnostics.candidate_bpm == 145);
}

static void test_stability_resets(void)
{
    movement_heart_detector_t detector = {0};
    assert(abs(feed(&detector, 8, 145, PAIRED_PULSES) - 145) <= 2);
    assert(!feed(&detector, 1, 145, SILENCE) && detector.diagnostics.stable_bpm == 0);
    assert(!feed(&detector, 7, 145, SILENCE));
    assert(feed(&detector, 6, 145, PAIRED_PULSES) == 0);
    assert(feed(&detector, 4, 160, PAIRED_PULSES) == 0);
    assert(abs(feed(&detector, 8, 160, PAIRED_PULSES) - 160) <= 2);
}

static void test_sample_gap_restarts_confirmation(void)
{
    movement_heart_detector_t detector = {0};
    assert(feed(&detector, 12, 145, PAIRED_PULSES) == 145);
    unsigned windows = detector.diagnostics.analyzed_windows;
    unsigned points = detector.waveform.count;

    movement_heart_reset_analysis(&detector);

    assert(!detector.diagnostics.candidate_bpm && !detector.diagnostics.stable_bpm);
    assert(detector.diagnostics.analyzed_windows == windows && detector.diagnostics.seconds == 12);
    assert(detector.waveform.count == points);
    assert(!feed(&detector, 6, 145, PAIRED_PULSES));
    assert(feed(&detector, 6, 145, PAIRED_PULSES) == 145);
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

static void test_hour_session(void)
{
    const int64_t start = INT64_C(9000000);
    const int64_t second = INT64_C(1000000);
    const int64_t minute = 60 * second;
    movement_heart_session_t session = {0};
    assert(movement_heart_session_seconds_left(&session, start) == 0);
    assert(!movement_heart_session_record_estimate(&session, start, false));

    movement_heart_session_begin(&session, start);
    assert(session.end_us == start + 60 * minute);
    assert(movement_heart_session_seconds_left(&session, start + second - 1) == 3600);
    assert(movement_heart_session_seconds_left(&session, start + second) == 3599);
    for (unsigned i = 0; i < 60; ++i) {
        const int64_t due = start + i * minute;
        assert(movement_heart_session_seconds_left(&session, due) == (60 - i) * 60);
        assert(movement_heart_session_record_estimate(&session, due, false));
        assert(!movement_heart_session_record_estimate(&session, due, false));
        assert(movement_heart_session_record_estimate(&session, due + minute / 2, true));
        assert(!movement_heart_session_record_estimate(&session, due + minute - 1, false));
    }
    assert(movement_heart_session_seconds_left(&session, session.end_us - 1) == 1);
    assert(movement_heart_session_seconds_left(&session, session.end_us) == 0);
    assert(!movement_heart_session_record_estimate(&session, session.end_us, true));

    movement_heart_session_begin(&session, start);
    const int64_t recorded_at = start + 3 * minute + 5;
    assert(movement_heart_session_record_estimate(&session, recorded_at, false));
    assert(session.next_record_us == recorded_at + minute && session.end_us == start + 60 * minute);
    assert(movement_heart_session_pause(&session, recorded_at + 1));
    assert(!movement_heart_session_record_estimate(&session, recorded_at + 2, true));
    movement_heart_session_resume(&session, recorded_at + 2);
    assert(!movement_heart_session_record_estimate(&session, recorded_at + 2, false));
    assert(movement_heart_session_record_estimate(&session, recorded_at + 2, true));
    assert(movement_heart_session_record_estimate(&session, recorded_at + minute, false));

    movement_heart_session_begin(&session, start);
    const int64_t paused_at = start + 13 * minute + 1;
    const int64_t continue_at = paused_at + 100 * minute;
    assert(movement_heart_session_pause(&session, paused_at));
    assert(!movement_heart_session_record_estimate(&session, continue_at, true));
    assert(movement_heart_session_seconds_left(&session, continue_at) == 47 * 60);
    movement_heart_session_resume(&session, continue_at);
    assert(movement_heart_session_seconds_left(&session, continue_at + second - 2) == 47 * 60);
    assert(movement_heart_session_seconds_left(&session, continue_at + second - 1) == 47 * 60 - 1);
    assert(movement_heart_session_record_estimate(&session, continue_at, false));
    assert(!movement_heart_session_record_estimate(&session, continue_at + minute - 1, false));
    assert(session.end_us == continue_at + 47 * minute - 1);
    assert(!movement_heart_session_pause(&session, session.end_us));
}

int main(void)
{
    test_stable_estimates();
    test_non_qualifying_signals();
    test_clipping_stays_until_it_leaves_the_window();
    test_overlapping_analysis();
    test_quiet_heart_sounds();
    test_inferred_beat_between_observations();
    test_alternating_strength_keeps_the_correct_rate();
    test_heart_rate_stops_when_only_background_remains();
    test_isolated_pulse_cannot_reconfirm_an_old_rate();
    test_echoes_cannot_double_a_slower_rhythm();
    test_clear_pairs_confirm_earlier();
    test_waveform_rolls_in_time_order();
    test_stability_resets();
    test_sample_gap_restarts_confirmation();
    test_meter_uses_completed_seconds();
    test_hour_session();
    test_movement_candidates();
    puts("Heart analysis cadence, weak paired pulses, rolling waveforms and movement candidates: PASS");
}
