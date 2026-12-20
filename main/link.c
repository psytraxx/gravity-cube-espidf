#include "link.h"

#include <string.h>

#include "esp_log.h"
#include "esp_now.h"
#include "esp_random.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "link_msg.h"
#include "portal.h"

static const char *TAG = "link";

/* Broadcasts are not acknowledged: each message goes out this often, and
 * receivers drop the repeats by sequence number. */
#define REPEATS 3

/* Packets waiting for the main loop, which empties the queue every frame;
 * a cube behind a portal sends one a frame. */
#define QUEUE_LEN 8

static const uint8_t BROADCAST[ESP_NOW_ETH_ALEN] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff};

static QueueHandle_t s_events;
static bool s_up;                        /* written once on core 1, read on core 0 */
static uint16_t s_seq;                   /* used by the sender only (core 0) */
static link_dedup_t s_dedup;             /* used by the receive callback only */
static uint8_t s_peer[ESP_NOW_ETH_ALEN]; /* unicast peer; core 0 only */
static bool s_have_peer;

/* Runs in the Wi-Fi task: decode, drop repeats and hand over. */
static void on_recv(const esp_now_recv_info_t *info, const uint8_t *data, int len)
{
    static link_event_t e; /* too big for the Wi-Fi task's stack */
    if (len < 0 || len > (int)sizeof(e.packet)) {
        return;
    }
    e.type = link_type(data, (size_t)len);
    link_msg_t m;
    uint16_t seq;
    switch (e.type) {
    case LINK_HUE:
        if (!link_decode(data, (size_t)len, &m) ||
            !link_dedup_is_new(&s_dedup, info->src_addr, m.seq)) {
            return;
        }
        e.value = m.value;
        break;
    case LINK_KNOCK:
        if (!link_decode_knock(data, (size_t)len, &seq, e.knock) ||
            !link_dedup_is_new(&s_dedup, info->src_addr, seq)) {
            return;
        }
        break;
    case LINK_PORTAL: /* has its own numbering (portal.c) */
        memcpy(e.packet, data, (size_t)len);
        e.len = (size_t)len;
        break;
    default:
        return;
    }
    memcpy(e.mac, info->src_addr, sizeof(e.mac));
    e.rssi = info->rx_ctrl->rssi;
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
    ESP_LOGI(TAG, "ESP-NOW up on channel %u: double taps reach every cube on it", channel);
}

static bool is_up(void)
{
    return __atomic_load_n(&s_up, __ATOMIC_ACQUIRE);
}

static void broadcast(const uint8_t *buf, size_t len)
{
    for (int i = 0; i < REPEATS; i++) {
        const esp_err_t err = esp_now_send(BROADCAST, buf, len);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "Send failed: %s", esp_err_to_name(err));
            return;
        }
    }
}

void link_send_hue(uint32_t hue)
{
    if (!is_up()) {
        return;
    }
    const link_msg_t m = {.type = LINK_HUE, .seq = ++s_seq, .value = (uint16_t)(hue % 360)};
    uint8_t buf[LINK_MSG_SIZE];
    broadcast(buf, link_encode(&m, buf));
}

void link_send_knock(const int8_t knock[6])
{
    if (!is_up()) {
        return;
    }
    uint8_t buf[LINK_KNOCK_SIZE];
    broadcast(buf, link_encode_knock(++s_seq, knock, buf));
}

/* Makes `mac` the unicast peer. Unlike broadcasts, which go out at 1 Mbit/s,
 * packets to it use a faster rate: they are up to 800 bytes, every frame. */
static esp_err_t set_peer(const uint8_t mac[6])
{
    if (s_have_peer && memcmp(s_peer, mac, sizeof(s_peer)) == 0) {
        return ESP_OK;
    }
    if (s_have_peer) {
        esp_now_del_peer(s_peer);
        s_have_peer = false;
    }
    esp_now_peer_info_t peer = {.channel = 0, .ifidx = WIFI_IF_STA, .encrypt = false};
    memcpy(peer.peer_addr, mac, sizeof(peer.peer_addr));
    esp_err_t err = esp_now_add_peer(&peer);
    if (err != ESP_OK) {
        return err;
    }
    memcpy(s_peer, mac, sizeof(s_peer));
    s_have_peer = true;
    esp_now_rate_config_t rate = {.phymode = WIFI_PHY_MODE_11G, .rate = WIFI_PHY_RATE_24M};
    return esp_now_set_peer_rate_config(mac, &rate);
}

void link_send_portal(const uint8_t mac[6], const uint8_t *buf, size_t len)
{
    if (!is_up()) {
        return;
    }
    esp_err_t err = set_peer(mac);
    if (err == ESP_OK) {
        err = esp_now_send(mac, buf, len);
    }
    /* A lost packet is made up for by the next frame's. */
    static esp_err_t s_last;
    if (err != ESP_OK && err != s_last) {
        ESP_LOGW(TAG, "Portal send failed: %s", esp_err_to_name(err));
    }
    s_last = err;
}

bool link_poll(link_event_t *e)
{
    if (!is_up()) {
        return false;
    }
    return xQueueReceive(s_events, e, 0) == pdTRUE;
}
