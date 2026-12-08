#include "movement_sound.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "bsp_audio.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

enum {
    SAMPLE_RATE = MOVEMENT_HEART_PCM_HZ,
    CHUNK_MS = 15,
    CHUNK_SAMPLES = SAMPLE_RATE * CHUNK_MS / 1000,
    FADE_IN_SAMPLES = SAMPLE_RATE * 5 / 1000,
    FADE_OUT_SAMPLES = SAMPLE_RATE * 20 / 1000,
    DRAIN_MS = 100,
    DRAIN_CHUNKS = (DRAIN_MS + CHUNK_MS - 1) / CHUNK_MS,
    SOUND_QUEUE_LENGTH = 5,
    HEART_WARMUP_CHUNKS = 20,
    // Twelve seconds of candidates, with at least 300 ms per accepted burst and recovery.
    HEART_PENDING_MOVEMENTS = 40,
    HEART_ESTIMATE_QUEUE_LENGTH = 48,
    // Drain I2S RX before the LVGL task at priority 4 can fill the DMA queue.
    SOUND_TASK_PRIORITY = 5,
};

// Three independent windows are needed to confirm a rate. A transient can be
// linked to a nearby confirmed estimate within the same amount of audio time.
#define HEART_RATE_NEARBY_US (INT64_C(1000000) * MOVEMENT_HEART_WINDOW_SECONDS * MOVEMENT_HEART_REQUIRED_WINDOWS)

typedef enum {
    SOUND_SAVED, SOUND_BLOCKED, SOUND_HEART_CHECK, SOUND_HEART_STOPPED,
} sound_t;

typedef struct {
    sound_t sound;
    uint8_t volume;
    int64_t deadline_us;
} sound_request_t;

static const char *const TAG = "movement_sound";
static QueueHandle_t s_requests;
static QueueHandle_t s_heart_estimates;
static atomic_int s_heart_state;
static atomic_uchar s_heart_movement_min_bpm;
static portMUX_TYPE s_signal_lock = portMUX_INITIALIZER_UNLOCKED;
static movement_heart_diagnostics_t s_diagnostics;
static movement_heart_waveform_t s_waveform;
static unsigned s_previous_windows;
static bool s_discard_heart_signal;

static void publish_heart_signal(const movement_heart_detector_t *detector)
{
    portENTER_CRITICAL(&s_signal_lock);
    if (!s_discard_heart_signal) {
        s_diagnostics = detector->diagnostics;
        s_diagnostics.analyzed_windows += s_previous_windows;
        movement_heart_copy_waveform(detector, &s_waveform);
    }
    portEXIT_CRITICAL(&s_signal_lock);
}

static void reset_heart_signal(bool clear)
{
    portENTER_CRITICAL(&s_signal_lock);
    s_previous_windows = clear ? 0 : s_diagnostics.analyzed_windows;
    s_discard_heart_signal = clear;
    s_diagnostics = (movement_heart_diagnostics_t){.analyzed_windows = s_previous_windows};
    s_waveform.count = 0;
    portEXIT_CRITICAL(&s_signal_lock);
}

static void fill_note_chunk(int16_t pcm[CHUNK_SAMPLES], int period, unsigned chunk, int chunks)
{
    // One period of a 1 kHz sine at 16 kHz.
    static const int16_t wave[] = {
        0, 6123, 11314, 14782, 16000, 14782, 11314, 6123,
        0, -6123, -11314, -14782, -16000, -14782, -11314, -6123,
    };
    const int wave_samples = (int)(sizeof(wave) / sizeof(wave[0]));
    const int tone_samples = chunks * CHUNK_SAMPLES;
    for (int i = 0; i < CHUNK_SAMPLES; ++i) {
        int sample = (int)chunk * CHUNK_SAMPLES + i;
        int phase = (sample % period) * wave_samples;
        int index = phase / period;
        int level = wave[index];
        level += (wave[(index + 1) % wave_samples] - level) * (phase % period) / period;
        int remaining = tone_samples - 1 - sample;
        if (sample < FADE_IN_SAMPLES) {
            level = level * sample / FADE_IN_SAMPLES;
        } else if (remaining < FADE_OUT_SAMPLES) {
            level = level * remaining / FADE_OUT_SAMPLES;
        }
        pcm[i] = level;
    }
}

static unsigned tone_chunks(sound_t sound)
{
    if (sound == SOUND_HEART_STOPPED) {
        return 9;
    }
    return sound == SOUND_SAVED ? 6 : 7;
}

