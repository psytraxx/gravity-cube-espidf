#include "turn.h"

static const uint8_t ORDERS[6][3] = {{0, 1, 2}, {1, 2, 0}, {2, 0, 1},
                                     {0, 2, 1}, {2, 1, 0}, {1, 0, 2}};

bool turn_number(int number, turn_t *t)
{
    const int order = number / 8;
    int minus = 0;
    for (int i = 0; i < 3; i++) {
        const bool neg = number >> i & 1;
        t->axis[i] = ORDERS[order][i];
        t->sign[i] = neg ? -1 : 1;
        minus += neg;
    }
    return (minus + (order >= 3)) % 2 == 0;
}

vec3_t turn(const turn_t *t, vec3_t v)
{
    const float in[3] = {v.x, v.y, v.z};
    return v3((float)t->sign[0] * in[t->axis[0]], (float)t->sign[1] * in[t->axis[1]],
              (float)t->sign[2] * in[t->axis[2]]);
}

turn_t turn_back(const turn_t *t)
{
    turn_t back;
    for (int i = 0; i < 3; i++) {
        back.axis[t->axis[i]] = (uint8_t)i;
        back.sign[t->axis[i]] = t->sign[i];
    }
    return back;
}

vec3_t face_normal(int face)
{
    const float s = face & 1 ? 1.0f : -1.0f;
    return v3(face / 2 == 0 ? s : 0.0f, face / 2 == 1 ? s : 0.0f, face / 2 == 2 ? s : 0.0f);
}

int face_of(vec3_t normal)
{
    for (int face = 0; face < 6; face++) {
        if (v3_dot(face_normal(face), normal) > 0.5f) {
            return face;
        }
    }
    return 0;
}

int face_across(const turn_t *to_other, int face)
{
    return face_of(v3_scale(turn(to_other, face_normal(face)), -1.0f));
}

float cosine(vec3_t a, vec3_t b)
{
    const float len = v3_len(a) * v3_len(b);
    return len > 0.0f ? v3_dot(a, b) / len : 0.0f;
}
