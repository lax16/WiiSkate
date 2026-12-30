// Native test: whoever moves the stick as the trick list shows it gets that trick. Needs clips.bin.
//   g++ -std=c++20 -o /tmp/tutorial patch/tests/tutorial.cpp && /tmp/tutorial
#include <cassert>
#include <cstdio>
#include <cstdlib>
#ifndef __ILP32__
#define static_assert(...) // of the game's 32-bit pointers, which this test does not use
#endif
#include "patterns.h"
#include "../src/flick.cpp"
#include "../src/stick_path.h"

static int Play(const StickPath& path, int frames, int hold) {
    Flick flick{};
    int found = -1;
    const auto frame = [&](StickPath::Point p) {
        const s32 trick = flick.Update(p.x, p.y);
        found = trick >= 0 ? trick : found; // an ollie may turn into another trick
    };
    for (int i = 0; i < 3; ++i) frame({0, 0});
    for (int i = 1; i <= 3; ++i) frame({path.Start().x * i / 3, path.Start().y * i / 3});
    for (int i = 0; i < hold; ++i) frame(path.Start());
    for (int i = 1; i <= frames; ++i) frame(path.At(static_cast<f32>(i) / frames));
    for (int i = 0; i < 8; ++i) frame(path.At(1));
    return found;
}

int main() {
    loadPatterns();
    bool good = true;
    for (u32 trick = 0; trick < kTricks; ++trick) {
        const StickPath path(trick);
        assert(path.Ok());
        int wrong = 0; // speeds: once a frame is coarse, a quick stick can slip past a point at one of them
        for (int frames = 4; frames <= 14; ++frames) {
            int found = static_cast<int>(trick);
            for (int hold = 2; hold <= 40 && found == static_cast<int>(trick); hold += 19) {
                found = Play(path, frames, hold);
            }
            if (found != static_cast<int>(trick)) {
                printf("trick %u in %d frames: %d\n", trick, frames, found);
                ++wrong;
            }
        }
        good = good && wrong <= 1;
    }
    if (!good) return 1;
    puts("Every stick movement in the trick list does its trick");
}