static esp_err_t write_tone_chunk(sound_t sound, unsigned chunk, int16_t pcm[CHUNK_SAMPLES])
{
    if (sound == SOUND_SAVED && chunk < 5) {
        fill_note_chunk(pcm, 16, chunk, 5);
    } else if (sound == SOUND_HEART_STOPPED && chunk < 8) {
        fill_note_chunk(pcm, 24, chunk, 8);
    } else if (sound == SOUND_BLOCKED && chunk < 2) {
        fill_note_chunk(pcm, 20, chunk, 2);
    } else if (sound == SOUND_BLOCKED && chunk >= 3 && chunk < 6) {
        fill_note_chunk(pcm, 30, chunk - 3, 3);
    } else {
        memset(pcm, 0, CHUNK_SAMPLES * sizeof(pcm[0]));
    }
    return bsp_audio_write(pcm, CHUNK_SAMPLES * sizeof(pcm[0]));
}

static esp_err_t play_tone(sound_t sound)
{
    int16_t pcm[CHUNK_SAMPLES];
    for (unsigned chunk = 0; chunk < tone_chunks(sound); ++chunk) {
        esp_err_t error = write_tone_chunk(sound, chunk, pcm);
        if (error != ESP_OK) {
            return error;
        }
    }
    return ESP_OK;
}

static esp_err_t open_audio(uint8_t volume)
{
    esp_err_t error = bsp_audio_init();
    if (error == ESP_OK) {
        bsp_audio_set_volume(volume);
        error = bsp_audio_wake();
    }
    return error == ESP_OK ? bsp_audio_set_format(SAMPLE_RATE, 16, 1) : error;
}

static void suspend_audio(void)
{
    esp_err_t error = bsp_audio_sleep();
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Audio suspend failed: %s", esp_err_to_name(error));
    }
}

static void play_tones(QueueHandle_t requests, sound_request_t request)
{
    uint8_t volume = request.volume;
    esp_err_t error = open_audio(volume);
    while (error == ESP_OK) {
        if (volume != request.volume) {
            volume = request.volume;
            bsp_audio_set_volume(volume);
        }
        error = play_tone(request.sound);
        // Let all six 15 ms DMA buffers drain before sleeping or using the microphone.
        if (error != ESP_OK || xQueuePeek(requests, &request, pdMS_TO_TICKS(DRAIN_MS)) != pdTRUE) {
            break;
        }
        if (request.sound == SOUND_HEART_CHECK) {
            vTaskDelay(pdMS_TO_TICKS(DRAIN_MS));
            break;
        }
        xQueueReceive(requests, &request, 0);
    }
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Recording tone failed: %s", esp_err_to_name(error));
    }
    suspend_audio();
}

typedef struct {
    int64_t last_rate_at;
    int64_t movements[HEART_PENDING_MOVEMENTS];
    unsigned movement_count;
    uint8_t last_bpm;
} heart_observations_t;

static void publish_heart_estimate(int64_t at, uint8_t bpm, bool suspected_movement)
{
    const movement_heart_estimate_t estimate = {.at_us = at, .bpm = bpm, .suspected_movement = suspected_movement};
    if (xQueueSend(s_heart_estimates, &estimate, 0) != pdTRUE) {
        ESP_LOGW(TAG, "Heart estimate queue full");
    }
}

static void publish_observations(heart_observations_t *observations, int64_t at, int bpm, bool movement)
{
    if (bpm) {
        observations->last_rate_at = at;
        observations->last_bpm = (uint8_t)bpm;
    }
    if (movement) {
        if (observations->movement_count == HEART_PENDING_MOVEMENTS) {
            --observations->movement_count;
            memmove(observations->movements, observations->movements + 1,
                    observations->movement_count * sizeof(observations->movements[0]));
        }
        observations->movements[observations->movement_count++] = at;
    }
    if (!observations->last_bpm || at - observations->last_rate_at > HEART_RATE_NEARBY_US) {
        return;
    }

    const uint8_t minimum_bpm = atomic_load_explicit(&s_heart_movement_min_bpm, memory_order_relaxed);
    bool recorded_movement = false;
    for (unsigned i = 0; i < observations->movement_count; ++i) {
        int64_t detected_at = observations->movements[i];
        if (at - detected_at <= HEART_RATE_NEARBY_US && observations->last_bpm >= minimum_bpm) {
            publish_heart_estimate(detected_at, observations->last_bpm, true);
            recorded_movement = true;
        }
    }
    observations->movement_count = 0;
    if (bpm && !recorded_movement) {
        publish_heart_estimate(at, (uint8_t)bpm, false);
    }
}

