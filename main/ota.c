#include "ota.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_event.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "link.h"
#include "mdns.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
#include "telemetry.h"

static const char *TAG = "ota";

/* Core 0 is busy with the physics. */
#define NET_CORE 1

/* How long a new image has to reach the network and run the main loop. */
#define VERIFY_TIMEOUT_MS (120 * 1000)

/* Time for the reply to leave before the restart. */
#define RESTART_DELAY_MS 500
/* Time for the goodbye to the router to go out. */
#define SIGN_OFF_MS 200

/* Reconnect delay after a dropped or failed join: doubles per failure. */
#define RECONNECT_MIN_MS 1000
#define RECONNECT_MAX_MS (8 * 1000)
/* A join that brought neither an address nor an error by then is started
 * over. */
#define JOIN_TIMEOUT_MS (20 * 1000)

#define GOT_IP BIT0
#define APP_OK BIT1

/* Log kept for GET /log: the first LOG_BOOT bytes since startup stay, the
 * rest holds the latest lines and wraps round. */
#define LOG_SIZE 8192
#define LOG_BOOT 3072

static char s_log[LOG_SIZE];
static size_t s_log_pos;
static bool s_log_wrapped;
static SemaphoreHandle_t s_log_lock;

static EventGroupHandle_t s_events;
static esp_timer_handle_t s_reconnect_timer;
static uint32_t s_reconnect_ms = RECONNECT_MIN_MS;
static bool s_joining;    /* a join is under way */
static bool s_restarting; /* signing off on purpose */

static bool wifi_enabled(void)
{
    return CONFIG_CUBE_WIFI_SSID[0] != '\0';
}

/* Fires reconnect() after `ms`, in place of whatever was set before. */
static void retry_in(uint32_t ms)
{
    esp_timer_stop(s_reconnect_timer);
    const esp_err_t err = esp_timer_start_once(s_reconnect_timer, ms * 1000ULL);
    /* Invalid state: another task has just set it, which will do. */
    if (err != ESP_ERR_INVALID_STATE) {
        ESP_ERROR_CHECK(err);
    }
}

static void join(void)
{
    /* Runs out unless an address or an error comes first. Set before
     * connecting, so that it does not replace the pause after an error. */
    retry_in(JOIN_TIMEOUT_MS);
    const esp_err_t err = esp_wifi_connect();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wi-Fi connect: %s", esp_err_to_name(err));
    }
}

/* Either the pause after a failed join is over, or a join hangs. */
static void reconnect(void *arg)
{
    if (s_joining) {
        ESP_LOGW(TAG, "Wi-Fi join hangs, starting over");
        s_joining = false;
        /* Brings the disconnected event, and with it the next attempt. If
         * it does not, this timer does. */
        retry_in(RECONNECT_MAX_MS);
        esp_wifi_disconnect();
        return;
    }
    s_joining = true;
    join();
}

static void on_wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        s_joining = true;
        join();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        if (s_restarting) {
            return;
        }
        s_joining = false;
        const wifi_event_sta_disconnected_t *event = data;
        ESP_LOGW(TAG, "Wi-Fi disconnected (reason %d), retrying in %lu ms", event->reason,
                 (unsigned long)s_reconnect_ms);
        xEventGroupClearBits(s_events, GOT_IP);
        retry_in(s_reconnect_ms);
        s_reconnect_ms =
            s_reconnect_ms * 2 > RECONNECT_MAX_MS ? RECONNECT_MAX_MS : s_reconnect_ms * 2;
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        const ip_event_got_ip_t *event = data;
        ESP_LOGI(TAG, "Wi-Fi up: http://" IPSTR "/ or http://%s.local/", IP2STR(&event->ip_info.ip),
                 CONFIG_CUBE_HOSTNAME);
        s_reconnect_ms = RECONNECT_MIN_MS;
        s_joining = false;
        esp_timer_stop(s_reconnect_timer);
        xEventGroupSetBits(s_events, GOT_IP);
    }
}

/* NVS (the Wi-Fi driver keeps its calibration there) and the event loop. */
static void radio_base_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);
    ESP_ERROR_CHECK(esp_event_loop_create_default());
}

#if CONFIG_CUBE_LINK
/* No network: start the radio for the cube link alone, on a fixed channel. */
static void radio_only_init(void)
{
    radio_base_init();
    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_channel(CONFIG_CUBE_LINK_CHANNEL, WIFI_SECOND_CHAN_NONE));
}
#endif

