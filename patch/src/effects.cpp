// Drift sparks, tire smoke, exhaust and boost flames on the skateboard: a port of the PC version's
// kart_effects_hook.cpp, which documents Effects::Player.
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"

namespace {

constexpr f32 kWheelEffectSize = 0.6f; // 1 = as on a kart
constexpr u32 kWheelPoints[2] = {0x7BC, 0x7C8};

// The board these effects belong to.
bool BoardOf(const u8* effects, BoardWheels& wheels) {
    const void* link = At<void*>(effects, 0x118);
    for (u32 i = 0; IsPointer(link) && i < kMaxPlayers; ++i) {
        const Skater& s = SkaterOf(i);
        if (s.kart && s.skating && At<void*>(link, 0) == At<void*>(s.kart, 0)) {
            return BoardWheelsOf(i, wheels);
        }
    }
    return false;
}

// A point stored every `stride` bytes per coordinate, in the kart's axes.
V3 ToKart(const Mtx& kart, const u8* at, u32 stride) {
    const V3 d = V3{At<f32>(at, 0), At<f32>(at, stride), At<f32>(at, 2 * stride)} - kart.Column(3);
    return {Dot(d, kart.Column(0)), Dot(d, kart.Column(1)), Dot(d, kart.Column(2))};
}
void FromKart(const Mtx& kart, u8* at, u32 stride, V3 local) {
    const V3 p = kart.Turn(local) + kart.Column(3);
    At<f32>(at, 0) = p.x, At<f32>(at, stride) = p.y, At<f32>(at, 2 * stride) = p.z;
}
// Sideways: as far out as the board's wheels; what is in the middle stays there.
f32 OntoBoard(f32 x, const BoardWheels& w) {
    return Abs(x) < 5.0f ? 0.0f : x < 0 ? -w.halfTrack : w.halfTrack;
}
const Mtx& KartPose(const u8* effects) { return At<Mtx>(effects, 0x6F4); }

// The effects [first, last) are smaller during one call: their own scale and, while the kart is
// scaled by the game, that one.
struct Smaller {
    struct Word {
        u32* at;
        u32 value;
    };
    Word words[64 * 4 + 3];
    u32 count;

    void Set(u32* at, u32 value) {
        words[count++] = {at, *at};
        *at = value;
    }
    void Set(f32* at, f32 value) {
        words[count++] = {reinterpret_cast<u32*>(at), *reinterpret_cast<u32*>(at)};
        *at = value;
    }
    void Begin(u8* self, u8* const* effects, s32 first, s32 last) {
        count = 0;
        BoardWheels wheels;
        if (!BoardOf(self, wheels)) {
            return;
        }
        for (s32 i = first; i < last && i < first + 64; ++i) {
            if (u8* e = effects[i]) {
                Set(&At(e, 0x28), At(e, 0x28) | 4);
                for (u32 k = 0; k < 3; ++k) {
                    Set(&At<f32>(e, 0x2C + k * 4), kWheelEffectSize);
                }
            }
        }
        for (u32 k = 0; k < 3; ++k) {
            f32* scale = &At<f32>(self, 0x72C + k * 4);
            Set(scale, *scale * kWheelEffectSize);
        }
    }
    void End() {
        while (count) {
            --count;
            *words[count].at = words[count].value;
        }
    }
};
Smaller g_smaller;

bool AtWheel(const u8* self, const u8* at) {
    return at == self + kWheelPoints[0] || at == self + kWheelPoints[1];
}

} // namespace

// Effects::Player::UpdateValues: the points under the rear tires go to the board's wheels.
HOOK(0x80693E94, void, EffectValues, (u8* self, u32 b, u32 c)) {
    EffectValues_original(self, b, c);
    BoardWheels wheels;
    if (!BoardOf(self, wheels)) {
        return;
    }
    for (const u32 offset : kWheelPoints) {
        V3 p = ToKart(KartPose(self), self + offset, 4);
        p.x = OntoBoard(p.x, wheels);
        p.z = p.z > 0 ? wheels.front : wheels.rear;
        FromKart(KartPose(self), self + offset, 4, p);
    }
}

// The exhaust outlets go to the tail of the board.
HOOK(0x806A0B4C, void, EffectPipes, (u8* self, u32 b, u32 c)) {
    EffectPipes_original(self, b, c);
    BoardWheels wheels;
    if (!BoardOf(self, wheels)) {
        return;
    }
    const f32 road = ToKart(KartPose(self), self + kWheelPoints[1], 4).y;
    for (u32 i = 0; i < 4; ++i) {
        u8* translation = self + 0x8AC + i * 48 + 12;
        if (At<f32>(translation, 0) == 0 && At<f32>(translation, 32) == 0) {
            continue; // unused
        }
        V3 p = ToKart(KartPose(self), translation, 16);
        p = {OntoBoard(p.x, wheels), road + wheels.height * 0.5f, wheels.tail};
        FromKart(KartPose(self), translation, 16, p);
        FromKart(KartPose(self), self + 0x84C + i * 12, 4, p);
    }
}

// Effects::Player::CreateAndUpdate- / FollowFade- / UpdateEffectsByIdx
#define WHEEL_EFFECTS(ADDRESS, NAME)                                                                        \
    HOOK(ADDRESS, void, NAME, (u8* self, u8** effects, s32 first, s32 last, void* mtx, u8* at, u32 scaled)) { \
        const bool wheel = AtWheel(self, at);                                                               \
        if (wheel) g_smaller.Begin(self, effects, first, last);                                             \
        NAME##_original(self, effects, first, last, mtx, at, scaled);                                       \
        if (wheel) g_smaller.End();                                                                         \
    }
WHEEL_EFFECTS(0x806975D4, CreateEffects)
WHEEL_EFFECTS(0x80697788, FadeEffects)
WHEEL_EFFECTS(0x806979F0, UpdateEffects)

// ...ByIdxVelocity: always at a wheel
#define MOVING_EFFECTS(ADDRESS, NAME)                                                   \
    HOOK(ADDRESS, void, NAME, (u8* self, u8** effects, s32 first, s32 last, u32 wheel)) { \
        g_smaller.Begin(self, effects, first, last);                                    \
        NAME##_original(self, effects, first, last, wheel);                             \
        g_smaller.End();                                                                \
    }
MOVING_EFFECTS(0x806A19D8, CreateMovingEffects)
MOVING_EFFECTS(0x806A1B68, FadeMovingEffects)
