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
    CHUNK_SAMPLES = SAMPLE_RATE * 15 / 1000,
    FADE_IN_SAMPLES = SAMPLE_RATE * 5 / 1000,
    FADE_OUT_SAMPLES = SAMPLE_RATE * 20 / 1000,
    DRAIN_MS = 100,
    SOUND_QUEUE_LENGTH = 4,
    HEART_WARMUP_CHUNKS = 20,
    HEART_CAPTURING = -3,
    HEART_CANCELLED = -4,
};

typedef enum {
    SOUND_SAVED, SOUND_BLOCKED, SOUND_HEART_CHECK,
} sound_t;

typedef struct {
    sound_t sound;
    uint8_t volume;
} sound_request_t;

static const char *const TAG = "movement_sound";
static QueueHandle_t s_requests;
static atomic_int s_heart_result;
static portMUX_TYPE s_diagnostics_lock = portMUX_INITIALIZER_UNLOCKED;
static movement_heart_diagnostics_t s_diagnostics;

static void publish_heart_diagnostics(movement_heart_diagnostics_t diagnostics)
{
    portENTER_CRITICAL(&s_diagnostics_lock);
    s_diagnostics = diagnostics;
    portEXIT_CRITICAL(&s_diagnostics_lock);
}

static esp_err_t write_note(int16_t pcm[CHUNK_SAMPLES], int period, int chunks)
{
    // One period of a 1 kHz sine at 16 kHz.
    static const int16_t wave[] = {
        0, 6123, 11314, 14782, 16000, 14782, 11314, 6123,
        0, -6123, -11314, -14782, -16000, -14782, -11314, -6123,
    };
    const int wave_samples = (int)(sizeof(wave) / sizeof(wave[0]));
    const int tone_samples = chunks * CHUNK_SAMPLES;
    for (int offset = 0; offset < tone_samples; offset += CHUNK_SAMPLES) {
        for (int i = 0; i < CHUNK_SAMPLES; ++i) {
            int sample = offset + i;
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
        esp_err_t error = bsp_audio_write(pcm, CHUNK_SAMPLES * sizeof(pcm[0]));
        if (error != ESP_OK) {
            return error;
        }
    }
    return ESP_OK;
}

static esp_err_t write_silence(int16_t pcm[CHUNK_SAMPLES])
{
    const size_t bytes = CHUNK_SAMPLES * sizeof(pcm[0]);
    memset(pcm, 0, bytes);
    return bsp_audio_write(pcm, bytes);
}

static esp_err_t play_tone(sound_t sound)
{
    int16_t pcm[CHUNK_SAMPLES];
    esp_err_t error;
    if (sound == SOUND_SAVED) {
        error = write_note(pcm, 16, 5);
    } else {
        // A short descending pair distinguishes a blocked press from a save.
        error = write_note(pcm, 20, 2);
        if (error == ESP_OK) {
            error = write_silence(pcm);
        }
        if (error == ESP_OK) {
            error = write_note(pcm, 30, 3);
        }
    }
    return error == ESP_OK ? write_silence(pcm) : error;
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

static int sample_heart(movement_heart_detector_t *detector)
{
    int16_t pcm[CHUNK_SAMPLES];
    esp_err_t error = open_audio(0);
    if (error != ESP_OK) {
        ESP_LOGW(TAG, "Microphone open failed: %s", esp_err_to_name(error));
        return MOVEMENT_HEART_AUDIO_ERROR;
    }
    const int64_t deadline = esp_timer_get_time() + INT64_C(1000000) * (MOVEMENT_HEART_CAPTURE_SECONDS + 1);
    const unsigned end_chunk = HEART_WARMUP_CHUNKS + MOVEMENT_HEART_CAPTURE_SECONDS * SAMPLE_RATE / CHUNK_SAMPLES;
    unsigned reported_seconds = 0;
    for (unsigned i = 0; i < end_chunk && esp_timer_get_time() < deadline &&
                         atomic_load(&s_heart_result) == HEART_CAPTURING; ++i) {
        error = bsp_audio_read(pcm, sizeof(pcm));
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Microphone read failed: %s", esp_err_to_name(error));
            return MOVEMENT_HEART_AUDIO_ERROR;
        }
        if (i >= HEART_WARMUP_CHUNKS) {
            int bpm = movement_heart_push(detector, pcm, CHUNK_SAMPLES);
            if (detector->diagnostics.seconds != reported_seconds) {
                reported_seconds = detector->diagnostics.seconds;
                publish_heart_diagnostics(detector->diagnostics);
            }
            if (bpm) {
                return bpm;
            }
        }
    }
    return MOVEMENT_HEART_NO_SIGNAL;
}

static void capture_heart(void)
{
    int result = MOVEMENT_HEART_AUDIO_ERROR;
    if (atomic_load(&s_heart_result) == HEART_CAPTURING) {
        movement_heart_detector_t *detector = calloc(1, sizeof(*detector));
        if (detector) {
            result = sample_heart(detector);
            suspend_audio();
            free(detector);
        }
    }
    int expected = HEART_CAPTURING;
    if (!atomic_compare_exchange_strong(&s_heart_result, &expected, result)) {
        // An exit/cancel invalidates this result even if a read was in flight.
        atomic_store(&s_heart_result, MOVEMENT_HEART_PENDING);
    }
}

static void sound_task(void *context)
{
    QueueHandle_t requests = context;
    sound_request_t request;
    for (;;) {
        if (xQueueReceive(requests, &request, portMAX_DELAY) == pdTRUE) {
            if (request.sound == SOUND_HEART_CHECK) {
                capture_heart();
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
        if (xTaskCreate(sound_task, "movement_sound", 4096, s_requests, 3, NULL) != pdPASS) {
            vQueueDelete(s_requests);
            s_requests = NULL;
            ESP_LOGW(TAG, "Could not start audio task");
            return false;
        }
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

bool movement_sound_start_heart_check(void)
{
    int expected = MOVEMENT_HEART_PENDING;
    if (!atomic_compare_exchange_strong(&s_heart_result, &expected, HEART_CAPTURING)) {
        return false;
    }
    publish_heart_diagnostics((movement_heart_diagnostics_t){0});
    if (!queue_request((sound_request_t){.sound = SOUND_HEART_CHECK})) {
        atomic_store(&s_heart_result, MOVEMENT_HEART_PENDING);
        return false;
    }
    return true;
}

void movement_sound_cancel_heart_check(void)
{
    int previous = atomic_exchange(&s_heart_result, HEART_CANCELLED);
    if (previous != HEART_CAPTURING && previous != HEART_CANCELLED) {
        atomic_store(&s_heart_result, MOVEMENT_HEART_PENDING);
    }
}

movement_heart_diagnostics_t movement_sound_heart_diagnostics(void)
{
    portENTER_CRITICAL(&s_diagnostics_lock);
    movement_heart_diagnostics_t diagnostics = s_diagnostics;
    portEXIT_CRITICAL(&s_diagnostics_lock);
    return diagnostics;
}

int movement_sound_take_heart_result(void)
{
    int result = atomic_load(&s_heart_result);
    if (result == HEART_CAPTURING || result == HEART_CANCELLED) {
        return MOVEMENT_HEART_PENDING;
    }
    atomic_store(&s_heart_result, MOVEMENT_HEART_PENDING);
    return result;
}
