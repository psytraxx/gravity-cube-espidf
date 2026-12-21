#include "listen.h"

#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "inmp441.h"
#include "mic_level.h"
#include "sdkconfig.h"

static const char *TAG = "listen";

_Static_assert(SOUND_RATE_HZ == INMP441_RATE_HZ, "the filters are made for one rate");

#define CHECK_HOPS 25 /* 0.2 s */
#define RETRY_MS   1000

static const sound_reading_t SILENCE = {
    .bass_db = MIC_SILENCE_DB, .treble_db = MIC_SILENCE_DB, .beat = -1.0f, .quiet = true};

static TaskHandle_t s_task;
static volatile bool s_ready, s_on;
/* Written by the task on core 1, read by the main loop on core 0. */
static sound_reading_t s_reading;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static void publish(sound_reading_t r)
{
    taskENTER_CRITICAL(&s_lock);
    if (s_reading.beat > r.beat) {
        r.beat = s_reading.beat; /* not taken yet */
    }
    s_reading = r;
    taskEXIT_CRITICAL(&s_lock);
}

static void reset(void)
{
    taskENTER_CRITICAL(&s_lock);
    s_reading = SILENCE;
    taskEXIT_CRITICAL(&s_lock);
}

static int32_t s_slots[2 * SOUND_HOP];

static esp_err_t check(mic_verdict_t *verdict)
{
    ESP_RETURN_ON_ERROR(inmp441_init(CONFIG_CUBE_MIC_SCK, CONFIG_CUBE_MIC_WS, CONFIG_CUBE_MIC_SD),
                        TAG, "microphone");
    mic_level_t level;
    mic_level_init(&level);
    for (int i = 0; i < CHECK_HOPS; i++) {
        ESP_RETURN_ON_ERROR(inmp441_read(s_slots, SOUND_HOP), TAG, "read");
        mic_level_add(&level, s_slots, SOUND_HOP);
    }
    *verdict = mic_level_verdict(&level);
    return inmp441_stop();
}

static void listen_task(void *arg)
{
    mic_verdict_t verdict = MIC_OK;
    if (check(&verdict) != ESP_OK || verdict != MIC_OK) {
        ESP_LOGW(TAG, "No sound preset: %s",
                 verdict == MIC_OK ? "the microphone could not be started"
                                   : mic_verdict_text(verdict));
        vTaskDelete(NULL);
    }
    ESP_LOGI(TAG, "Microphone found: the sound preset is on the list");
    s_ready = true;

    static sound_t sound;
    for (;;) {
        while (!s_on) {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        }
        esp_err_t err = inmp441_start();
        sound_init(&sound);
        while (s_on && err == ESP_OK) {
            err = inmp441_read(s_slots, SOUND_HOP);
            if (err == ESP_OK) {
                publish(sound_add(&sound, s_slots));
            }
        }
        inmp441_stop();
        reset();
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Microphone failed: %s", esp_err_to_name(err));
            vTaskDelay(pdMS_TO_TICKS(RETRY_MS));
        }
    }
}

void listen_start(void)
{
    reset();
    /* Below the LED and network tasks. */
    xTaskCreatePinnedToCore(listen_task, "listen", 4096, NULL, 3, &s_task, 1);
}

bool listen_ready(void)
{
    return s_ready;
}

void listen_set(bool on)
{
    if (s_ready && on != s_on) {
        s_on = on;
        xTaskNotifyGive(s_task);
    }
}

sound_reading_t listen_read(void)
{
    taskENTER_CRITICAL(&s_lock);
    const sound_reading_t r = s_reading;
    s_reading.beat = -1.0f;
    taskEXIT_CRITICAL(&s_lock);
    return r;
}
