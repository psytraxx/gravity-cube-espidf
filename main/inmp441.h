/* INMP441 microphone on I2S, read in both slots of the stereo frame. */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#define INMP441_RATE_HZ 16000

/* Start the clocks and wait until the microphone has started up. */
esp_err_t inmp441_init(int sck, int ws, int sd);

/* Wait for `frames` pairs of 32-bit slots, left first. */
esp_err_t inmp441_read(int32_t *slots, int frames);
