/* Gravity cube: particles on an 8x8x8 LED cube that fall the way the cube
 * is tilted.
 *
 * Core 0 (this task) reads the IMU, runs the physics and builds frames;
 * core 1 sends them to the LEDs. The RMT send takes ~11.5 ms per changed
 * frame, so the two overlap: core 0 computes the next frame while core 1
 * sends the current one, and only waits if core 1 is still busy. Wi-Fi,
 * firmware updates and the link to other cubes run on core 1 too (ota.c,
 * link.c); core 0 takes their messages each frame. */
#include "assembly.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "fluid.h"
#include "imu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "motion.h"
#include "bmi160.h"
#include "inmp441.h"
#include "knock.h"
#include "link.h"
#include "listen.h"
#include "mic_level.h"
#include "ota.h"
#include "palette.h"
#include "panel.h"
#include "portal.h"
#include "preset.h"
#include "sdkconfig.h"
#include "telemetry.h"
#include "view.h"
#include "ws2812.h"

#include <string.h>

static const char *TAG = "cube";

/* Where each task is, kept over a restart: if the watchdog steps in, the
 * next start logs where it hung. */
typedef enum {
    AT_START,
    AT_IMU,
    AT_LINK,
    AT_PHYSICS,
    AT_SEND,
    AT_FRAME_QUEUE,
    AT_LOG,
    AT_SLEEP,
    AT_LED_WAIT,
    AT_LED_SEND,
} place_t;
static const char *const PLACES[] = {"startup",       "IMU",          "link",    "physics",
                                     "portal send",   "frame queue",  "logging", "sleep",
                                     "LEDs, waiting", "LEDs, sending"};
static RTC_NOINIT_ATTR volatile uint32_t s_main_at, s_led_at;

static const char *place(uint32_t at)
{
    return at < sizeof PLACES / sizeof PLACES[0] ? PLACES[at] : "unknown";
}

/* This frame's record, filled in along the way. */
static telemetry_t s_frame;

/* Track gravity with the gyro and triple anything else, so shaking the
 * cube sloshes the fluid. */
#define MOTION_SMOOTHING 0.05f
#define MOTION_GAIN      3.0f

/* FIFO samples read per frame at most; the FIFO holds 85. */
#define MAX_SAMPLES 48

#define LOG_EVERY 100

/* Frames without a sample until the IMU counts as lost, and between
 * attempts to start it again. */
#define IMU_LOST_FRAMES  20
#define IMU_RETRY_FRAMES 100

/* Frames from core 0 to core 1. One slot. */
static QueueHandle_t s_frames;
/* Duration of the last LED send, for the status log. */
static volatile int64_t s_led_send_us;

static void led_task(void *arg)
{
    /* The RMT interrupt runs on the core that sets the channel up. */
    ESP_ERROR_CHECK(ws2812_init(CONFIG_CUBE_LED_GPIO));
    ESP_LOGI(TAG, "%d LEDs on GPIO %d, sent from core %d", LED_COUNT, CONFIG_CUBE_LED_GPIO,
             xPortGetCoreID());
    static frame_t frame;
    for (;;) {
        s_led_at = AT_LED_WAIT;
        xQueueReceive(s_frames, &frame, portMAX_DELAY);
        s_led_at = AT_LED_SEND;
        const int64_t start = esp_timer_get_time();
        const esp_err_t err = ws2812_show(&frame);
        if (err != ESP_OK) {
            ESP_LOGW(TAG, "LED refresh failed: %s", esp_err_to_name(err));
        }
        s_led_send_us = esp_timer_get_time() - start;
    }
}

static int16_t milli(float v)
{
    return (int16_t)clampf(1000.0f * v, INT16_MIN, INT16_MAX);
}

static void pack_milli(int16_t out[3], vec3_t v)
{
    out[0] = milli(v.x);
    out[1] = milli(v.y);
    out[2] = milli(v.z);
}

/* The knock that opens a portal rebounds, which can look like a double tap;
 * ignore those for this long. */
#define PORTAL_TAP_GUARD_MS 500

static portal_t s_portal;
static knock_t s_knock;

/* Limits on the acceleration besides gravity and the rotation rate: above
 * the first pair the cube is being moved, below the second it is still.
 * Either counts until QUIET_FRAMES without a louder sample. */
#define MOVING_ACCEL_G    0.15f
#define MOVING_GYRO_RAD_S 0.4f
#define STILL_ACCEL_G     0.06f
#define STILL_GYRO_RAD_S  0.08f
#define QUIET_FRAMES      10