static void wifi_init(void)
{
    radio_base_init();
    ESP_ERROR_CHECK(esp_netif_init());
    esp_netif_t *netif = esp_netif_create_default_wifi_sta();
    ESP_ERROR_CHECK(esp_netif_set_hostname(netif, CONFIG_CUBE_HOSTNAME));

    const esp_timer_create_args_t timer = {.callback = reconnect, .name = "wifi_retry"};
    ESP_ERROR_CHECK(esp_timer_create(&timer, &s_reconnect_timer));

    const wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, on_wifi_event, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, on_wifi_event, NULL));

    wifi_config_t config = {0};
    strlcpy((char *)config.sta.ssid, CONFIG_CUBE_WIFI_SSID, sizeof(config.sta.ssid));
    strlcpy((char *)config.sta.password, CONFIG_CUBE_WIFI_PASSWORD, sizeof(config.sta.password));
    config.sta.threshold.authmode =
        CONFIG_CUBE_WIFI_PASSWORD[0] != '\0' ? WIFI_AUTH_WPA2_PSK : WIFI_AUTH_OPEN;
    /* Ignore WPA3 compatibility (RSN override) elements. Some routers, such as
     * the FRITZ!Box 4040, advertise an RSNXE override in the beacon but leave
     * it out of 4-way handshake message 3, which fails every join with reason
     * 17 (IE differs in 4-way handshake). */
    config.sta.disable_wpa3_compatible_mode = 1;
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &config));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_LOGI(TAG, "Joining Wi-Fi \"%s\"", CONFIG_CUBE_WIFI_SSID);
}

static void mdns_init_cube(void)
{
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(CONFIG_CUBE_HOSTNAME));
    ESP_ERROR_CHECK(mdns_instance_name_set("Gravity cube"));
    ESP_ERROR_CHECK(mdns_service_add(NULL, "_http", "_tcp", 80, NULL, 0));
}

/* Keeps every log line besides printing it. */
static int log_line(const char *format, va_list args)
{
    static char line[256];
    va_list copy;
    va_copy(copy, args);
    xSemaphoreTake(s_log_lock, portMAX_DELAY);
    vsnprintf(line, sizeof(line), format, copy);
    for (const char *c = line; *c; c++) {
        s_log[s_log_pos++] = *c;
        if (s_log_pos == LOG_SIZE) {
            s_log_pos = LOG_BOOT;
            s_log_wrapped = true;
        }
    }
    xSemaphoreGive(s_log_lock);
    va_end(copy);
    return vprintf(format, args);
}

/* With a token set, updates need "Authorization: Bearer <token>". */
static bool authorized(httpd_req_t *req)
{
    static const char expected[] = "Bearer " CONFIG_CUBE_OTA_TOKEN;
    if (CONFIG_CUBE_OTA_TOKEN[0] == '\0') {
        return true;
    }
    char header[sizeof(expected) + 1];
    return httpd_req_get_hdr_value_str(req, "Authorization", header, sizeof(header)) == ESP_OK &&
           strcmp(header, expected) == 0;
}

/* The running version, and where to find the rest. */
static esp_err_t get_status(httpd_req_t *req)
{
    const esp_app_desc_t *app = esp_app_get_description();
    char status[384];
    snprintf(status, sizeof(status),
             "%s %s, running from %s\nhost %s, up %lld s, %lu bytes free\n\n"
             "/log        startup messages and the latest log lines\n"
             "/telemetry  the last frames as CSV; ?after=<seq> for newer ones only\n",
             app->project_name, app->version, esp_ota_get_running_partition()->label,
             CONFIG_CUBE_HOSTNAME, esp_timer_get_time() / 1000000,
             (unsigned long)esp_get_free_heap_size());
    httpd_resp_set_type(req, "text/plain");
    return httpd_resp_sendstr(req, status);
}

/* A "# now=<ms>" line to line up the clocks, the column names, and a line
 * for every frame after ?after=<seq>. */
static esp_err_t get_telemetry(httpd_req_t *req)
{
    uint32_t after = 0;
    char query[32], value[12];
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK &&
        httpd_query_key_value(query, "after", value, sizeof(value)) == ESP_OK) {
        after = strtoul(value, NULL, 10);
    }
    static char buf[2048]; /* the server handles one request at a time */
    httpd_resp_set_type(req, "text/csv");
    size_t len = (size_t)snprintf(buf, sizeof(buf), "# now=%lld\n" TELEMETRY_COLUMNS,
                                  esp_timer_get_time() / 1000);
    telemetry_t t;
    /* At most one ring full, or a slow reader would never be done. */
    for (int i = 0; i < TELEMETRY_FRAMES && telemetry_next(after, &t); i++) {
        after = t.seq;
        if (sizeof(buf) - len < 256) {
            if (httpd_resp_send_chunk(req, buf, (ssize_t)len) != ESP_OK) {
                return ESP_FAIL;
            }
            len = 0;
        }
        len += telemetry_format(&t, buf + len, sizeof(buf) - len);
    }
    if (httpd_resp_send_chunk(req, buf, (ssize_t)len) != ESP_OK) {
        return ESP_FAIL;
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t get_log(httpd_req_t *req)
{
    /* Sent from a copy, so a slow client does not hold up the main loop. */
    static char copy[LOG_SIZE];
    xSemaphoreTake(s_log_lock, portMAX_DELAY);
    memcpy(copy, s_log, sizeof(copy));
    const size_t pos = s_log_pos;
    const bool wrapped = s_log_wrapped;
    xSemaphoreGive(s_log_lock);

    httpd_resp_set_type(req, "text/plain");
    if (wrapped) {
        httpd_resp_send_chunk(req, copy, LOG_BOOT);
        httpd_resp_sendstr_chunk(req, "\n[...]\n");
        httpd_resp_send_chunk(req, copy + pos, LOG_SIZE - pos);
        if (pos > LOG_BOOT) {
            httpd_resp_send_chunk(req, copy + LOG_BOOT, pos - LOG_BOOT);
        }
    } else if (pos > 0) {
        httpd_resp_send_chunk(req, copy, pos);
    }
    return httpd_resp_send_chunk(req, NULL, 0);
}

/* Leave the network before a restart. Otherwise the router takes the cube
 * for still connected and may turn it away when it comes back. */
static void sign_off(void)
{
    s_restarting = true;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(SIGN_OFF_MS));
    esp_wifi_stop();
}

