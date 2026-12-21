/* The fluid on the cube's surface: each voxel the fluid fills lights the
 * LEDs over it. */
#pragma once

#include <stdint.h>

#include "fluid.h"
#include "frame.h"
#include "palette.h"

/* Clear the frame and light every LED over a voxel the fluid fills, in
 * `hue` plus the fluid's tint there; while a portal is open, another cube's
 * fluid in the opposite hue. A palette adds its own hues on top; NULL for
 * none. */
void view_frame(const fluid_t *f, uint32_t hue, const palette_t *palette, frame_t *frame);