static void portal_find_motion(const imu_sample_t *samples, int n, vec3_t gravity,
                               const imu_batch_t *mean)
{
    static int s_since_moving = QUIET_FRAMES, s_since_stirred;
    s_since_moving++;
    s_since_stirred++;
    for (int i = 0; i < n; i++) {
        /* By length, so an estimate of gravity that lags does not count. */
        const float extra = fabsf(v3_len(samples[i].accel) - v3_len(gravity));
        const float rate = v3_len(samples[i].gyro);
        if (extra > MOVING_ACCEL_G || rate > MOVING_GYRO_RAD_S) {
            s_since_moving = 0;
        }
        if (extra > STILL_ACCEL_G || rate > STILL_GYRO_RAD_S) {
            s_since_stirred = 0;
        }
    }
    portal_set_motion(&s_portal, s_since_moving < QUIET_FRAMES, s_since_stirred >= QUIET_FRAMES,
                      mean->accel, mean->rate);
}

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void portal_start(void)
{
    uint8_t mac[6];
    ESP_ERROR_CHECK(esp_read_mac(mac, ESP_MAC_WIFI_STA));
    portal_init(&s_portal, mac);
    knock_init(&s_knock);
}

/* A double tap sorts the fluid while a portal is open. False if none is. */
static bool portal_double_tap(void)
{
    if (s_portal.state != PORTAL_OPEN) {
        return false;
    }
    if (!s_portal.sorting && now_ms() - s_portal.since_ms > PORTAL_TAP_GUARD_MS) {
        ESP_LOGI(TAG, "Double tap: sorting the fluid back");
        portal_sort(&s_portal, now_ms());
    }
    return true;
}

#if CONFIG_CUBE_LINK
static void portal_find_knock(const imu_sample_t *samples, int n, vec3_t gravity,
                              fluid_t *fluid)
{
    vec3_t jolt;
    if (!knock_update(&s_knock, samples, n, CONFIG_CUBE_KNOCK_THRESHOLD_MG / 1000.0f, &jolt)) {
        return;
    }
    s_frame.flags |= TELEMETRY_KNOCK;
    pack_milli(s_frame.jolt, jolt);
    /* The tap engine misses some double taps. Checked before this knock can
     * open a portal, so the pair that opens one does not sort it. */
    if (s_knock.pair) {
        portal_double_tap();
    }
    portal_knock_t k;
    portal_knocked(&s_portal, fluid, jolt, gravity, (uint16_t)esp_random(), now_ms(), &k);
    int8_t bytes[PORTAL_KNOCK_SIZE];
    memcpy(bytes, &k, sizeof bytes);
    link_send_knock(bytes);
    if (s_portal.state == PORTAL_APART) {
        ESP_LOGI(TAG, "Knock: jolt (%.2f, %.2f, %.2f) g", jolt.x, jolt.y, jolt.z);
    }
}
#endif

static void portal_event(const link_event_t *e, fluid_t *fluid, uint32_t *hue)
{
    if (e->type == LINK_KNOCK) {
        s_frame.flags |= TELEMETRY_HEARD;
        portal_knock_t k;
        memcpy(&k, e->knock, sizeof k);
        portal_heard_knock(&s_portal, fluid, e->mac, &k, (uint16_t)esp_random(), now_ms());
    } else {
        s_frame.packets++;
        s_frame.rssi = (int8_t)e->rssi;
        portal_receive(&s_portal, fluid, e->mac, e->packet, e->len, hue, now_ms());
    }
}

static void portal_telemetry(const fluid_t *fluid)
{
    const portal_t *p = &s_portal;
    s_frame.flags |= (p->moving ? TELEMETRY_MOVING : 0) | (p->still ? TELEMETRY_STILL : 0);
    s_frame.jump = milli(s_knock.jump);
    s_frame.state = p->state;
    s_frame.face = -1;
    if (p->state != PORTAL_APART) {
        s_frame.flags |= (p->leader ? TELEMETRY_LEADER : 0) | (p->sorting ? TELEMETRY_SORTING : 0);
        s_frame.face = p->face;
        s_frame.agree = (int8_t)(100.0f * p->agree);
        s_frame.open = (uint8_t)__builtin_popcountll(fluid->open);
        s_frame.batch = (uint8_t)p->batch_n;
    }
}

