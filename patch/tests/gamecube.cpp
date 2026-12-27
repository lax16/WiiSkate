#include <cstdio>
#include <cstdlib>
#include <cassert>
#include <cmath>
#include "../src/gamecube.h"
#include "patterns.h"

int main() {
    PADStatus p{};
    p.button = PAD_BUTTON_A;
    p.triggerR = 149;
    p.substickX = -40;
    p.stickX = 64;
    NormalizeGameCube(p);
    assert(p.button == PAD_BUTTON_A && p.substickX == -47 && p.stickX == 64);
    p.triggerR = 150;
    NormalizeGameCube(p);
    assert(p.button == (PAD_BUTTON_A | PAD_TRIGGER_R));
    p.triggerR = 0;
    NormalizeGameCube(p);
    assert(p.button & PAD_TRIGGER_R);
    for (int v = -128; v <= 127; ++v) {
        p.substickX = p.substickY = v;
        NormalizeGameCube(p);
        assert(p.substickX == p.substickY && p.substickX == Clamp(v * 95 / 80, -127, 127));
    }

    loadPatterns();
    int radii[] = {64, 70, 75, 80, 85, 92, 95};
    for (int radius : radii) {
        for (int fix = 0; fix <= 1; ++fix) {
            bool seen[kTricks]{};
            int matched = 0, tricks = 0;
            for (u32 i = 0; i < total; ++i) {
                const Pattern& pattern = patterns[i];
                Flick flick{};
                int result = -1;
                for (u32 j = 0; j < pattern.count; ++j) {
                    PADStatus pad{};
                    pad.substickX = std::round(radius * pattern.points[j][0]);
                    pad.substickY = std::round(-radius * pattern.points[j][1]);
                    if (fix) NormalizeGameCube(pad);
                    float x = pad.substickX / 95.f, y = pad.substickY / 95.f;
                    float length = Max(1, std::sqrt(x*x + y*y));
                    int id = flick.Update(x / length, y / length);
                    if (id >= 0) result = id;
                }
                if (result != int(pattern.trick)) {
                    printf("pattern %u expected %u got %d ", i, pattern.trick, result);
                }
                if (result == int(pattern.trick)) {
                    ++matched;
                    if (!seen[result]) ++tricks;
                    seen[result] = true;
                }
            }
            if (fix) {
                assert(tricks == kTricks);
                if (radius >= 80) assert(matched == int(total));
            }
            printf("radius %d %s: %d/%u patterns, %d tricks\n", radius, fix ? "new" : "old", matched, total, tricks);
        }
    }
}
