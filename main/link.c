#include "link.h"

#include <string.h>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "link_msg.h"

static const char *TAG = "link";

/* Broadcasts are not acknowledged: each message goes out this often, and
 * receivers drop the repeats by sequence number. */
#define REPEATS 3

/* Messages waiting for the main loop: a few beacons per cube per frame
 * at most, and the odd hue. */
#define QUEUE_LEN 16

static const uint8_t BROADCAST[ESP_NOW_ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

static QueueHandle_t s_events;
static bool s_up;          /* written once on core 1, read on core 0 */
static uint16_t s_seq;     /* used by the sender only (core 0) */
static link_dedup_t s_dedup; /* used by the receive callback only */

/* Runs in the Wi-Fi task: decode, drop repeats and hand over, stamped
 * with the arrival time (bumps are matched by it). */
static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    link_msg_t m;
    if (len < 0 || !link_decode(data, (size_t)len, &m) ||
        !link_dedup_is_new(&s_dedup, info->src_addr, m.seq)) {
        return;
    }
    link_event_t e = {
        .type = m.type,
        .value = m.value,
        .rssi = info->rx_ctrl->rssi,
        .time_us = esp_timer_get_time(),
    };
    memcpy(e.mac, info->src_addr, sizeof(e.mac));
    xQueueSend(s_events, &e, 0);
}

void link_start(void)
{
    s_events = xQueueCreate(QUEUE_LEN, sizeof(link_event_t));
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
    ESP_LOGI(TAG, "ESP-NOW up on channel %u: double taps and beacons reach every cube on it", channel);
}

static void broadcast(link_type_t type, uint16_t value, int repeats)
{
    if (!__atomic_load_n(&s_up, __ATOMIC_ACQUIRE)) {
        return;
    }
    const link_msg_t m = {.type = type, .seq = ++s_seq, .value = value};
    uint8_t buf[LINK_MSG_SIZE];
    const size_t len = link_encode(&m, buf);
    for (int i = 0; i < repeats; i++) {
        const esp_err_t err = esp_now_send(BROADCAST, buf, len);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Send failed: %s", esp_err_to_name(err));
            return;
        }
    }
}

void link_send_hue(uint32_t hue)
{
    broadcast(LINK_HUE, (uint16_t)(hue % 360), REPEATS);
}

void link_send_beacon(bool moving, bool bump)
{
    /* A lost beacon only costs one reading, but a lost bump a touch. */
    broadcast(LINK_BEACON, (moving ? LINK_MOVING : 0) | (bump ? LINK_BUMP : 0), bump ? REPEATS : 1);
}

bool link_poll(link_event_t *e)
{
    if (!__atomic_load_n(&s_up, __ATOMIC_ACQUIRE)) {
        return false;
    }
    return xQueueReceive(s_events, e, 0) == pdTRUE;
}
