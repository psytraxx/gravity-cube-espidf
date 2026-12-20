/* Fluid particles, and the voxel cells they fill. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "vec3.h"

typedef struct {
    vec3_t pos; /* 0.0 .. CUBE_SIZE on each axis; voxel c spans [c, c + 1) */
    vec3_t vel; /* cells per step */
    float tint; /* hue offset in degrees, carried along with the fluid */
    bool guest; /* another cube's fluid, poured in through a portal */
} particle_t;

typedef struct {
    uint8_t x, y, z;
} cell_t;