static bool sample_heart(QueueHandle_t requests, movement_heart_detector_t *detector, int64_t deadline_us)
{
    int16_t pcm[CHUNK_SAMPLES];
    esp_err_t error = open_audio(0);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Microphone open failed: %s", esp_err_to_name(error));
        return false;
    }
    heart_observations_t observations = {0};
    sound_request_t feedback = {0};
    unsigned feedback_chunk = 0, feedback_chunks = 0, muted_chunks = 0;
    unsigned reported_seconds = 0, reported_windows = 0;
    uint32_t rx_overruns = bsp_audio_rx_overruns();
    for (unsigned i = 0; esp_timer_get_time() < deadline_us &&
                         movement_sound_heart_state() == MOVEMENT_SOUND_HEART_RUNNING; ++i) {
        if (!muted_chunks && xQueuePeek(requests, &feedback, 0) == pdTRUE &&
            (feedback.sound == SOUND_SAVED || feedback.sound == SOUND_BLOCKED)) {
            // Leave the stop tone queued until the current capture has exited.
            xQueueReceive(requests, &feedback, 0);
            bsp_audio_set_volume(feedback.volume);
            feedback_chunk = 0;
            feedback_chunks = tone_chunks(feedback.sound);
            muted_chunks = feedback_chunks + DRAIN_CHUNKS;
        }
        error = bsp_audio_read(pcm, sizeof(pcm));
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Microphone read failed: %s", esp_err_to_name(error));
            return false;
        }
        int64_t at = esp_timer_get_time();
        if (at >= deadline_us || movement_sound_heart_state() != MOVEMENT_SOUND_HEART_RUNNING) {
            break;
        }
        uint32_t current_overruns = bsp_audio_rx_overruns();
        if (current_overruns != rx_overruns) {
            rx_overruns = current_overruns;
            bool had_rate = detector->diagnostics.candidate_bpm || detector->diagnostics.stable_bpm;
            movement_heart_reset_analysis(detector);
            observations.last_bpm = 0;
            observations.movement_count = 0;
            if (had_rate) {
                publish_heart_signal(detector);
            }
        } else if (i >= HEART_WARMUP_CHUNKS) {
            // Keep draining RX and advancing the analysis clock while masking our own prompt.
            if (muted_chunks) {
                memset(pcm, 0, sizeof(pcm));
            }
            int bpm = movement_heart_push(detector, pcm, CHUNK_SAMPLES);
            bool movement = movement_heart_take_suspected_movement(detector);
            if (detector->diagnostics.seconds != reported_seconds ||
                detector->diagnostics.analyzed_windows != reported_windows) {
                reported_seconds = detector->diagnostics.seconds;
                reported_windows = detector->diagnostics.analyzed_windows;
                publish_heart_signal(detector);
            }
            if (bpm || movement) {
                publish_observations(&observations, at, bpm, movement);
            }
        }
        if (muted_chunks) {
            if (feedback_chunk < feedback_chunks) {
                if (write_tone_chunk(feedback.sound, feedback_chunk, pcm) == ESP_OK) {
                    ++feedback_chunk;
                } else {
                    ESP_LOGW(TAG, "Recording tone failed during monitoring");
                    feedback_chunk = feedback_chunks;
                }
            }
            --muted_chunks;
        }
    }
    return true;
}

static void capture_heart(QueueHandle_t requests, int64_t deadline_us)
{
    bool success = true;
    if (esp_timer_get_time() < deadline_us && movement_sound_heart_state() == MOVEMENT_SOUND_HEART_RUNNING) {
        movement_heart_detector_t *detector = calloc(1, sizeof(*detector));
        success = detector && sample_heart(requests, detector, deadline_us);
        if (detector) {
            publish_heart_signal(detector);
            suspend_audio();
            free(detector);
        }
    }
    int expected = MOVEMENT_SOUND_HEART_RUNNING;
    int state = success ? MOVEMENT_SOUND_HEART_IDLE : MOVEMENT_SOUND_HEART_ERROR;
    if (!atomic_compare_exchange_strong(&s_heart_state, &expected, state)) {
        atomic_store(&s_heart_state, MOVEMENT_SOUND_HEART_IDLE);
    }
}

