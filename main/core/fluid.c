#include "fluid.h"

#include <string.h>

#define N CUBE_SIZE

/* Gravity in cells per step squared: at an 18 ms step, 1 g for 2.3 cm
 * voxels (9.81 m/s^2 * 0.018^2 s^2 / 0.023 m), so the fluid moves a
 * little slower than it would at the cube's real size. */
#define GRAVITY 0.14f

/* Particle radius in cells: particles closer than twice this are pushed
 * apart, and they stay this far from the walls. */
#define PARTICLE_RADIUS 0.3f

/* Gauss-Seidel passes of the pressure solve, and its over-relaxation. */
#define PRESSURE_ITERATIONS 30
#define OVER_RELAXATION     1.9f

/* How strongly cells packed above the rest density push particles out
 * again, so the fluid keeps its volume over time. */
#define DRIFT_STIFFNESS 1.0f

/* Share of FLIP (change in grid velocity) against PIC (grid velocity) in
 * the velocity particles take back: lower is calmer and more viscous. */
#define FLIP_RATIO 0.8f

/* A dark voxel lights once the particle density at its centre reaches
 * LIGHT_ON and goes dark again below LIGHT_OFF (rest density is
 * FLUID_PARTICLES_PER_CELL), so particles hovering at a cell boundary do
 * not flicker. */
#define LIGHT_ON  1.2f
#define LIGHT_OFF 0.4f

/* A cell along a face has room for more fluid below this density. */
#define FREE_BELOW 1.0f

/* Speed of guests towards the open face while sorting, in cells per step:
 * across the cube in about half a second. */
#define SORT_SPEED 0.25f

#define NONE UINT16_MAX

/* The 13 neighbouring cells "after" a cell (in z, then y, then x order).
 * Checking a cell against itself and these visits every pair of adjacent
 * cells exactly once. */
static const int8_t FORWARD_NEIGHBORS[13][3] = {
    {1, 0, 0},  {-1, 1, 0}, {0, 1, 0}, {1, 1, 0},  {-1, -1, 1}, {0, -1, 1}, {1, -1, 1},
    {-1, 0, 1}, {0, 0, 1},  {1, 0, 1}, {-1, 1, 1}, {0, 1, 1},   {1, 1, 1},
};

/* 1/s for the pressure solve, where s is how many of a cell's six faces
 * are open (3 in a corner, 6 inside). */
static const float INV_OPEN[7] = {0.0f, 1.0f, 0.5f, 1.0f / 3.0f, 0.25f, 0.2f, 1.0f / 6.0f};

static inline float axis(vec3_t v, int a)
{
    return a == 0 ? v.x : a == 1 ? v.y : v.z;
}

static inline void set_axis(vec3_t *v, int a, float value)
{
    if (a == 0) {
        v->x = value;
    } else if (a == 1) {
        v->y = value;
    } else {
        v->z = value;
    }
}

static inline int cell_index(int x, int y, int z)
{
    return x + N * (y + N * z);
}

/* Face (i, j, k) of the faces carrying component a: index i, j or k runs
 * to N along axis a, to N - 1 along the others. */
static inline int face_index(int a, int i, int j, int k)
{
    const int nx = N + (a == 0), ny = N + (a == 1);
    return i + nx * (j + ny * k);
}

static inline int cell_of(float v)
{
    const int c = (int)v;
    return c < 0 ? 0 : c >= N ? N - 1 : c;
}

/* Where a particle sits on the grids: per axis, the two samples either
 * side and their weights, for samples on the cell boundaries (ON_FACE,
 * N + 1 of them) and at the cell centres (MID_CELL, N of them). A sample
 * beyond the grid (past a wall) gets no weight rather than having it folded
 * into the sample inside, which would make cells along the walls look
 * packed. */
enum { ON_FACE, MID_CELL };

typedef struct {
    int at[3][2][2]; /* axis, ON_FACE or MID_CELL, lower or upper sample */
    float w[3][2][2];
} spot_t;

