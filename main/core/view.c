#include "view.h"

#include <math.h>

#include "color.h"
#include "panel.h"

static bool on_surface(cell_t c)
{
    const uint8_t end = CUBE_SIZE - 1;
    return c.x == 0 || c.y == 0 || c.z == 0 || c.x == end || c.y == end || c.z == end;
}

void view_frame(const fluid_t *f, uint32_t hue, const palette_t *palette, frame_t *frame)
{
    frame_clear(frame);
    for (uint8_t z = 0; z < CUBE_SIZE; z++) {
        for (uint8_t y = 0; y < CUBE_SIZE; y++) {
            for (uint8_t x = 0; x < CUBE_SIZE; x++) {
                const cell_t c = {x, y, z};
                if (on_surface(c) && fluid_lit(f, c)) {
                    const int base = (int)hue + (fluid_is_guest(f, c) ? 180 : 0);
                    const int tint = (int)lrintf(
                        fluid_tint(f, c) + (palette ? palette_offset(palette, c) : 0.0f));
                    frame_set(frame, c, color_from_hue((uint32_t)(base + 720 + tint)));
                }
            }
        }
    }
}
