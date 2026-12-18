/* The cube's WS2812 chain, through Espressif's led_strip component on
 * one RMT channel. */
#pragma once

#include "esp_err.h"
#include "frame.h"

/* Set up the RMT channel. Its interrupt runs on the calling core. */
esp_err_t ws2812_init(int gpio);

/* Send a frame and wait until it is out (about 11.5 ms for 384 LEDs).
 * An unchanged frame only goes out once a second: a settled cube keeps the
 * data line mostly quiet, and LEDs powered up late still catch up. */
esp_err_t ws2812_show(const frame_t *frame);