static void locate(vec3_t pos, bool faces, spot_t *s)
{
    for (int d = 0; d < 3; d++) {
        for (int kind = faces ? ON_FACE : MID_CELL; kind <= MID_CELL; kind++) {
            const float g = axis(pos, d) - (kind == MID_CELL ? 0.5f : 0.0f);
            const int size = kind == MID_CELL ? N : N + 1;
            const int b = (int)(g + 1.0f) - 1; /* floor for g > -1 */
            const float t = g - (float)b;
            for (int k = 0; k < 2; k++) {
                const int i = b + k;
                const bool inside = i >= 0 && i < size;
                s->at[d][kind][k] = inside ? i : 0;
                s->w[d][kind][k] = inside ? (k ? t : 1.0f - t) : 0.0f;
            }
        }
    }
}

/* Trilinear weights over the 8 nearest samples of a grid. */
typedef struct {
    int idx[8];
    float w[8];
} stencil_t;

/* Over the faces carrying component a: they sit on the cell boundary along
 * a and at the cell centre along the other two axes. Over the cell centres
 * for a == 3. The weights are products of one per axis. */
static void stencil(const spot_t *s, int a, stencil_t *out)
{
    const int kx = a == 0 ? ON_FACE : MID_CELL, ky = a == 1 ? ON_FACE : MID_CELL,
              kz = a == 2 ? ON_FACE : MID_CELL;
    const int nx = N + (a == 0), ny = N + (a == 1);
    int c = 0;
    for (int dz = 0; dz < 2; dz++) {
        const float wz = s->w[2][kz][dz];
        const int iz = ny * s->at[2][kz][dz];
        for (int dy = 0; dy < 2; dy++) {
            const float wyz = s->w[1][ky][dy] * wz;
            const int row = nx * (s->at[1][ky][dy] + iz);
            out->idx[c] = s->at[0][kx][0] + row;
            out->w[c++] = s->w[0][kx][0] * wyz;
            out->idx[c] = s->at[0][kx][1] + row;
            out->w[c++] = s->w[0][kx][1] * wyz;
        }
    }
}

#define CELLS 3

/* The open face's cell in front of a position. */
static uint64_t face_cell(int face, vec3_t pos)
{
    const int a = face / 2;
    const int u = cell_of(axis(pos, a == 0 ? 1 : 0));
    const int v = cell_of(axis(pos, a == 2 ? 1 : 2));
    return FLUID_FACE_CELL(u, v);
}

/* Whether a particle may leave through the open face where it is. */
static bool may_leave(const fluid_t *f, const particle_t *p)
{
    if (f->face == FLUID_NO_FACE || f->n_out == FLUID_OUT_MAX) {
        return false;
    }
    return f->sort ? p->guest : (f->open & face_cell(f->face, p->pos)) != 0;
}

/* Keep a particle off the walls; a wall stops motion into it. The face
 * `except` is no wall. */
static void collide_walls(particle_t *p, int except)
{
    for (int a = 0; a < 3; a++) {
        const float v = axis(p->pos, a);
        if (v < PARTICLE_RADIUS) {
            if (except == 2 * a) {
                continue;
            }
            set_axis(&p->pos, a, PARTICLE_RADIUS);
            if (axis(p->vel, a) < 0.0f) {
                set_axis(&p->vel, a, 0.0f);
            }
        } else if (v > N - PARTICLE_RADIUS) {
            if (except == 2 * a + 1) {
                continue;
            }
            set_axis(&p->pos, a, N - PARTICLE_RADIUS);
            if (axis(p->vel, a) > 0.0f) {
                set_axis(&p->vel, a, 0.0f);
            }
        }
    }
}

static void collide(const fluid_t *f, particle_t *p)
{
    collide_walls(p, may_leave(f, p) ? f->face : FLUID_NO_FACE);
}

/* Move the particles beyond the open face to `out`. */
static void take_leavers(fluid_t *f)
{
    if (f->face == FLUID_NO_FACE) {
        return;
    }
    const int a = f->face / 2;
    const bool far = f->face & 1;
    for (int i = 0; i < f->n; i++) {
        const float v = axis(f->p[i].pos, a);
        if (far ? v < N : v > 0.0f) {
            continue;
        }
        if (may_leave(f, &f->p[i])) {
            f->out[f->n_out++] = f->p[i];
            f->p[i--] = f->p[--f->n];
        } else {
            collide_walls(&f->p[i], FLUID_NO_FACE);
        }
    }
}

