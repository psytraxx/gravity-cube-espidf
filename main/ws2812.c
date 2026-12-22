#include "ws2812.h"

#include <stdbool.h>
#include <string.h>

#include "esp_check.h"
#include "esp_timer.h"
#include "led_strip.h"

static const char *TAG = "ws2812";

/* Rounds up to six of the ESP32-S3's eight 48-symbol RMT blocks: the
 * driver refills one half while the other goes out, so the refill
 * interrupt has ~180 us of slack instead of ~30. */
#define RMT_MEM_SYMBOLS 256

static led_strip_handle_t s_strip;
static frame_t s_sent;
static bool s_have_sent;
static int64_t s_sent_us;

/* An unchanged frame goes out again after this long. */
#define RESEND_US 1000000

esp_err_t ws2812_init(int gpio)
{
    const led_strip_config_t strip_cfg = {
        .strip_gpio_num = gpio,
        .max_leds = LED_COUNT,
        .led_model = LED_MODEL_WS2812,
        .color_component_format = LED_STRIP_COLOR_COMPONENT_FMT_GRB,
    };
    const led_strip_rmt_config_t rmt_cfg = {
        .clk_src = RMT_CLK_SRC_DEFAULT,
        .mem_block_symbols = RMT_MEM_SYMBOLS,
    };
    ESP_RETURN_ON_ERROR(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip), TAG, "strip");
    return led_strip_clear(s_strip);
}

esp_err_t ws2812_show(const frame_t *frame)
{
    if (s_have_sent && esp_timer_get_time() - s_sent_us < RESEND_US &&
        memcmp(frame->rgb, s_sent.rgb, sizeof s_sent.rgb) == 0) {
        return ESP_OK;
    }
    for (int i = 0; i < LED_COUNT; i++) {
        const uint8_t *px = &frame->rgb[i * 3];
        ESP_RETURN_ON_ERROR(led_strip_set_pixel(s_strip, i, px[0], px[1], px[2]), TAG, "pixel");
    }
    /* Blocks until the frame and its reset code are out. */
    ESP_RETURN_ON_ERROR(led_strip_refresh(s_strip), TAG, "refresh");
    s_sent = *frame;
    s_have_sent = true;
    s_sent_us = esp_timer_get_time();
    return ESP_OK;
}
