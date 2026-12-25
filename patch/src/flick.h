#pragma once
#include "clips.h"

// Skate 3's flick-it: finds the stick patterns of skater.pat. A port of
// skate-3-rust-engine/crates/skate-core/src/input/gesture.rs with one
// addition: a stick on its way to another trick often passes the ollie's end first, so for a few
// frames after an ollie or nollie the other patterns may still win.
class Flick {
public:
    // One call per frame, y up. Returns the trick recognised in this frame, or -1.
    s32 Update(f32 x, f32 y);
    // The stick is still where the last trick's pattern ended.
    bool Held() const { return held; }

private:
    void Reset();
    static constexpr u32 kMaxPatterns = 96;
    struct Node {
        bool active, complete;
        u8 next, misses;
        u16 elapsed;
        f32 distance;
    };
    Node nodes[kMaxPatterns];
    const Pattern* last;
    bool held;
    u32 settling; // frames in which an ollie may still turn out to be another trick
};