/* Fast 1/sqrt(x) for x > 0: a bit-level estimate refined by two Newton
 * steps, multiplies only. The FPU has no single-instruction divide or
 * square root; pushing particles apart runs this thousands of times a
 * frame. */
static inline float inv_sqrt(float x)
{
    union {
        float f;
        uint32_t i;
    } u = {.f = x};
    u.i = 0x5f3759dfu - (u.i >> 1);
    float y = u.f;
    const float half = 0.5f * x;
    y = y * (1.5f - half * y * y);
    y = y * (1.5f - half * y * y);
    return y;
}

/* Push particles a and b apart if they overlap. */
static inline void separate(particle_t *p, int a, int b)
{
    const float min_dist = 2.0f * PARTICLE_RADIUS;
    const vec3_t delta = v3_sub(p[b].pos, p[a].pos);
    const float d2 = v3_dot(delta, delta);
    if (d2 < min_dist * min_dist && d2 > 1e-8f) {
        const float inv = inv_sqrt(d2);
        const float push = (min_dist - d2 * inv) * 0.5f;
        const vec3_t offset = v3_scale(delta, push * inv);
        p[a].pos = v3_sub(p[a].pos, offset);
        p[b].pos = v3_add(p[b].pos, offset);
    }
}

/* Sort particles into cells, and count them per cell. */
static void bin_particles(fluid_t *f)
{
    for (int i = 0; i < FLUID_CELLS; i++) {
        f->head[i] = NONE;
        f->count[i] = 0;
    }
    for (int i = 0; i < f->n; i++) {
        const vec3_t pos = f->p[i].pos;
        const int cell = cell_index(cell_of(pos.x), cell_of(pos.y), cell_of(pos.z));
        f->next[i] = f->head[cell];
        f->head[cell] = (uint16_t)i;
        f->count[cell]++;
    }
}

/* One pass pushing every overlapping pair apart. Walks the cells, pairing
 * each only with itself and its forward neighbours, so every pair is
 * tested once. */
static void push_apart(fluid_t *f)
{
    bin_particles(f);
    for (int cz = 0; cz < N; cz++) {
        for (int cy = 0; cy < N; cy++) {
            for (int cx = 0; cx < N; cx++) {
                const int cell = cell_index(cx, cy, cz);
                if (f->head[cell] == NONE) {
                    continue;
                }
                int neighbors[13];
                int count = 0;
                for (int k = 0; k < 13; k++) {
                    const int nx = cx + FORWARD_NEIGHBORS[k][0];
                    const int ny = cy + FORWARD_NEIGHBORS[k][1];
                    const int nz = cz + FORWARD_NEIGHBORS[k][2];
                    if (nx >= 0 && nx < N && ny >= 0 && ny < N && nz < N) {
                        const int neighbor = cell_index(nx, ny, nz);
                        if (f->head[neighbor] != NONE) {
                            neighbors[count++] = neighbor;
                        }
                    }
                }
                for (uint16_t a = f->head[cell]; a != NONE; a = f->next[a]) {
                    for (uint16_t b = f->next[a]; b != NONE; b = f->next[b]) {
                        separate(f->p, a, b);
                    }
                    for (int k = 0; k < count; k++) {
                        for (uint16_t b = f->head[neighbors[k]]; b != NONE; b = f->next[b]) {
                            separate(f->p, a, b);
                        }
                    }
                }
            }
        }
    }
    for (int i = 0; i < f->n; i++) {
        collide(f, &f->p[i]);
    }
}

/* Whether flow may cross cell (u, v) of a face of the cube. While sorting
 * none does: guests leave one by one, and the rest must stay. */
static inline bool is_open(const fluid_t *f, int face, int u, int v)
{
    return face == f->face && !f->sort && (f->open & FLUID_FACE_CELL(u, v));
}

static void close_wall(fluid_t *f, int face, int u, int v, int index)
{
    if (!is_open(f, face, u, v)) {
        f->vel[face / 2][index] = 0.0f;
    }
}

/* Spread particle velocities onto the faces. Faces on the walls carry no
 * flow. */
