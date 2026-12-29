#pragma once
#include "clips.h"

// Points as Skate 3 counts them (skate-core/src/scoring): a repeated trick is worth less, landed
// points raise the multiplier for what follows, and both last while the line's time runs.
class Score {
public:
    static constexpr u32 kText = 28;
    u16 trick[kText + 2]; // what the HUD shows, zero-terminated; empty = nothing
    s32 points;           // -1 = none

    void Update(bool tricking);                         // once a frame
    void Show(ClipId trick, ClipId grab, bool spun);    // the trick being done
    void Ride(ClipId manual, f32 worth);                // the manual or Coffin being done, and its points so far
    void Land();                                        // it counts, and the counter goes on from there
    bool Chained() const { return chain > 0; }          // the counter already runs
    void Bail();
    void Clear() { trick[0] = 0; points = -1; raw = chain = 0; hold = 0; } // it does not count
    f32 Multiplier() const { return multiplier > 1 ? multiplier : 1.0f; }

private:
    f32 Repeated(ClipId id) const;
    void Count();
    f32 raw;
    f32 chain; // the points of the tricks and manuals before this one, without a break in between
    u32 idle;  // frames since the last one
    ClipId shown, shownGrab;
    f32 combo, line, multiplier; // multiplier 0 = 1
    u8 done[kClips];
    u32 hold;
};
