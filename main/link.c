#include "link.h"

#include <string.h>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "link_msg.h"

static const char *TAG = "link";

/* Broadcasts are not acknowledged: each message goes out this often, and
 * receivers drop the repeats by sequence number. */
#define REPEATS 3

/* Messages waiting for the main loop. */
#define QUEUE_LEN 4

typedef struct {
    uint16_t hue;
    int8_t rssi;
} hue_msg_t;

static const uint8_t BROADCAST[ESP_NOW_ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

static QueueHandle_t s_hues;
static bool s_up;          /* written once on core 1, read on core 0 */
static uint16_t s_seq;     /* used by the sender only (core 0) */
static link_dedup_t s_dedup; /* used by the receive callback only */

/* Runs in the Wi-Fi task: decode, drop repeats and hand over. */
static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    link_msg_t m;
    if (len < 0 || !link_decode(data, (size_t)len, &m) ||
        !link_dedup_is_new(&s_dedup, info->src_addr, m.seq)) {
        return;
    }
    if (m.type == LINK_HUE) {
        const hue_msg_t msg = {.hue = m.value, .rssi = (int8_t)info->rx_ctrl->rssi};
        xQueueSend(s_hues, &msg, 0);
    }
}

void link_start(void)
{
    s_hues = xQueueCreate(QUEUE_LEN, sizeof(hue_msg_t));
    link_dedup_init(&s_dedup);
    s_seq = (uint16_t)esp_random(); /* so a restarted cube is not taken for a repeat */

    /* Power save lets the radio sleep between beacons, and ESP-NOW packets
     * that arrive then are lost. */
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
    ESP_ERROR_CHECK(esp_now_init());
    ESP_ERROR_CHECK(esp_now_register_recv_cb(on_recv));

    esp_now_peer_info_t peer = {
        .channel = 0, /* whatever channel the interface is on */
        .ifidx = WIFI_IF_STA,
        .encrypt = false,
    };
    memcpy(peer.peer_addr, BROADCAST, sizeof(BROADCAST));
    ESP_ERROR_CHECK(esp_now_add_peer(&peer));

    uint8_t channel;
    wifi_second_chan_t second;
    ESP_ERROR_CHECK(esp_wifi_get_channel(&channel, &second));
    __atomic_store_n(&s_up, true, __ATOMIC_RELEASE);
    ESP_LOGI(TAG, "ESP-NOW up on channel %u: double taps reach every cube on it", channel);
}

void link_send_hue(uint32_t hue)
{
    if (!__atomic_load_n(&s_up, __ATOMIC_ACQUIRE)) {
        return;
    }
    const link_msg_t m = {.type = LINK_HUE, .seq = ++s_seq, .value = (uint16_t)(hue % 360)};
    uint8_t buf[LINK_MSG_SIZE];
    const size_t len = link_encode(&m, buf);
    for (int i = 0; i < REPEATS; i++) {
        const esp_err_t err = esp_now_send(BROADCAST, buf, len);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Send failed: %s", esp_err_to_name(err));
            return;
        }
    }
}

bool link_poll_hue(uint32_t *hue, int *rssi)
{
    if (!__atomic_load_n(&s_up, __ATOMIC_ACQUIRE)) {
        return false;
    }
    hue_msg_t msg;
    if (xQueueReceive(s_hues, &msg, 0) != pdTRUE) {
        return false;
    }
    *hue = msg.hue;
    *rssi = msg.rssi;
    return true;
}