static void particles_to_grid(fluid_t *f)
{
    memset(f->vel, 0, sizeof f->vel);
    memset(f->weight, 0, sizeof f->weight);
    spot_t spot;
    stencil_t s;
    for (int i = 0; i < f->n; i++) {
        const particle_t *p = &f->p[i];
        locate(p->pos, true, &spot);
        for (int a = 0; a < 3; a++) {
            stencil(&spot, a, &s);
            const float v = axis(p->vel, a);
            for (int c = 0; c < 8; c++) {
                f->vel[a][s.idx[c]] += s.w[c] * v;
                f->weight[a][s.idx[c]] += s.w[c];
            }
        }
    }
    for (int a = 0; a < 3; a++) {
        for (int i = 0; i < FLUID_FACES; i++) {
            if (f->weight[a][i] > 0.0f) {
                f->vel[a][i] /= f->weight[a][i];
            }
        }
    }
    for (int j = 0; j < N; j++) {
        for (int k = 0; k < N; k++) {
            close_wall(f, 0, j, k, face_index(0, 0, j, k));
            close_wall(f, 1, j, k, face_index(0, N, j, k));
            close_wall(f, 2, j, k, face_index(1, j, 0, k));
            close_wall(f, 3, j, k, face_index(1, j, N, k));
            close_wall(f, 4, j, k, face_index(2, j, k, 0));
            close_wall(f, 5, j, k, face_index(2, j, k, N));
        }
    }
    memcpy(f->prev, f->vel, sizeof f->prev);
}

/* The cells the pressure solve works on, worked out once a step: the
 * faces it may change (FACE_X0 ... FACE_Z1), 1 / their number, and the
 * outflow that spreads a packed cell out again. */
enum { FACE_X0 = 1, FACE_X1 = 2, FACE_Y0 = 4, FACE_Y1 = 8, FACE_Z0 = 16, FACE_Z1 = 32 };

static int find_fluid_cells(fluid_t *f)
{
    const float rest = (float)FLUID_PARTICLES_PER_CELL;
    int n = 0;
    for (int k = 0; k < N; k++) {
        for (int j = 0; j < N; j++) {
            for (int i = 0; i < N; i++) {
                const int cell = cell_index(i, j, k);
                if (f->count[cell] == 0) {
                    continue;
                }
                /* Walls are shut, except a portal's open cells. */
                const bool x0 = i > 0 || is_open(f, 0, j, k), x1 = i < N - 1 || is_open(f, 1, j, k);
                const bool y0 = j > 0 || is_open(f, 2, i, k), y1 = j < N - 1 || is_open(f, 3, i, k);
                const bool z0 = k > 0 || is_open(f, 4, i, j), z1 = k < N - 1 || is_open(f, 5, i, j);
                const float compression = f->density[cell] - rest;
                f->solve[n++] = (solve_cell_t){
                    .x0 = (uint16_t)face_index(0, i, j, k),
                    .y0 = (uint16_t)face_index(1, i, j, k),
                    .z0 = (uint16_t)face_index(2, i, j, k),
                    .faces = (uint8_t)(x0 * FACE_X0 | x1 * FACE_X1 | y0 * FACE_Y0 | y1 * FACE_Y1 |
                                       z0 * FACE_Z0 | z1 * FACE_Z1),
                    .inv_open = INV_OPEN[x0 + x1 + y0 + y1 + z0 + z1],
                    .outflow = compression > 0.0f ? DRIFT_STIFFNESS * compression : 0.0f,
                };
            }
        }
    }
    return n;
}

/* Make the flow out of every fluid cell zero (Gauss-Seidel with
 * over-relaxation), against closed walls and an open surface; a portal's
 * open cells count as surface too. Cells packed above the rest density get
 * a little outflow, which spreads them out again. */