/* Log what changed since the last frame, and the fluid once in a while. */
static void portal_log(const fluid_t *fluid, uint32_t loops)
{
    static portal_state_t s_state = PORTAL_APART;
    static bool s_sorting;
    static int s_face = -1, s_turn;
    static uint16_t s_session;
    /* A new session can take over from one whose other cube fell silent. */
    if (s_portal.state != s_state || s_portal.session != s_session) {
        s_state = s_portal.state;
        s_session = s_portal.session;
        if (s_state == PORTAL_OPEN) {
            s_face = -1;
        } else if (s_state == PORTAL_APART) {
            ESP_LOGI(TAG, "Portal closed with %d particles, %d of them guests", fluid->n,
                     fluid_guest_count(fluid));
        }
    }
    if (s_state == PORTAL_OPEN &&
        (s_portal.face != s_face || s_portal.turn != s_turn)) {
        /* Where the other cube's axes point in this cube's. */
        const turn_t *t = &s_portal.to_me;
        static const char AXES[] = "xyz";
        ESP_LOGI(TAG,
                 "Portal %s %s to cube %02x:%02x:%02x; its (x, y, z) is my (%c%c, %c%c, %c%c)",
                 s_face < 0 ? "open through" : "corrected to", portal_face_name(s_portal.face),
                 s_portal.peer[3], s_portal.peer[4], s_portal.peer[5], t->sign[0] < 0 ? '-' : '+',
                 AXES[t->axis[0]], t->sign[1] < 0 ? '-' : '+', AXES[t->axis[1]],
                 t->sign[2] < 0 ? '-' : '+', AXES[t->axis[2]]);
        s_face = s_portal.face;
        s_turn = s_portal.turn;
    }
    if (s_sorting && !s_portal.sorting) {
        ESP_LOGI(TAG, "Sorted: %d particles, %d guests", fluid->n, fluid_guest_count(fluid));
    }
    s_sorting = s_portal.sorting;
    if (s_state != PORTAL_APART && loops % LOG_EVERY == 0) {
        ESP_LOGI(TAG, "Portal: %d particles, %d guests", fluid->n, fluid_guest_count(fluid));
    }
}

static int s_preset; /* PRESET_OTHER for a hue off the list */
static palette_t s_palette;

/* Fewer colours while a portal is open, so the two fluids, in opposite
 * hues, stay apart to the eye. */
#define PORTAL_SPREAD 0.4f

/* Change to a hue, or with PRESET_SOUND_HUE to the sound preset. False
 * without a microphone for that. */
static bool set_preset(uint32_t value, uint32_t *hue)
{
    const int preset = preset_find(value);
    if (preset == PRESET_SOUND) {
        if (!listen_ready()) {
            return false;
        }
        palette_start(&s_palette, *hue);
    } else {
        *hue = value;
    }
    s_preset = preset;
    listen_set(preset == PRESET_SOUND);
    return true;
}

/* The sound preset's part of a frame: sets the hue and returns the palette,
 * NULL in any other preset. */
static const palette_t *sound_colours(uint32_t *hue, uint32_t loops)
{
    if (s_preset != PRESET_SOUND) {
        return NULL;
    }
    const sound_reading_t r = listen_read();
    palette_step(&s_palette, &r);
    if (s_portal.state != PORTAL_APART) {
        s_palette.spread *= PORTAL_SPREAD;
    }
    if (s_portal.state != PORTAL_APART && !s_portal.leader) {
        s_palette.hue = (float)*hue; /* the other cube sets the colour */
    } else {
        *hue = (uint32_t)s_palette.hue % 360;
    }
    s_frame.bass_db = (int8_t)clampf(r.bass_db, INT8_MIN, 0.0f);
    s_frame.bass = (uint8_t)(100.0f * r.bass);
    s_frame.beat = r.beat < 0.0f ? 0 : (uint8_t)(1.0f + 100.0f * r.beat);
    if (loops % LOG_EVERY == 0) {
        ESP_LOGI(TAG, "Sound: bass %.0f dB, %d beats so far%s", r.bass_db, s_palette.beats,
                 r.quiet ? ", quiet" : "");
    }
    return &s_palette;
}

#if CONFIG_CUBE_ASSEMBLY_PATTERN
/* Show the assembly pattern for good. The image counts as working once
 * the pattern is out, so updates over Wi-Fi keep it. */
static void assembly_pattern(void)
{
    ESP_LOGI(TAG, "Assembly pattern: each edge shows the colour of the panel across it");
    for (int p = 0; p < PANEL_COUNT; p++) {
        ESP_LOGI(TAG, "  %d %-6s %s", p, panel_name(p), assembly_color_name(p));
    }
    static frame_t frame;
    assembly_frame(&frame);
    xQueueSend(s_frames, &frame, portMAX_DELAY);
    ota_app_ok();
    /* Keep handing it over, for panels plugged in later (ws2812.h). */
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
        xQueueSend(s_frames, &frame, portMAX_DELAY);
    }
}
#endif