/* The body is the app image, build/gravity-cube.bin. */
static esp_err_t post_ota(httpd_req_t *req)
{
    if (!authorized(req)) {
        return httpd_resp_send_err(req, HTTPD_401_UNAUTHORIZED, "Wrong or missing token");
    }
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    if (req->content_len == 0 || req->content_len > slot->size) {
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Image empty or too big");
    }
    ESP_LOGI(TAG, "Receiving %u bytes into %s", (unsigned)req->content_len, slot->label);

    /* Erases as it goes rather than the whole slot up front, so flash
     * stalls the physics for short moments only. */
    esp_ota_handle_t ota;
    esp_err_t err = esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota);
    if (err != ESP_OK) {
        return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, esp_err_to_name(err));
    }

    /* The server handles one request at a time. */
    static char buf[4096];
    size_t left = req->content_len;
    while (left > 0) {
        const int n = httpd_req_recv(req, buf, left < sizeof(buf) ? left : sizeof(buf));
        if (n <= 0) {
            ESP_LOGW(TAG, "Upload broke off with %u bytes to go", (unsigned)left);
            esp_ota_abort(ota);
            return ESP_FAIL;
        }
        err = esp_ota_write(ota, buf, n);
        if (err != ESP_OK) {
            esp_ota_abort(ota);
            return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, esp_err_to_name(err));
        }
        left -= n;
    }

    /* Checks the image: chip, header and checksum. */
    err = esp_ota_end(ota);
    if (err == ESP_OK) {
        err = esp_ota_set_boot_partition(slot);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Update rejected: %s", esp_err_to_name(err));
        return httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, esp_err_to_name(err));
    }

    ESP_LOGI(TAG, "Update written to %s, restarting", slot->label);
    httpd_resp_sendstr(req, "Update written, restarting\n");
    vTaskDelay(pdMS_TO_TICKS(RESTART_DELAY_MS));
    sign_off();
    esp_restart();
    return ESP_OK;
}

static void server_start(void)
{
    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.core_id = NET_CORE;
    config.stack_size = 8192;
    httpd_handle_t server;
    ESP_ERROR_CHECK(httpd_start(&server, &config));
    static const httpd_uri_t status = {.uri = "/", .method = HTTP_GET, .handler = get_status};
    static const httpd_uri_t log = {.uri = "/log", .method = HTTP_GET, .handler = get_log};
    static const httpd_uri_t telemetry = {
        .uri = "/telemetry", .method = HTTP_GET, .handler = get_telemetry};
    static const httpd_uri_t update = {.uri = "/ota", .method = HTTP_POST, .handler = post_ota};
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &status));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &log));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &telemetry));
    ESP_ERROR_CHECK(httpd_register_uri_handler(server, &update));
}

/* A new image stays only once it is on the network and the main loop runs;
 * otherwise go back to the previous one, which could take updates. */
static void verify_image(void)
{
    esp_ota_img_states_t state;
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
        state != ESP_OTA_IMG_PENDING_VERIFY) {
        return;
    }
    ESP_LOGI(TAG, "New firmware: waiting for Wi-Fi and the main loop before keeping it");
    const EventBits_t need = APP_OK | (wifi_enabled() ? GOT_IP : 0);
    const EventBits_t got =
        xEventGroupWaitBits(s_events, need, pdFALSE, pdTRUE, pdMS_TO_TICKS(VERIFY_TIMEOUT_MS));
    if ((got & need) == need) {
        ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
        ESP_LOGI(TAG, "New firmware kept");
    } else {
        ESP_LOGE(TAG, "New firmware failed its check, going back to the previous one");
        sign_off();
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }
}

static void net_task(void *arg)
{
    if (wifi_enabled()) {
        wifi_init();
        mdns_init_cube();
        server_start();
    } else {
        ESP_LOGW(TAG, "No Wi-Fi SSID set: no updates over Wi-Fi");
#if CONFIG_CUBE_LINK
        radio_only_init();
#endif
    }
#if CONFIG_CUBE_LINK
    link_start();
#endif
    verify_image();
    vTaskDelete(NULL);
}

void ota_start(void)
{
    s_log_lock = xSemaphoreCreateMutex();
    esp_log_set_vprintf(log_line);
    s_events = xEventGroupCreate();
    xTaskCreatePinnedToCore(net_task, "net", 4096, NULL, 4, NULL, NET_CORE);
}

void ota_app_ok(void)
{
    xEventGroupSetBits(s_events, APP_OK);
}