static void solve_pressure(fluid_t *f)
{
    const int cells = find_fluid_cells(f);
    /* Holding another cube's fluid too, spend no more time on the solve
     * than for one cube's. */
    const int iterations = f->n <= FLUID_PARTICLES ? PRESSURE_ITERATIONS
                                                   : PRESSURE_ITERATIONS * FLUID_PARTICLES / f->n;
    float *vx = f->vel[0], *vy = f->vel[1], *vz = f->vel[2];
    for (int it = 0; it < iterations; it++) {
        for (int c = 0; c < cells; c++) {
            const solve_cell_t *s = &f->solve[c];
            /* The +x face is next along x, the +y face a row of N on, the
             * +z face a layer of N * N on. */
            const int x0 = s->x0, x1 = x0 + 1, y0 = s->y0, y1 = y0 + N, z0 = s->z0,
                      z1 = z0 + N * N;
            const float div = vx[x1] - vx[x0] + vy[y1] - vy[y0] + vz[z1] - vz[z0] - s->outflow;
            const float p = -div * s->inv_open * OVER_RELAXATION;
            const unsigned faces = s->faces;
            if (faces & FACE_X0) {
                vx[x0] -= p;
            }
            if (faces & FACE_X1) {
                vx[x1] += p;
            }
            if (faces & FACE_Y0) {
                vy[y0] -= p;
            }
            if (faces & FACE_Y1) {
                vy[y1] += p;
            }
            if (faces & FACE_Z0) {
                vz[z0] -= p;
            }
            if (faces & FACE_Z1) {
                vz[z1] += p;
            }
        }
    }
}

/* Give the particles back the grid velocity: FLIP adds the change the
 * pressure solve made, PIC takes the grid velocity outright. Only faces
 * with particles nearby count. */
static void grid_to_particles(fluid_t *f)
{
    spot_t spot;
    stencil_t s;
    for (int i = 0; i < f->n; i++) {
        particle_t *p = &f->p[i];
        locate(p->pos, true, &spot);
        for (int a = 0; a < 3; a++) {
            stencil(&spot, a, &s);
            float sum = 0.0f, pic = 0.0f, change = 0.0f;
            for (int c = 0; c < 8; c++) {
                const int idx = s.idx[c];
                if (f->weight[a][idx] > 0.0f) {
                    sum += s.w[c];
                    pic += s.w[c] * f->vel[a][idx];
                    change += s.w[c] * (f->vel[a][idx] - f->prev[a][idx]);
                }
            }
            if (sum > 0.0f) {
                const float inv = 1.0f / sum;
                const float flip = axis(p->vel, a) + change * inv;
                set_axis(&p->vel, a, (1.0f - FLIP_RATIO) * pic * inv + FLIP_RATIO * flip);
            }
        }
    }
}

/* Particle density and tint at the cell centres, and which voxels the
 * density lights. The pressure solve of the next step uses the same
 * density: particles do not move in between. */
static void update_density(fluid_t *f)
{
    memset(f->density, 0, sizeof f->density);
    memset(f->tint, 0, sizeof f->tint);
    memset(f->guests, 0, sizeof f->guests);
    spot_t spot;
    stencil_t s;
    for (int i = 0; i < f->n; i++) {
        const particle_t *p = &f->p[i];
        const float tint = p->tint + FLUID_SPEED_TINT * v3_len(p->vel);
        locate(p->pos, false, &spot);
        stencil(&spot, CELLS, &s);
        for (int c = 0; c < 8; c++) {
            f->density[s.idx[c]] += s.w[c];
            f->tint[s.idx[c]] += s.w[c] * tint;
        }
        for (int c = 0; p->guest && c < 8; c++) {
            f->guests[s.idx[c]] += s.w[c];
        }
    }
    for (int i = 0; i < FLUID_CELLS; i++) {
        f->lit[i] = f->density[i] >= (f->lit[i] ? LIGHT_OFF : LIGHT_ON);
        if (f->density[i] > 0.0f) {
            f->tint[i] /= f->density[i];
        }
    }
}

void fluid_init(fluid_t *f)
{
    memset(f, 0, sizeof *f);
    f->face = FLUID_NO_FACE;
}

void fluid_populate(fluid_t *f, int n)
{
    /* Two particles per voxel, on opposite corners of a smaller cube in
     * it: evenly spread and clear of the walls. */
    static const float OFFSETS[2] = {0.3f, 0.7f};
    if (n > FLUID_PARTICLES) {
        n = FLUID_PARTICLES;
    }
    f->n = 0;
    for (int z = 0; z < N && f->n < n; z++) {
        for (int y = 0; y < N && f->n < n; y++) {
            for (int x = 0; x < N && f->n < n; x++) {
                for (int k = 0; k < FLUID_PARTICLES_PER_CELL && f->n < n; k++) {
                    const float o = OFFSETS[k % 2];
                    const vec3_t pos = v3((float)x + o, (float)y + o, (float)z + o);
                    /* 0 in one bottom corner to 1 at the far top edge of a
                     * half-full cube. */
                    const float diagonal = (pos.x + pos.y + pos.z) / (2.5f * N);
                    f->p[f->n++] = (particle_t){
                        .pos = pos,
                        .vel = v3(0.0f, 0.0f, 0.0f),
                        .tint = FLUID_TINT_SPREAD * (2.0f * diagonal - 1.0f),
                    };
                }
            }
        }
    }
    memset(f->lit, 0, sizeof f->lit);
    update_density(f);
}

