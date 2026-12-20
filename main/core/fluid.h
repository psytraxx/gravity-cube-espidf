/* Fluid: an incompressible FLIP fluid (inviscid Navier-Stokes) on the
 * cube's 8x8x8 voxels.
 *
 * Particles carry the fluid's velocity. Each step they are accelerated by
 * gravity and by the cube's rotation, move, and are pushed apart so they
 * stay evenly spread. Their velocity is then spread onto a staggered (MAC)
 * grid with one cell per voxel, where a Gauss-Seidel pressure solve makes
 * the flow divergence-free against the cube's walls. The particles take
 * back the change in grid velocity (FLIP, blended with a little of the
 * grid velocity itself to damp noise). A voxel lights while particles
 * fill it.
 *
 * One face can be opened as a portal to another cube (core/portal.h):
 * fluid then leaves through its open cells, into `out`, and the other
 * cube's fluid comes in with fluid_add.
 *
 * Units are cells and steps: positions run from 0.0 to CUBE_SIZE, voxel c
 * spans [c, c + 1), velocities are cells per step. */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "config.h"
#include "particle.h"

#define FLUID_CELLS (CUBE_SIZE * CUBE_SIZE * CUBE_SIZE)
/* Faces carrying one velocity component: one more than the cells along
 * that component's axis. */
#define FLUID_FACES ((CUBE_SIZE + 1) * CUBE_SIZE * CUBE_SIZE)

/* Maximum velocity per axis, in cells per step: a particle never skips a
 * cell. */
#define FLUID_MAX_VELOCITY 1.0f

/* Faces of the cube: 2 * axis, plus 1 for the far side (x == 7, ...). */
#define FLUID_NO_FACE (-1)
/* Cell (u, v) of a face in a 64-bit map: u and v run along the two other
 * axes, in x, y, z order. */
#define FLUID_FACE_CELL(u, v) (1ULL << ((u) + CUBE_SIZE * (v)))

/* Particles that can wait in `out`; once it is full the face is a wall. */
#define FLUID_OUT_MAX 96

/* A cell with fluid, for the pressure solve (fluid.c). */
typedef struct {
    uint16_t x0, y0, z0; /* its -x, -y and -z faces */
    uint8_t faces;       /* the faces the solve may change */
    float inv_open;      /* 1 / their number */
    float outflow;       /* spreads the cell out if packed */
} solve_cell_t;

typedef struct {
    particle_t p[FLUID_CAPACITY];
    int n;
    /* The face open as a portal, or FLUID_NO_FACE, and its open cells. */
    int face;
    uint64_t open;
    /* Sorting: guests make for the open face and leave through any of its
     * cells; everything else stays. */
    bool sort;
    /* Particles that left, just outside the face. The caller takes them
     * and sets n_out back to 0. */
    particle_t out[FLUID_OUT_MAX];
    int n_out;
    /* Face velocities per axis after the pressure solve, before it, and
     * the particle weight behind each (0: no particle nearby). */
    float vel[3][FLUID_FACES];
    float prev[3][FLUID_FACES];
    float weight[3][FLUID_FACES];
    /* Particle density at each cell's centre, the density-weighted mean
     * tint there (speed included), and particles per cell. */
    float density[FLUID_CELLS];
    float tint[FLUID_CELLS];
    float guests[FLUID_CELLS]; /* the part of the density that is guests */
    uint8_t count[FLUID_CELLS];
    solve_cell_t solve[FLUID_CELLS];
    bool lit[FLUID_CELLS];
    /* Particles per cell as linked lists, for pushing them apart: first
     * particle per cell, next in the same cell; UINT16_MAX ends a list. */
    uint16_t head[FLUID_CELLS];
    uint16_t next[FLUID_CAPACITY];
    /* Rotation of the cube per step (axis times radians), in cube axes,
     * this step and the last. */
    vec3_t rotation;
    vec3_t last_rotation;
} fluid_t;

void fluid_init(fluid_t *f);

/* Fill the bottom half of the cube (low z), FLUID_PARTICLES_PER_CELL
 * particles per voxel, with up to `n` particles at rest. Tints run
 * diagonally across the fluid from -FLUID_TINT_SPREAD to +FLUID_TINT_SPREAD. */
void fluid_populate(fluid_t *f, int n);

/* Advance one step. `accel` is gravity plus motion in g, in cube axes,
 * pointing the way the fluid falls. */
void fluid_step(fluid_t *f, vec3_t accel);

/* How far the cube turned since the last step, as a rotation vector in
 * cube axes. Applies to the following steps until set again. */
void fluid_set_rotation(fluid_t *f, vec3_t rotation);

/* Put a particle into the cube, moved inside the walls if need be. False
 * if the cube holds FLUID_CAPACITY already. */
bool fluid_add(fluid_t *f, particle_t p);

/* The cells along a face with room for more fluid, as FLUID_FACE_CELLs. */
uint64_t fluid_free_cells(const fluid_t *f, int face);

/* How many guests the cube holds. */
int fluid_guest_count(const fluid_t *f);

/* Whether the fluid fills voxel c. */
bool fluid_lit(const fluid_t *f, cell_t c);

/* Hue offset in degrees for voxel c: its particles' tints, plus
 * FLUID_SPEED_TINT for their speed. */
float fluid_tint(const fluid_t *f, cell_t c);

/* Whether voxel c shows as another cube's fluid: most of it is, and a
 * face is open. A cube on its own is one colour, though it remembers its
 * guests. */
bool fluid_is_guest(const fluid_t *f, cell_t c);
