#include "movement_sound.h"

#include <stdatomic.h>
#include <string.h>

#include "bsp_audio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

enum {
    SAMPLE_RATE = 16000,
    CHUNK_SAMPLES = SAMPLE_RATE * 15 / 1000,
    TONE_SAMPLES = 5 * CHUNK_SAMPLES,
    FADE_IN_SAMPLES = SAMPLE_RATE * 5 / 1000,
    FADE_OUT_SAMPLES = SAMPLE_RATE * 20 / 1000,
    DRAIN_MS = 100,
};

static const char *const TAG = "movement_sound";
static TaskHandle_t s_sound_task;
static atomic_uchar s_volume;

static esp_err_t play_tone(void)
{
    // One period of a 1 kHz sine at 16 kHz.
    static const int16_t wave[] = {
        0, 6123, 11314, 14782, 16000, 14782, 11314, 6123,
        0, -6123, -11314, -14782, -16000, -14782, -11314, -6123,
    };
    int16_t pcm[CHUNK_SAMPLES];
    for (int offset = 0; offset < TONE_SAMPLES; offset += CHUNK_SAMPLES) {
        for (int i = 0; i < CHUNK_SAMPLES; ++i) {
            int sample = offset + i;
            int level = wave[sample % (sizeof(wave) / sizeof(wave[0]))];
            int remaining = TONE_SAMPLES - 1 - sample;
            if (sample < FADE_IN_SAMPLES) {
                level = level * sample / FADE_IN_SAMPLES;
            } else if (remaining < FADE_OUT_SAMPLES) {
                level = level * remaining / FADE_OUT_SAMPLES;
            }
            pcm[i] = level;
        }
        esp_err_t error = bsp_audio_write(pcm, sizeof(pcm));
        if (error != ESP_OK) {
            return error;
        }
    }
    memset(pcm, 0, sizeof(pcm));
    return bsp_audio_write(pcm, sizeof(pcm));
}

static void sound_task(void *context)
{
    (void)context;
    for (;;) {
        ulTaskNotifyTake(pdFALSE, portMAX_DELAY);
        uint8_t volume = atomic_load_explicit(&s_volume, memory_order_relaxed);
        esp_err_t error = bsp_audio_init();
        if (error == ESP_OK) {
            bsp_audio_set_volume(volume);
            error = bsp_audio_wake();
        }
        if (error == ESP_OK) {
            error = bsp_audio_set_format(SAMPLE_RATE, 16, 1);
        }
        while (error == ESP_OK) {
            uint8_t requested = atomic_load_explicit(&s_volume, memory_order_relaxed);
            if (volume != requested) {
                volume = requested;
                bsp_audio_set_volume(volume);
            }
            error = play_tone();
            // The write queues PCM. Let all six 15 ms DMA buffers drain before sleeping.
            if (error == ESP_OK && !ulTaskNotifyTake(pdFALSE, pdMS_TO_TICKS(DRAIN_MS))) {
                break;
            }
        }
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Confirmation tone failed: %s", esp_err_to_name(error));
        }
        error = bsp_audio_sleep();
        if (error != ESP_OK) {
            ESP_LOGW(TAG, "Audio suspend failed: %s", esp_err_to_name(error));
        }
    }
}

void movement_sound_saved(uint8_t volume)
{
    if (!volume) {
        return;
    }
    atomic_store_explicit(&s_volume, volume, memory_order_relaxed);
    if (!s_sound_task && xTaskCreate(sound_task, "movement_sound", 4096, NULL, 3, &s_sound_task) != pdPASS) {
        ESP_LOGW(TAG, "Could not start confirmation audio task");
        return;
    }
    xTaskNotifyGive(s_sound_task);
}