#if CONFIG_CUBE_MIC_TEST
/* Samples behind each line of the log: five lines a second. */
#define MIC_BLOCK  128
#define MIC_BLOCKS (INMP441_RATE_HZ / 5 / MIC_BLOCK)

/* Log the microphone's level for good. The image counts as working once
 * the test runs, so updates over Wi-Fi keep it, whatever the wiring. */
static void mic_test(void)
{
    ESP_LOGI(TAG, "Microphone test: SCK GPIO %d, WS GPIO %d, SD GPIO %d", CONFIG_CUBE_MIC_SCK,
             CONFIG_CUBE_MIC_WS, CONFIG_CUBE_MIC_SD);
    ESP_ERROR_CHECK(inmp441_init(CONFIG_CUBE_MIC_SCK, CONFIG_CUBE_MIC_WS, CONFIG_CUBE_MIC_SD));
    ota_app_ok();

    static int32_t slots[MIC_BLOCK * 2];
    for (;;) {
        mic_level_t level;
        mic_level_init(&level);
        for (int i = 0; i < MIC_BLOCKS; i++) {
            const esp_err_t err = inmp441_read(slots, MIC_BLOCK);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Microphone read failed: %s", esp_err_to_name(err));
                continue;
            }
            mic_level_add(&level, slots, MIC_BLOCK);
        }
        ESP_LOGI(TAG, "Mic: left %4.0f dB, right %4.0f dB: %s", mic_slot_db(&level.left),
                 mic_slot_db(&level.right), mic_verdict_text(mic_level_verdict(&level)));
    }
}
#endif