static void sound_task(void *context)
{
    QueueHandle_t requests = context;
    sound_request_t request;
    for (;;) {
        if (xQueueReceive(requests, &request, portMAX_DELAY) == pdTRUE) {
            if (request.sound == SOUND_HEART_CHECK) {
                capture_heart(requests, request.deadline_us);
            } else {
                play_tones(requests, request);
            }
        }
    }
}

static bool queue_request(sound_request_t request)
{
    if (!s_requests) {
        s_requests = xQueueCreate(SOUND_QUEUE_LENGTH, sizeof(sound_request_t));
        if (!s_requests) {
            ESP_LOGW(TAG, "Could not allocate audio queue");
            return false;
        }
        if (xTaskCreate(sound_task, "movement_sound", 4096, s_requests, SOUND_TASK_PRIORITY, NULL) != pdPASS) {
            vQueueDelete(s_requests);
            s_requests = NULL;
            ESP_LOGW(TAG, "Could not start audio task");
            return false;
        }
    }
    // Only the app task submits requests. Leave room for an end-of-session tone.
    if (request.sound != SOUND_HEART_STOPPED && uxQueueSpacesAvailable(s_requests) <= 1) {
        return false;
    }
    return xQueueSend(s_requests, &request, 0) == pdTRUE;
}

void movement_sound_saved(uint8_t volume)
{
    if (volume) {
        queue_request((sound_request_t){.sound = SOUND_SAVED, .volume = volume});
    }
}

void movement_sound_blocked(uint8_t volume)
{
    if (volume) {
        queue_request((sound_request_t){.sound = SOUND_BLOCKED, .volume = volume});
    }
}

void movement_sound_set_heart_movement_min_bpm(uint8_t minimum_bpm)
{
    atomic_store_explicit(&s_heart_movement_min_bpm, minimum_bpm, memory_order_relaxed);
}

bool movement_sound_start_heart_check(int64_t deadline_us)
{
    movement_sound_heart_state_t state = movement_sound_heart_state();
    if (state == MOVEMENT_SOUND_HEART_RUNNING || state == MOVEMENT_SOUND_HEART_STOPPING) {
        return false;
    }
    if (!s_heart_estimates) {
        s_heart_estimates = xQueueCreate(HEART_ESTIMATE_QUEUE_LENGTH, sizeof(movement_heart_estimate_t));
        if (!s_heart_estimates) {
            return false;
        }
    }
    xQueueReset(s_heart_estimates);
    reset_heart_signal(false);
    atomic_store(&s_heart_state, MOVEMENT_SOUND_HEART_RUNNING);
    if (!queue_request((sound_request_t){.sound = SOUND_HEART_CHECK, .deadline_us = deadline_us})) {
        atomic_store(&s_heart_state, MOVEMENT_SOUND_HEART_ERROR);
        return false;
    }
    return true;
}

void movement_sound_cancel_heart_check(void)
{
    int expected = MOVEMENT_SOUND_HEART_RUNNING;
    atomic_compare_exchange_strong(&s_heart_state, &expected, MOVEMENT_SOUND_HEART_STOPPING);
}

void movement_sound_heart_stopped(uint8_t volume)
{
    if (volume) {
        queue_request((sound_request_t){.sound = SOUND_HEART_STOPPED, .volume = volume});
    }
}

void movement_sound_clear_heart_signal(void)
{
    reset_heart_signal(true);
    if (s_heart_estimates) {
        xQueueReset(s_heart_estimates);
    }
}

movement_sound_heart_state_t movement_sound_heart_state(void)
{
    return (movement_sound_heart_state_t)atomic_load(&s_heart_state);
}

movement_heart_diagnostics_t movement_sound_heart_diagnostics(void)
{
    portENTER_CRITICAL(&s_signal_lock);
    movement_heart_diagnostics_t diagnostics = s_diagnostics;
    portEXIT_CRITICAL(&s_signal_lock);
    return diagnostics;
}

void movement_sound_heart_waveform(movement_heart_waveform_t *waveform)
{
    portENTER_CRITICAL(&s_signal_lock);
    *waveform = s_waveform;
    portEXIT_CRITICAL(&s_signal_lock);
}

bool movement_sound_take_heart_estimate(movement_heart_estimate_t *estimate)
{
    return s_heart_estimates && xQueueReceive(s_heart_estimates, estimate, 0) == pdTRUE;
}
