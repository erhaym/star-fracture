#ifndef STAR_FRACTURE_VECTOR_H
#define STAR_FRACTURE_VECTOR_H

#include <math.h>

typedef struct { float x, y, z; } Vec;

static inline Vec add(Vec a, Vec b) { return (Vec){a.x+b.x, a.y+b.y, a.z+b.z}; }
static inline Vec sub(Vec a, Vec b) { return (Vec){a.x-b.x, a.y-b.y, a.z-b.z}; }
static inline Vec mul(Vec a, float b) { return (Vec){a.x*b, a.y*b, a.z*b}; }
static inline float dot(Vec a, Vec b) { return a.x*b.x + a.y*b.y + a.z*b.z; }
static inline Vec cross(Vec a, Vec b)
{
    return (Vec){a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
static inline float length(Vec a) { return sqrtf(dot(a, a)); }
static inline float clamp(float x, float lo, float hi) { return fminf(hi, fmaxf(lo, x)); }
static inline Vec unit(Vec a) { return mul(a, 1.0f / fmaxf(length(a), 0.00001f)); }
static inline float approach(float a, float b, float t) { return a + (b-a)*t; }

#endif
