#pragma once
#include "types.h"

struct V3 {
    f32 x, y, z;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, f32 s) { return {a.x * s, a.y * s, a.z * s}; }
inline f32 Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline V3 Mix(V3 a, V3 b, f32 w) { return a + (b - a) * w; }

inline f32 Abs(f32 x) { return __builtin_fabsf(x); }
inline f32 Min(f32 a, f32 b) { return a < b ? a : b; }
inline f32 Max(f32 a, f32 b) { return a > b ? a : b; }
inline f32 Clamp(f32 x, f32 lo, f32 hi) { return Min(Max(x, lo), hi); }

// The CPU has no square root; its 5-bit estimate and three Newton steps give all of a float.
inline f32 Sqrt(f32 value) {
#ifndef __powerpc__ // the native tests
    return value > 0.0f ? __builtin_sqrtf(value) : 0.0f;
#else
    if (!(value > 0.0f)) {
        return 0.0f;
    }
    const double x = value;
    double e;
    asm("frsqrte %0, %1" : "=f"(e) : "f"(x));
    for (int i = 0; i < 3; ++i) {
        e = e * (1.5 - 0.5 * x * e * e);
    }
    return static_cast<f32>(x * e);
#endif
}
inline f32 Length(V3 a) { return Sqrt(Dot(a, a)); }
// `otherwise` for a vector without a direction (also NaN).
inline V3 Unit(V3 a, V3 otherwise) {
    const f32 l = Length(a);
    return l > 1e-6f ? a * (1.0f / l) : otherwise;
}

inline f32 Sin(f32 x) {
    constexpr f32 kPi = 3.14159265f;
    while (x > kPi) x -= 2 * kPi;
    while (x < -kPi) x += 2 * kPi;
    x = x > kPi / 2 ? kPi - x : x < -kPi / 2 ? -kPi - x : x;
    const f32 q = x * x;
    return x * (1 - q * (1.0f / 6 - q * (1.0f / 120 - q * (1.0f / 5040))));
}

// Rotation, columns.
struct M3 {
    V3 x, y, z;
};
inline V3 operator*(const M3& m, V3 v) { return m.x * v.x + m.y * v.y + m.z * v.z; }
inline M3 operator*(const M3& a, const M3& b) { return {a * b.x, a * b.y, a * b.z}; }
inline M3 Transpose(const M3& m) {
    return {{m.x.x, m.y.x, m.z.x}, {m.x.y, m.y.y, m.z.y}, {m.x.z, m.y.z, m.z.z}};
}
// x along `aim`, y toward `reference`.
inline M3 FrameOf(V3 aim, V3 reference) {
    const V3 x = Unit(aim, {1, 0, 0});
    const V3 y = Unit(reference - x * Dot(reference, x), Abs(x.y) < 0.9f ? V3{0, 1, 0} : V3{0, 0, 1});
    return {x, y, Cross(x, y)};
}

// nw4r::math::MTX34: row-major, translation in the last column.
struct Mtx {
    f32 m[3][4];
    V3 Column(int c) const { return {m[0][c], m[1][c], m[2][c]}; }
    void SetColumn(int c, V3 v) { m[0][c] = v.x, m[1][c] = v.y, m[2][c] = v.z; }
    V3 Turn(V3 v) const { return Column(0) * v.x + Column(1) * v.y + Column(2) * v.z; }
};
inline Mtx MakeMtx(const M3& r, V3 t) {
    Mtx o;
    o.SetColumn(0, r.x), o.SetColumn(1, r.y), o.SetColumn(2, r.z), o.SetColumn(3, t);
    return o;
}
inline Mtx operator*(const Mtx& a, const Mtx& b) {
    Mtx o;
    for (int c = 0; c < 4; ++c) {
        o.SetColumn(c, a.Turn(b.Column(c)) + (c == 3 ? a.Column(3) : V3{0, 0, 0}));
    }
    return o;
}
