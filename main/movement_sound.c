#include "movement_sound.h"

#include <string.h>

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"

enum {
    SAMPLE_RATE = 16000,
    CHUNK_SAMPLES = SAMPLE_RATE * 15 / 1000,
    FADE_IN_SAMPLES = SAMPLE_RATE * 5 / 1000,
    FADE_OUT_SAMPLES = SAMPLE_RATE * 20 / 1000,
    DRAIN_MS = 100,
    SOUND_QUEUE_LENGTH = 4,
};

typedef enum {
    SOUND_SAVED, SOUND_BLOCKED,
} sound_t;

typedef struct {
    sound_t sound;
    uint8_t volume;
} sound_request_t;

static const char *const TAG = "movement_sound";
static QueueHandle_t s_requests;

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

static void sound_task(void *context)
{
    QueueHandle_t requests = context;
    sound_request_t request;
    for (;;) {
        if (xQueueReceive(requests, &request, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        uint8_t volume = request.volume;
        esp_err_t error = bsp_audio_init();
        if (error == ESP_OK) {
            bsp_audio_set_volume(volume);
            error = bsp_audio_wake();
        }
        if (error == ESP_OK) {
            error = bsp_audio_set_format(SAMPLE_RATE, 16, 1);
        }
        while (error == ESP_OK) {
            if (volume != request.volume) {
                volume = request.volume;
                bsp_audio_set_volume(volume);
            }
            error = play_tone(request.sound);
            // The write queues PCM. Let all six 15 ms DMA buffers drain before sleeping.
            if (error == ESP_OK && xQueueReceive(requests, &request, pdMS_TO_TICKS(DRAIN_MS)) != pdTRUE) {
                break;
            }
        }
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Recording tone failed: %s", esp_err_to_name(error));
        }
        error = bsp_audio_sleep();
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Audio suspend failed: %s", esp_err_to_name(error));
        }
    }
}

static void queue_tone(sound_t sound, uint8_t volume)
{
    if (!volume) {
        return;
    }
    if (!s_requests) {
        s_requests = xQueueCreate(SOUND_QUEUE_LENGTH, sizeof(sound_request_t));
        if (!s_requests) {
            ESP_LOGW(TAG, "Could not allocate recording audio queue");
            return;
        }
        if (xTaskCreate(sound_task, "movement_sound", 4096, s_requests, 3, NULL) != pdPASS) {
            vQueueDelete(s_requests);
            s_requests = NULL;
            ESP_LOGW(TAG, "Could not start recording audio task");
            return;
        }
    }
    const sound_request_t request = {.sound = sound, .volume = volume};
    // Keep the input loop responsive if several presses arrive before audio can play.
    xQueueSend(s_requests, &request, 0);
}

void movement_sound_saved(uint8_t volume)
{
    queue_tone(SOUND_SAVED, volume);
}

void movement_sound_blocked(uint8_t volume)
{
    queue_tone(SOUND_BLOCKED, volume);
}