void fluid_set_rotation(fluid_t *f, vec3_t rotation)
{
    f->rotation = rotation;
}

void fluid_step(fluid_t *f, vec3_t accel)
{
    const vec3_t gravity = v3_scale(accel, GRAVITY);
    const vec3_t center = v3(N / 2.0f, N / 2.0f, N / 2.0f);
    /* In the turning cube the fluid feels the Euler force (the spin
     * speeding up), Coriolis and centrifugal forces. */
    const vec3_t spin = f->rotation;
    const vec3_t spin_up = v3_sub(spin, f->last_rotation);
    f->last_rotation = f->rotation;

    for (int i = 0; i < f->n; i++) {
        particle_t *p = &f->p[i];
        const vec3_t r = v3_sub(p->pos, center);
        vec3_t a = gravity;
        a = v3_sub(a, v3_cross(spin_up, r));
        a = v3_sub(a, v3_scale(v3_cross(spin, p->vel), 2.0f));
        a = v3_sub(a, v3_cross(spin, v3_cross(spin, r)));
        p->vel = v3_add(p->vel, a);
    }

    /* Make the velocity divergence-free before moving, so a fluid at rest
     * stays at rest. */
    bin_particles(f);
    particles_to_grid(f);
    solve_pressure(f);
    grid_to_particles(f);

    for (int i = 0; i < f->n; i++) {
        particle_t *p = &f->p[i];
        if (f->sort && p->guest && f->face != FLUID_NO_FACE) {
            set_axis(&p->vel, f->face / 2, f->face & 1 ? SORT_SPEED : -SORT_SPEED);
        }
        p->vel.x = clampf(p->vel.x, -FLUID_MAX_VELOCITY, FLUID_MAX_VELOCITY);
        p->vel.y = clampf(p->vel.y, -FLUID_MAX_VELOCITY, FLUID_MAX_VELOCITY);
        p->vel.z = clampf(p->vel.z, -FLUID_MAX_VELOCITY, FLUID_MAX_VELOCITY);
        p->pos = v3_add(p->pos, p->vel);
        collide(f, p);
    }
    push_apart(f);
    take_leavers(f);
    update_density(f);
}

bool fluid_add(fluid_t *f, particle_t p)
{
    if (f->n == FLUID_CAPACITY) {
        return false;
    }
    collide_walls(&p, FLUID_NO_FACE);
    f->p[f->n++] = p;
    return true;
}

uint64_t fluid_free_cells(const fluid_t *f, int face)
{
    const int a = face / 2, at = face & 1 ? N - 1 : 0;
    uint64_t cells = 0;
    for (int v = 0; v < N; v++) {
        for (int u = 0; u < N; u++) {
            const int cell = a == 0   ? cell_index(at, u, v)
                             : a == 1 ? cell_index(u, at, v)
                                      : cell_index(u, v, at);
            if (f->density[cell] < FREE_BELOW) {
                cells |= FLUID_FACE_CELL(u, v);
            }
        }
    }
    return cells;
}

int fluid_guest_count(const fluid_t *f)
{
    int n = 0;
    for (int i = 0; i < f->n; i++) {
        n += f->p[i].guest;
    }
    return n;
}

bool fluid_lit(const fluid_t *f, cell_t c)
{
    return f->lit[cell_index(c.x, c.y, c.z)];
}

float fluid_tint(const fluid_t *f, cell_t c)
{
    return f->tint[cell_index(c.x, c.y, c.z)];
}

bool fluid_is_guest(const fluid_t *f, cell_t c)
{
    const int cell = cell_index(c.x, c.y, c.z);
    return f->face != FLUID_NO_FACE && f->guests[cell] > 0.5f * f->density[cell];
}
