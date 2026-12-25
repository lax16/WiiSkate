#include "flick.h"

namespace {
f32 Distance2(const f32* a, f32 x, f32 y) {
    return (a[0] - x) * (a[0] - x) + (a[1] - y) * (a[1] - y);
}
} // namespace

void Flick::Reset() {
    for (Node& n : nodes) {
        n = {};
    }
    settling = 0;
}

s32 Flick::Update(f32 x, f32 up) {
    // As skate-game's input: sticks within 0.1 of the middle are at the middle; patterns have y down.
    x = Abs(x) < 0.1f ? 0.0f : x;
    const f32 y = Abs(up) < 0.1f ? 0.0f : -up;
    u32 count, maximumMisses;
    const Pattern* patterns = Patterns(count, maximumMisses);
    count = count < kMaxPatterns ? count : kMaxPatterns;
    if (last && Distance2(last->points[last->count - 1], x, y) > last->tolerance2) {
        held = false;
    }
    const Pattern* best = nullptr;
    f32 bestScore = 0;
    for (u32 i = 0; i < count; ++i) {
        const Pattern& p = patterns[i];
        Node& n = nodes[i];
        if (settling && n.active && n.next + 1u == p.count && Abs(x) < 0.42f) {
            continue; // still a straight flick: it stays an ollie
        }
        const f32 distance = Distance2(p.points[n.active ? n.next : 0], x, y);
        if (!n.active) {
            if (distance <= p.tolerance2) {
                n = {true, false, 1, 0, 1, distance};
            }
        } else if (distance <= p.tolerance2) {
            n.distance += distance;
            ++n.elapsed;
            n.misses = 0;
            n.complete = ++n.next == p.count;
        } else if (n.next != 1 || Distance2(p.points[0], x, y) > p.tolerance2) { // waiting at the start is free
            ++n.elapsed;
            if (++n.misses > maximumMisses) {
                n = {};
            }
        }
        if (n.complete) {
            const f32 c = static_cast<f32>(p.count);
            const f32 mean = Min(Max(n.distance, 0.15f) / c, 0.15f);
            const f32 score = c * c * c * c / (mean * static_cast<f32>(n.elapsed));
            if (!best || score > bestScore) {
                best = &p;
                bestScore = score;
            }
        }
    }
    if (!best) {
        if (settling && --settling == 0) {
            Reset();
        }
        return -1;
    }
    last = best;
    held = true;
    if (!settling && (best->trick == kOllie || best->trick == kNollie)) {
        settling = 4;
        for (u32 i = 0; i < count; ++i) { // only the others go on
            nodes[i] = patterns[i].trick == best->trick || nodes[i].complete ? Node{} : nodes[i];
        }
    } else {
        Reset();
    }
    return static_cast<s32>(best->trick);
}
