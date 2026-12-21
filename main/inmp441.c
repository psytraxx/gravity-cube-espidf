#include "inmp441.h"

#include "driver/gpio.h"
#include "driver/i2s_std.h"
#include "esp_check.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "inmp441";

/* The microphone sends zeros for its first 2^18 clocks: 256 ms at 64
 * clocks a frame. */
#define STARTUP_MS      300
#define READ_TIMEOUT_MS 1000

static i2s_chan_handle_t s_rx;

esp_err_t inmp441_init(int sck, int ws, int sd)
{
    const i2s_chan_config_t chan_cfg =
        I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_AUTO, I2S_ROLE_MASTER);
    ESP_RETURN_ON_ERROR(i2s_new_channel(&chan_cfg, NULL, &s_rx), TAG, "channel");

    const i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(INMP441_RATE_HZ),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT,
                                                        I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = sck,
            .ws = ws,
            .dout = I2S_GPIO_UNUSED,
            .din = sd,
        },
    };
    ESP_RETURN_ON_ERROR(i2s_channel_init_std_mode(s_rx, &std_cfg), TAG, "mode");
    /* The microphone lets go of the line in the other slot. Pulled down, it
     * reads as zeros there, and all the time with no microphone. */
    ESP_RETURN_ON_ERROR(gpio_set_pull_mode(sd, GPIO_PULLDOWN_ONLY), TAG, "pull-down");
    return inmp441_start();
}

esp_err_t inmp441_start(void)
{
    ESP_RETURN_ON_ERROR(i2s_channel_enable(s_rx), TAG, "enable");
    vTaskDelay(pdMS_TO_TICKS(STARTUP_MS));

    /* Drop what came in meanwhile: the DMA buffers hold 90 ms. */
    static int32_t drop[256];
    for (int i = 0; i < INMP441_RATE_HZ / 10; i += 128) {
        ESP_RETURN_ON_ERROR(inmp441_read(drop, 128), TAG, "start-up");
    }
    return ESP_OK;
}

esp_err_t inmp441_stop(void)
{
    return i2s_channel_disable(s_rx);
}

esp_err_t inmp441_read(int32_t *slots, int frames)
{
    size_t got;
    return i2s_channel_read(s_rx, slots, frames * 2 * sizeof *slots, &got, READ_TIMEOUT_MS);
}
