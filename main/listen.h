#pragma once

#include <stdbool.h>

#include "sound.h"

/* Listens for the sound preset: reads the microphone and works out beats
 * and levels (core/sound.h) in a task on core 1. The microphone is checked
 * at startup, and only runs while listening is on. */

/* Starts the task, which checks the microphone and logs the result. */
void listen_start(void);

/* Whether the microphone passed the check. */
bool listen_ready(void);

void listen_set(bool on);

/* The latest reading; `beat` is the strongest one since the last call. */
sound_reading_t listen_read(void);
