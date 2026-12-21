#include "preset.h"

#include "config.h"

/* At least 45 degrees apart: the fluid's tints spread 40 either side. */
static const struct {
    const char *name;
    uint32_t hue;
} PRESETS[PRESET_COUNT] = {
    {"green", FLUID_HUE}, {"blue", 230},  {"purple", 285},
    {"red", 355},         {"orange", 40}, {"sound", PRESET_SOUND_HUE},
};

int preset_next(int preset, bool sound)
{
    const int next = (preset + 1) % PRESET_COUNT;
    return next == PRESET_SOUND && !sound ? 0 : next;
}

uint32_t preset_hue(int preset)
{
    return PRESETS[preset].hue;
}

int preset_find(uint32_t hue)
{
    for (int i = 0; i < PRESET_COUNT; i++) {
        if (PRESETS[i].hue == hue) {
            return i;
        }
    }
    return PRESET_OTHER;
}

const char *preset_name(int preset)
{
    return preset < 0 ? "other" : PRESETS[preset].name;
}
