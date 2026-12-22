/* The presets a double tap steps through: five colours, then sound. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define PRESET_COUNT 6
#define PRESET_SOUND (PRESET_COUNT - 1) /* the fluid follows the microphone */
#define PRESET_OTHER (-1)               /* a hue that is not in the list */

/* What stands for the sound preset where a hue is sent (link_msg.h). */
#define PRESET_SOUND_HUE 360

/* The preset after `preset`; without `sound` that preset is left out. */
int preset_next(int preset, bool sound);

/* Its hue in degrees, PRESET_SOUND_HUE for sound. */
uint32_t preset_hue(int preset);

/* The preset with this hue, else PRESET_OTHER. */
int preset_find(uint32_t hue);

const char *preset_name(int preset);