void app_main(void)
{
    ESP_LOGI(TAG, "Gravity cube, %dx%dx%d", CUBE_SIZE, CUBE_SIZE, CUBE_SIZE);

#if CONFIG_CUBE_PANEL_WIRING_ROWS
    panel_set_wiring(PANEL_WIRING_ROWS);
#else
    panel_set_wiring(PANEL_WIRING_ZIGZAG);
#endif

    /* Joins Wi-Fi on core 1 while the rest starts up. */
    ota_start();
    /* Why the chip started, as esp_reset_reason_t: 1 power on, 3 software,
     * 4 panic, 5-7 watchdog, 9 brownout. Logged once the log is kept. */
    ESP_LOGI(TAG, "Reset reason %d", (int)esp_reset_reason());
    const esp_reset_reason_t reason = esp_reset_reason();
    if (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT ||
        reason == ESP_RST_WDT) {
        ESP_LOGE(TAG, "Crashed or hung: main loop at %s, LED task at %s", place(s_main_at),
                 place(s_led_at));
    }
    s_main_at = AT_START;

    s_frames = xQueueCreate(1, sizeof(frame_t));
    xTaskCreatePinnedToCore(led_task, "leds", 4096, NULL, 5, NULL, 1);

#if CONFIG_CUBE_ASSEMBLY_PATTERN
    assembly_pattern();
#elif CONFIG_CUBE_MIC_TEST
    mic_test();
#endif

    listen_start();
    bool have_imu = bmi160_init() == ESP_OK;
    if (!have_imu) {
        ESP_LOGW(TAG, "No BMI160: check the wiring (README.md#wiring). "
                      "Running with gravity towards z == 0, no spin or taps.");
    }
    int imu_misses = 0;

    static fluid_t fluid;
    fluid_init(&fluid);
    fluid_populate(&fluid, FLUID_PARTICLES);
    ESP_LOGI(TAG, "%d fluid particles; double-tap the cube for the next preset", FLUID_PARTICLES);
    uint32_t hue = FLUID_HUE;

    motion_filter_t motion;
    motion_filter_init(&motion, MOTION_SMOOTHING, MOTION_GAIN);

    portal_start();

    static imu_sample_t samples[MAX_SAMPLES];
    static frame_t frame;
    /* No IMU (or no new sample): gravity towards z == 0. */
    imu_batch_t imu;
    imu_batch_init(&imu);
    uint32_t loops = 0;
    TickType_t wake = xTaskGetTickCount();
    /* A main loop that hangs restarts the cube. */
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));

    for (;;) {
        esp_task_wdt_reset();
        s_main_at = AT_IMU;
        memset(&s_frame, 0, sizeof s_frame);
        if (!have_imu && loops % IMU_RETRY_FRAMES == 0 && bmi160_init() == ESP_OK) {
            have_imu = true;
            imu_misses = 0;
            ESP_LOGI(TAG, "BMI160 is back");
        }
        bool double_tap = have_imu && bmi160_double_tap();
        s_frame.flags |= double_tap ? TELEMETRY_DOUBLE_TAP : 0;
        if (double_tap && portal_double_tap()) {
            double_tap = false;
        }
        if (double_tap) {
            const uint32_t value = preset_hue(preset_next(s_preset, listen_ready()));
            set_preset(value, &hue);
            ESP_LOGI(TAG, "Double tap: %s", preset_name(s_preset));
            link_send_hue(value);
        }

        /* Every sample since the last frame: the gyro is integrated over
         * all of them, and their mean is this frame's acceleration. */
        const int n = have_imu ? bmi160_read(samples, MAX_SAMPLES) : 0;
        /* A frame brings three or four samples. */
        imu_misses = n > 0 ? 0 : imu_misses + 1;
        if (have_imu && imu_misses == IMU_LOST_FRAMES) {
            ESP_LOGW(TAG, "BMI160 stopped answering: check its wires");
            have_imu = false;
        }
        imu_batch(&imu, samples, n, BMI160_SAMPLE_MS / 1000.0f);
        /* Until the filter has its first reading, gravity is unknown. */
        if (motion.primed) {
#if CONFIG_CUBE_LINK
            portal_find_knock(samples, n, motion.gravity, &fluid);
#endif
            portal_find_motion(samples, n, motion.gravity, &imu);
        }
        s_main_at = AT_LINK;
        static link_event_t e;
        while (link_poll(&e)) {
            if (e.type != LINK_HUE) {
                portal_event(&e, &fluid, &hue);
                continue;
            }
            const bool ok = set_preset(e.value, &hue);
            ESP_LOGI(TAG, "Hue %u (%s) from another cube (%d dBm)%s", e.value,
                     preset_name(preset_find(e.value)), e.rssi, ok ? "" : ": no microphone");
        }

        const int64_t start = esp_timer_get_time();
        s_main_at = AT_PHYSICS;
        fluid_set_rotation(&fluid, imu.rotation);
        const vec3_t accel = motion_filter_apply(&motion, imu.accel, imu.rotation);
        portal_update(&s_portal, &fluid, motion.gravity, now_ms());
        fluid_step(&fluid, accel);
        s_main_at = AT_SEND;
        static uint8_t packet[PORTAL_PACKET_MAX];
        const size_t len = portal_send(&s_portal, &fluid, hue, packet);
        if (len > 0) {
            link_send_portal(s_portal.peer, packet, len);
        }
        const int64_t physics_us = esp_timer_get_time() - start;

        const palette_t *palette = sound_colours(&hue, loops);
        view_frame(&fluid, hue, palette, &frame);
        s_main_at = AT_FRAME_QUEUE;
        xQueueSend(s_frames, &frame, portMAX_DELAY);
        s_main_at = AT_LOG;
        const int64_t frame_us = esp_timer_get_time() - start;

        ++loops;
        s_frame.ms = (uint32_t)(esp_timer_get_time() / 1000);
        s_frame.flags |= have_imu ? TELEMETRY_IMU : 0;
        pack_milli(s_frame.accel, imu.accel);
        pack_milli(s_frame.gravity, motion.gravity);
        pack_milli(s_frame.gyro, imu.rate);
        s_frame.particles = (uint16_t)fluid.n;
        s_frame.guests = (uint16_t)fluid_guest_count(&fluid);
        s_frame.physics_us = (uint16_t)physics_us;
        s_frame.frame_us = (uint16_t)frame_us;
        s_frame.hue = (uint16_t)hue;
        portal_telemetry(&fluid);
        telemetry_add(&s_frame);
        portal_log(&fluid, loops);
        if (loops % LOG_EVERY == 0) {
            ESP_LOGI(TAG,
                     "Loop %lu: accel (%.2f, %.2f, %.2f) |%.2f| g, gyro (%.2f, %.2f, %.2f) rad/s, "
                     "physics %lld us, frame %lld us, LED send %lld us",
                     (unsigned long)loops, imu.accel.x, imu.accel.y, imu.accel.z, v3_len(imu.accel),
                     imu.rate.x, imu.rate.y, imu.rate.z, physics_us, frame_us, s_led_send_us);
        }
        if (loops == LOG_EVERY) {
            ota_app_ok();
        }

        s_main_at = AT_SLEEP;
        /* Fixed step rate: the physics constants are per step. If a frame
         * ran over, still give the idle task a tick. */
        if (xTaskDelayUntil(&wake, pdMS_TO_TICKS(CONFIG_CUBE_FRAME_MS)) == pdFALSE) {
            vTaskDelay(1);
            wake = xTaskGetTickCount();
        }
    }
}
