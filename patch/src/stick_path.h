#pragma once
#include "clips.h"

// The stick movement of a flip trick, for the trick list: made from the pattern that recognises the trick, with
// its points moved out to the stick's rim. Neighbouring points are joined along the rim, distant ones
// by a flick straight across. y up, 1 = the rim. tests/tutorial.cpp plays every path back.
class StickPath {
public:
    static constexpr u32 kSteps = 12; // lines per part
    static constexpr f32 kBend = 0.3f; // chosen with the test: the fewest mix-ups at any speed

    struct Point {
        f32 x, y;
    };

    explicit StickPath(u32 trick) {
        u32 total, misses;
        const Pattern* patterns = Patterns(total, misses);
        const Pattern* pattern = nullptr;
        for (u32 i = 0; i < total && !pattern; ++i) {
            // The first one is the plainest, but for (nollie) ollies it is a catch-all with a wide tolerance.
            pattern = patterns[i].trick == trick && patterns[i].tolerance2 < 0.3f ? &patterns[i] : nullptr;
        }
        for (u32 i = 0; pattern && i < pattern->count; ++i) {
            const V3 rim = Unit({pattern->points[i][0], -pattern->points[i][1], 0}, {0, 1, 0});
            corners[count++] = {rim.x, rim.y};
        }
        for (u32 i = 0; i + 1 < count; ++i) {
            length += Part(i);
        }
    }

    bool Ok() const { return count >= 2; }
    Point Start() const { return corners[0]; }

    // t: 0 = the start, 1 = the end; the same speed all the way.
    Point At(f32 t) const {
        f32 left = Clamp(t, 0, 1) * length;
        for (u32 i = 0; i + 1 < count; ++i) {
            const f32 part = Part(i);
            if (left <= part || i + 2 == count) {
                return Between(i, Min(left / part, 1.0f));
            }
            left -= part;
        }
        return corners[0];
    }

private:
    bool AlongRim(u32 i) const { return corners[i].x * corners[i + 1].x + corners[i].y * corners[i + 1].y > 0; }
    Point Between(u32 i, f32 w) const {
        const Point a = corners[i], b = corners[i + 1];
        const V3 p = Mix({a.x, a.y, 0}, {b.x, b.y, 0}, w);
        // A flick bends a little toward the middle: straight across it would graze other tricks' ends.
        const V3 q = AlongRim(i) ? Unit(p, p) : p * (1 - 4 * kBend * w * (1 - w));
        return {q.x, q.y};
    }
    f32 Part(u32 i) const {
        f32 sum = 0;
        for (u32 k = 0; k < kSteps; ++k) {
            const Point a = Between(i, static_cast<f32>(k) / kSteps), b = Between(i, static_cast<f32>(k + 1) / kSteps);
            sum += Length({b.x - a.x, b.y - a.y, 0});
        }
        return Max(sum, 0.01f);
    }

    Point corners[4];
    u32 count = 0;
    f32 length = 0;
};
