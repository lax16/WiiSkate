#include "score.h"

namespace {
constexpr u32 kTrickHold = 120, kBailHold = 90; // frames
constexpr u32 kChainBreak = 45;                 // rolling this long ends a chain
constexpr f32 kSpinPoints = 180.0f;             // Skate: Ollie 180 = 190 points, Kickflip 180 = 280

template <typename C> // u16 or char16_t
void Append(u16* text, u32 room, const C* more) {
    u32 n = 0;
    while (text[n]) ++n;
    while (*more && n < room) text[n++] = static_cast<u16>(*more++);
    text[n] = 0;
}
} // namespace

f32 Score::Repeated(ClipId id) const {
    const Rules& r = ScoreRules();
    const f32 n = done[id];
    for (int i = 0; i < 7; ++i) {
        if (n <= r.repeats[i + 1]) {
            const f32 width = r.repeats[i + 1] - r.repeats[i];
            return width > 0 ? r.repeatFactor[i] + (r.repeatFactor[i + 1] - r.repeatFactor[i]) * (n - r.repeats[i]) / width
                             : r.repeatFactor[i];
        }
    }
    return r.repeatFactor[7];
}

void Score::Show(ClipId id, ClipId grab, bool spun) {
    shown = id;
    shownGrab = grab;
    trick[0] = 0;
    const bool plain = id == kFlick + kOllie || id == kFlick + kNollie;
    raw = ClipOf(id).points * Repeated(id);
    if (grab == kRide || !plain) {
        Append(trick, kText, NameOf(id));
    }
    if (grab != kRide) {
        raw += (ClipOf(grab).points - ClipOf(kFlick + kOllie).points) * Repeated(grab);
        if (trick[0]) {
            Append(trick, kText, u" ");
        }
        Append(trick, kText, NameOf(grab));
    }
    if (spun) {
        raw += kSpinPoints;
        Append(trick, kText, u" 180");
    }
    Count();
}

// Holding a manual is worth the same however often it was done: the counter never slows down.
void Score::Ride(ClipId id, f32 worth) {
    shown = id;
    shownGrab = kRide;
    trick[0] = 0;
    raw = worth;
    Append(trick, kText, NameOf(id));
    Count();
}

// The counter: all of the chain so far.
void Score::Count() {
    idle = 0;
    const f32 m = Multiplier();
    points = static_cast<s32>(chain + raw * m + 0.5f);
    if (m > 1.01f) {
        const u16 text[] = {' ', ' ', 'x', static_cast<u16>('0' + static_cast<s32>(m)), '.',
                            static_cast<u16>('0' + static_cast<s32>(m * 10 + 0.5f) % 10), 0};
        Append(trick, kText, text);
    }
    hold = kTrickHold;
}

void Score::Land() {
    if (raw <= 0) {
        return;
    }
    const Rules& r = ScoreRules();
    chain += raw * Multiplier();
    const ClipId ids[] = {shown, shownGrab};
    for (const ClipId id : ids) {
        if (id != kRide && done[id] < 100) {
            ++done[id];
        }
    }
    combo = Min(combo + raw, r.comboCapacity);
    f32 next = 1;
    for (const auto& level : r.comboLevels) {
        if (combo >= level[0]) {
            next = level[1];
        }
    }
    if (next > multiplier || raw > r.comboRefresh) {
        multiplier = next;
    }
    if (multiplier > 1.01f) {
        line = Min(line + raw, r.lineCapacity);
    }
    hold = kTrickHold;
    raw = 0;
}

void Score::Bail() {
    trick[0] = 0;
    Append(trick, kText, u"Bail!");
    points = -1;
    combo = line = raw = chain = 0;
    multiplier = 1;
    for (u8& n : done) n = 0;
    hold = kBailHold;
}

void Score::Update(bool tricking) {
    if (tricking) {
        idle = 0;
        return; // the line's time stands still
    }
    if (++idle > kChainBreak) {
        chain = 0;
    }
    const Rules& r = ScoreRules();
    combo = Max(combo - r.comboDrain / 60, 0.0f);
    if (line > 0) {
        line -= r.lineDrain / 60;
    }
    if (line <= 0) {
        line = 0;
        multiplier = 1;
        for (u8& n : done) n = 0;
    }
    if (hold) {
        --hold;
    } else {
        trick[0] = 0;
        points = -1;
    }
}
