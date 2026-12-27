// The kart under the skater: a port of the kart physics mode in the PC version
// (wiicompiled-patch/files/runtime/src/wiiskate/kart_movement_hook.cpp; addresses and layouts:
// CLAUDE.md). The Skate engine's part, the pose, comes from recorded clips instead.
#include "flick.h"
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"

extern "C" void RaceinfoPlayer_EndLap(void* player);

namespace {

constexpr f32 kHopHeight = 800.0f;         // game units
constexpr f32 kRollingResistance = 0.1f;   // of what a kart loses without A
constexpr f32 kAirFrames = 43.0f;          // Skate's ollie, pop to landing (as the clips)
constexpr f32 kDoubleAirFrames = 51.0f;    // a double flip needs longer
constexpr u32 kLateHop = 10;               // frames after the pop in which a landing kart still hops
constexpr f32 kUpright = 0.7f;             // the deck's up.y; less = still flipping
constexpr u32 kMotorWait = 20;             // rolling this long before pushing again

constexpr f32 kSpinTime = 36.0f;           // frames for a 180
constexpr f32 kPi = 3.14159265f;
constexpr f32 kSpun = 0.45f * kPi;         // turned this far it becomes a 180
constexpr f32 kManualPoints = 0.5f;        // per frame, after kManualFree
constexpr u32 kManualFree = 20, kLoop = 40;       // the manual and drift clips loop from there

// The mirrored rider does the mirrored trick for the same stick movement (skate-game's
// gesture_mapping_data.rs, order of Trick).
constexpr u8 kMirroredTrick[kTricks] = {0, 2, 1, 6, 7, 8, 3, 4, 5, 12, 13, 14, 9, 10, 11,
                                        15, 17, 16, 21, 22, 23, 18, 19, 20, 27, 28, 29, 24, 25, 26};

enum class Move { Ride, Push, Crouch, Manual, Drift, Trick };

struct Rider : Skater {
    Move move;
    ClipId clip;
    u32 frame;
    Pose from;      // blended out over `fade` frames
    u32 fade, fadeLength;
    bool mirrored;  // the other stance
    // Right stick
    Flick flick;
    u32 sinceWound; // frames since the stick was pulled back
    u32 halfway;    // frames the stick is held halfway, as for a manual
    // Trick
    ClipId flip, grab;       // grab: kRide = none
    u32 grabFrames;
    u32 manualFrames;
    f32 spin;                // radians, to the right
    // Kart
    u32 rolled, glided;
    u32 trickFrames, lastAirtime;
    bool hopping, slipPending, damaged;
    u32 hopFrames;
    f32 gravity;             // the game's
    f32 hopTime, hopGravity; // frames from the pop to the ground

    void Show(Move next, ClipId id, u32 blend) {
        Change(id, blend);
        move = next;
        frame = 0;
    }
    // Another clip from the same frame on.
    void Change(ClipId id, u32 blend) {
        from = pose;
        fade = fadeLength = blend;
        clip = id;
    }
    void Animate();
    void Steer(const PADStatus* pad, u32 player);
    void InTheAir(const PADStatus* pad, f32 x, f32 y, u32 player);
    bool InAir() const { return move == Move::Trick && frame >= ClipOf(clip).pop && frame < ClipOf(clip).landing; }
};
Rider g_riders[kMaxPlayers];
u32 g_builds;                // karts built so far: a new race builds new ones
u32 g_racesBuilt[kMaxPlayers]; // g_builds when the rider was set up

void* PartsOf(const void* link) { return At<void*>(link, 0); }
u32 PlayerOf(const void* link) { return At<u8>(At<void*>(PartsOf(link), 0), 0x10); }
u8* StateOf(const void* link) { return At<u8*>(PartsOf(link), 4); }
u8* DynamicsOf(const void* link) { return At<u8*>(At<void*>(At<void*>(PartsOf(link), 8), 0x90), 4); }
s32 RaceStage() { return g_raceManager ? At<s32>(g_raceManager, 0x28) : -1; } // 2 = racing
// The way the kart drifts: -1 left, 1 right, 0 not at all. From the hop on, once the side is chosen.
s32 DriftOf(const void* movement) {
    constexpr u32 kManualDrift = 1u << 3, kHop = 1u << 19, kSlipdrift = 1u << 27, kAutomaticDrift = 1u << 28;
    const bool drifts = At(StateOf(movement), 0x4) & (kManualDrift | kHop | kSlipdrift | kAutomaticDrift);
    return drifts ? -At<s32>(movement, 0xCC) : 0; // the game has left as 1
}
bool Respawning(const u8* state) {
    return (At(state, 0x4) & 0x10) || (At(state, 0x8) & 0x2) || (At(state, 0xC) & 0x6000);
}

} // namespace

bool WantsSkateboard(u32 player) {
    const u8* scenario = g_racedata + 0x20;
    const u8* racer = scenario + 0x8 + player * 0xF0;
#ifdef WIISKATE_CPU
    const bool local = player == 0;
#else
    const bool local = At(racer, 0x10) == 0;
#endif
    return local && At(racer, 0x8) <= 2 && At(scenario, 0xB50) <= 1 && ClipsValid();
}

namespace {

// The displayed pose, then one frame on.
void Rider::Animate() {
    pose = Sample(clip, frame);
    if (mirrored) {
        pose = Mirrored(pose);
    }
    if (spin != 0) {
        pose = Turned(pose, spin);
    }
    if (fade) {
        // The board looks the same from both ends: never turn it around while blending.
        if (Dot(from.deckForward, pose.deckForward) < 0 && from.deckUp.y > 0.7f && pose.deckUp.y > 0.7f) {
            from.deckForward = from.deckForward * -1.0f;
        }
        const f32 t = 1.0f - static_cast<f32>(fade) / static_cast<f32>(fadeLength + 1);
        pose = Blend(from, pose, t * t * (3 - 2 * t));
        --fade;
    }
    ++frame;
    const u32 frames = ClipOf(clip).frames;
    switch (move) {
    case Move::Ride: frame = frame >= frames ? 0 : frame; break;
    case Move::Push:
        if (frame + 10 >= frames) {
            Show(Move::Ride, kRide, 10);
        }
        break;
    case Move::Crouch: frame = frame >= frames ? frames - 1 : frame; break;
    case Move::Manual:
    case Move::Drift: frame = frame >= frames ? kLoop : frame; break;
    case Move::Trick:
        if (frame + 13 >= frames) {
            Show(Move::Ride, kRide, 12);
        }
        break;
    }
}

// Flick-it, manuals and what happens in the air.
void Rider::Steer(const PADStatus* pad, u32 player) {
    const bool usable = pad && !damaged && !slipPending;
    f32 x = usable ? static_cast<f32>(pad->substickX) / 95.0f : 0.0f, y = usable ? static_cast<f32>(pad->substickY) / 95.0f : 0.0f;
    const f32 length = Sqrt(x * x + y * y);
    if (length > 1) {
        x *= 1 / length, y *= 1 / length;
    }
    const s32 found = flick.Update(x, y);
    const bool canTrick = move != Move::Trick || frame >= ClipOf(clip).landing;
    // A flick during a jump must not interrupt a spin or the manual setup.
    if (found >= 0 && (canTrick || frame < 6)) {
        const ClipId id = kFlick + (mirrored ? kMirroredTrick[found] : static_cast<u32>(found));
        if (canTrick) {
            if (move == Move::Manual) {
                score.Land();
            }
            Show(Move::Trick, id, 5);
            flip = id;
            grab = kRide;
            grabFrames = 0;
            LOG("P%u trick %u\n", player + 1, id - kFlick);
        } else if (move == Move::Trick && frame < 6 && (flip == kFlick + kOllie || flip == kFlick + kNollie)) {
            Change(flip = id, 4);
            LOG("P%u makes it trick %u\n", player + 1, id - kFlick);
        }
        sinceWound = 100;
        halfway = 0;
        return;
    }
    if (move == Move::Trick) {
        InTheAir(pad, x, y, player);
    }
    // Count the hold in the air, but finish and score the trick before switching.
    const bool wound = length > (move == Move::Crouch ? 0.6f : 0.85f);
    const bool manual = length > (move == Move::Manual ? 0.2f : 0.3f) && !wound && Abs(x) < 0.4f;
    // A flick crosses the outer rim and centre. Keep the manual pose and
    // combo for up to four frames while waiting for the gesture to finish.
    if (move == Move::Manual && !manual && usable && lastAirtime <= 5 && halfway > 1) {
        --halfway;
        return;
    }
    halfway = manual ? (move == Move::Manual ? 5 : halfway + 1) : 0;
    if (!canTrick) {
        return;
    }
    if (wound) {
        sinceWound = 0;
        const ClipId id = y > 0.15f ? kCrouchForward : kCrouch;
        if (move == Move::Manual) {
            score.Land();
        }
        if (move != Move::Crouch) {
            Show(Move::Crouch, id, 8);
        } else if (clip != id) {
            Change(id, 8);
        }
    } else if (++sinceWound > 10 && move == Move::Crouch && !manual) {
        Show(Move::Ride, kRide, 14);
    } else if (halfway >= 5 && move != Move::Manual && lastAirtime == 0 && RaceStage() >= 2) {
        Show(Move::Manual, y > 0 ? kNoseManual : kManual, 6);
        LOG("P%u manual\n", player + 1);
    } else if (move == Move::Manual && (!manual || lastAirtime > 5)) {
        score.Land();
        Show(Move::Ride, kRide, 14);
    }
}

void Rider::InTheAir(const PADStatus* pad, f32 x, f32 y, u32 player) {
    const Clip& c = ClipOf(clip);
    // The stick still held where the flick ended: once more around.
    if (c.split && frame == c.split && flick.Held() && grab == kRide) {
        constexpr u8 kSingles[4] = {kKickflip, kHeelflip, kNollieKickflip, kNollieHeelflip};
        for (u32 i = 0; i < 4; ++i) {
            if (clip == kFlick + kSingles[i]) {
                clip = flip = kDoubleFlips + i;
                if (hopping) { // from where the kart is now: lands when the board is upright again
                    const f32 t = static_cast<f32>(hopFrames), g = 8 * kHopHeight / (kAirFrames * kAirFrames);
                    const f32 v = g * (kAirFrames / 2 - t), left = kDoubleAirFrames - t;
                    hopGravity = -2 * (g * t * (kAirFrames - t) / 2 + v * left) / (left * left);
                    hopTime = kDoubleAirFrames;
                }
                LOG("P%u doubles it\n", player + 1);
                break;
            }
        }
    }
    const u32 pop = ClipOf(flip).pop;
    if (frame < pop) {
        return;
    }
    // R and the right stick: a grab. The clips are ollies on the same time line.
    const bool holds = pad && (pad->button & PAD_TRIGGER_R) && x * x + y * y > 0.25f;
    const bool ollie = flip == kFlick + kOllie || flip == kFlick + kNollie;
    const bool grabbing = clip != flip;
    if (!grabbing && holds && grab == kRide && frame < pop + 24 && frame > pop + (ollie ? 2 : 18) && pose.deckUp.y > (ollie ? 0.5f : 0.9f)) {
        const f32 side = mirrored ? -x : x;
        grab = Abs(side) > Abs(y) ? (side > 0 ? kMethod : kCrossBone) : y > 0 ? kMelon : kTweak;
        Change(grab, 6);
        LOG("P%u grab %u\n", player + 1, grab - kMethod);
    } else if (grabbing && !holds && frame < pop + 26) {
        Change(flip, 8); // let go early
    }
    grabFrames += grabbing && holds;
    // The left stick held all the way over: a 180.
    const s32 stick = pad ? pad->stickX : 0;
    const f32 turn = kPi / kSpinTime;
    if (frame < c.landing) {
        if (Abs(spin) >= kSpun) {
            spin = Clamp(spin + (spin > 0 ? turn : -turn), -kPi, kPi);
        } else if (stick > 70 || stick < -70) {
            spin += stick > 0 ? turn : -turn;
        } else {
            spin = spin > 0 ? Max(spin - turn, 0.0f) : Min(spin + turn, 0.0f);
        }
    }
}

void UpdateRider(Rider& r, u32 player, void* link) {
    u8* state = StateOf(link);
    u8* dynamics = DynamicsOf(link);
    const PADStatus* pad = PadOf(player);
    const u32 airtime = At(state, 0x1C);
    r.damaged = At<s32>(At<void*>(PartsOf(link), 0x2C), 0x1C) != -1;
    const bool respawning = Respawning(state);
#ifdef WIISKATE_LOG
    static u32 last[kMaxPlayers];
    static s32 stage;
    if (stage != RaceStage()) {
        stage = RaceStage();
        LOG("race stage %d\n", stage);
    }
    const u32 now = respawning | (At(state, 0x8) >> 5 & 2) | r.damaged << 2;
    if (now != last[player]) {
        last[player] = now;
        LOG("P%u%s%s%s at (%d, %d, %d), speed %d\n", player + 1, now & 1 ? " respawning" : "", now & 2 ? " MKW trick" : "",
            now & 4 ? " damaged" : "", static_cast<s32>(At<f32>(dynamics, 0x68)), static_cast<s32>(At<f32>(dynamics, 0x6C)),
            static_cast<s32>(At<f32>(dynamics, 0x70)), static_cast<s32>(At<f32>(dynamics, 0xE0)));
    }
#endif

#ifdef WIISKATE_LAPS // test aid: a lap ends every so many frames
    static u32 raced;
    raced = RaceStage() == 2 ? raced + 1 : 0;
    if (raced % WIISKATE_LAPS == WIISKATE_LAPS - 1) {
        RaceinfoPlayer_EndLap(At<void**>(g_raceManager, 0xC)[player]);
    }
#endif

    r.Steer(pad, player);
    const bool trick = r.move == Move::Trick;
    const Clip& clip = ClipOf(r.clip);
    const bool popped = trick && r.frame == clip.pop;
    const bool inAir = r.InAir();
    const bool rolling = r.move == Move::Ride || r.move == Move::Push || (trick && r.frame >= clip.landing);
    const bool atRest = !pad || (Abs(pad->substickX) < 25 && Abs(pad->substickY) < 25);
    r.rolled = rolling && atRest ? r.rolled + 1 : 0;
    r.trickFrames = inAir ? r.trickFrames + 1 : 0;
    r.Animate();

    const bool landed = airtime == 0 && r.lastAirtime > 0;
    r.lastAirtime = airtime;
    // Popped just before the kart came down: the hop follows now.
    const bool late = landed && !r.hopping && r.trickFrames > 1 && r.trickFrames < kLateHop;
    if (landed && r.trickFrames >= kLateHop && r.pose.deckUp.y < kUpright) {
        LOG("P%u bails: landed while the board was flipping\n", player + 1);
        r.slipPending = RaceStage() >= 2;
        r.trickFrames = 0;
        r.spin = 0;
        r.Show(Move::Ride, kRide, 10);
        r.score.Bail();
    } else if (inAir) {
        r.score.Show(r.flip, r.grabFrames >= 8 ? r.grab : static_cast<ClipId>(kRide), Abs(r.spin) >= kSpun, 0);
        if (r.move == Move::Trick && r.frame >= ClipOf(r.clip).landing) {
            if (respawning) { // fell off the course
                r.score.Clear();
            } else {
                r.score.Land();
            }
            LOG("P%u lands trick %u, grab %u, spin %d: %d points, multiplier now x%d/10\n", player + 1, r.flip - kFlick, r.grab,
                static_cast<s32>(r.spin * 57.3f), r.score.points, static_cast<s32>(r.score.Multiplier() * 10));
            if (Abs(r.spin) >= kSpun) { // after half a turn the rider stands mirrored
                r.Show(Move::Ride, kRide, 20);
                r.mirrored = !r.mirrored;
            } else if (r.spin != 0) {
                r.Change(r.clip, 8);
            }
            r.spin = 0;
        }
    } else if (r.move == Move::Manual && r.frame > kManualFree) {
        ++r.manualFrames;
        r.score.Show(r.clip, kRide, false, kManualPoints * static_cast<f32>(r.manualFrames));
    }
    if (r.move != Move::Manual) {
        r.manualFrames = 0;
    }
    r.score.Update(inAir || r.move == Move::Manual);
    r.tilted = Clamp(r.tilted + (r.move == Move::Manual ? 0.12f : -0.08f), 0.0f, 1.0f);
    if (trick && r.move == Move::Trick && r.frame <= clip.pop + 1) {
        // Kart::Trick: next trick (1 = up) and its 14-frame timer, as from the D-pad. The game does
        // the trick (and gives the boost) if the kart leaves a ramp.
        if (void* t = KartLink_GetTrick(link)) {
            At<u8>(t, 0x18) = 1;
            At<u16>(t, 0x1A) = 14;
        }
    }
    if ((popped || late) && airtime == 0 && !r.hopping && !r.damaged && RaceStage() >= 2 && !respawning) {
        // As Kart::Movement::Hop, with a gravity that makes it last as long as Skate's ollie.
        r.gravity = At<f32>(dynamics, 0x148);
        At<f32>(dynamics, 0x78) = 4.0f * kHopHeight / kAirFrames; // external velocity, up
        At<f32>(dynamics, 0x114) = 0.0f;                          // vertical force
        r.hopTime = kAirFrames;
        r.hopGravity = -8.0f * kHopHeight / (kAirFrames * kAirFrames);
        r.hopping = true;
        r.hopFrames = 0;
        LOG("P%u hops at y %d\n", player + 1, static_cast<s32>(At<f32>(dynamics, 0x6C)));
    }
    if (r.hopping) {
        ++r.hopFrames;
        if (r.hopFrames == 22) {
            LOG("P%u at y %d in the middle of the hop\n", player + 1, static_cast<s32>(At<f32>(dynamics, 0x6C)));
        }
        if ((r.hopFrames > 3 && airtime == 0) || r.hopFrames > r.hopTime + 3 || respawning) {
            At<f32>(dynamics, 0x148) = r.gravity;
            r.hopping = false;
            LOG("P%u hop over after %u frames, airtime %u\n", player + 1, r.hopFrames, airtime);
        } else {
            At<f32>(dynamics, 0x148) = r.hopGravity;
        }
    }

    // Drifting: down on the board with a hand on the inner rail. Tricks go first.
    const s32 side = r.damaged || r.slipPending || respawning || RaceStage() < 2 ? 0 : DriftOf(link);
    if (side && (rolling || r.move == Move::Drift)) {
        const ClipId id = (side > 0) != r.mirrored ? kDriftRight : kDriftLeft;
        if (r.move != Move::Drift) {
            r.Show(Move::Drift, id, 8);
            LOG("P%u drifts %s\n", player + 1, side > 0 ? "right" : "left");
        } else if (r.clip != id) {
            r.Change(id, 12);
        }
    } else if (!side && r.move == Move::Drift) {
        r.Show(Move::Ride, kRide, 14);
        LOG("P%u drift over\n", player + 1);
    }
    r.leaning = Clamp(r.leaning + (r.move == Move::Drift ? 0.08f : -0.12f), 0.0f, 1.0f);

    // Pushing while accelerating: again and again while the kart gains speed, with a glide in
    // between once it is fast. Not while drifting, in the air or with a trick on the stick.
    const bool gas = pad ? (pad->button & PAD_BUTTON_A) != 0 : (At(state, 0x4) & 1) != 0;
    const bool drift = pad ? (pad->button & PAD_TRIGGER_R) != 0 : (At(state, 0x4) & 4) != 0;
    const f32 speed = At<f32>(dynamics, 0xE0);
    const bool canPush = rolling && atRest && !r.damaged && !r.slipPending && airtime < 6 && RaceStage() >= 2 && gas &&
                         !drift && speed > 3.0f;
    if (r.move == Move::Drift) {
        r.glided = 0;
    } else if (r.move == Move::Push) {
        r.glided = 0;
        if (!canPush) {
            r.Show(Move::Ride, kRide, 6);
        }
    } else {
        ++r.glided;
        const bool straight = !pad || Abs(pad->stickX) <= 60;
        if (canPush && straight && r.rolled > kMotorWait && r.glided >= (speed < 65.0f ? 4u : 50u)) {
            r.Show(Move::Push, kPush, 8);
        }
    }
}

} // namespace

Skater& SkaterOf(u32 player) {
    return g_riders[player];
}

// Kart::Movement::Update (pass 0)
HOOK(0x805788DC, void, MovementUpdate, (void* self)) {
    MovementUpdate_original(self);
    const u32 player = PlayerOf(self);
    if (player >= kMaxPlayers) {
        return;
    }
    Rider& r = g_riders[player];
    if (r.kart != self || g_racesBuilt[player] != g_builds) {
        r = {};
        r.kart = self;
        g_racesBuilt[player] = g_builds;
        r.skating = WantsSkateboard(player);
        r.up = {0, 1, 0}, r.right = {1, 0, 0}, r.forward = {0, 0, 1};
        r.pose = Sample(kRide, 0);
        r.clip = kRide;
        LOG("P%u: %s\n", player + 1, r.skating ? "skateboard" : "normal kart");
    }
    if (r.skating) {
        UpdateRider(r, player, self);
    }
}

// KartSub::calcPass1: collisions and the final pose of this frame
HOOK(0x80596CFC, void, KartPass1, (void* self)) {
    KartPass1_original(self);
    const u32 player = PlayerOf(self);
    if (player >= kMaxPlayers || !g_riders[player].skating) {
        return;
    }
    Rider& r = g_riders[player];
    const u8* dynamics = DynamicsOf(self);
    const f32 x = At<f32>(dynamics, 0x100), y = At<f32>(dynamics, 0x104), z = At<f32>(dynamics, 0x108),
              w = At<f32>(dynamics, 0x10C);
    r.right = {1 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y)};
    r.up = {2 * (x * y - w * z), 1 - 2 * (x * x + z * z), 2 * (y * z + w * x)};
    r.forward = {2 * (x * z + w * y), 2 * (y * z - w * x), 1 - 2 * (x * x + y * y)};
    r.position = At<V3>(dynamics, 0x68);
    r.standing = RaceStage() < 2;
    if (r.slipPending && (At(StateOf(self), 0x1C) == 0 || Respawning(StateOf(self)))) {
        r.slipPending = false;
        KartLink_SetDamageType(self, 0); // refuses by itself during a star, a respawn, ...
    }
}

// Kart::Movement::UpdateVehicleSpeed: a skateboard rolls on without A.
HOOK(0x8057AB68, void, VehicleSpeed, (void* self)) {
    const u32 player = PlayerOf(self);
    if (player >= kMaxPlayers || !g_riders[player].skating) {
        VehicleSpeed_original(self);
        return;
    }
    const f32 stock = g_coastFactor;
    // Supply gas just for this speed calculation. Never overwrite brake input
    // or restore unrelated bits that the game changed during the call.
    const Rider& r = g_riders[player];
    u8* state = StateOf(self);
    u32& flags = At(state, 4);
    constexpr u32 gas = 1, brake = 2;
    const bool assist = r.kart == self && r.move == Move::Manual && !r.damaged && !r.slipPending &&
                        RaceStage() == 2 && !Respawning(state) && !At(state, 0x1C) && !(flags & (gas | brake));
    if (assist) flags |= gas;
    g_coastFactor = 1.0f - (1.0f - stock) * kRollingResistance;
    asm volatile("" ::: "memory");
    VehicleSpeed_original(self);
    if (assist) flags &= ~gas;
    g_coastFactor = stock;
}

// Kart::Physics::__ct: a race is loading.
HOOK(0x805B4AF8, void*, DynamicsCt, (void* self, u32 a, u32 b, u32 c)) {
    ++g_builds;
    ForgetModels();
    return DynamicsCt_original(self, a, b, c);
}

// Kart::Manager::__dt: the race is left; its addresses will be used for other things.
HOOK(0x8058FDD4, void*, ManagerDt, (void* self, s32 free)) {
    for (Rider& r : g_riders) {
        r.kart = nullptr;
        r.skating = false;
    }
    ForgetModels();
    ForgetHud();
    return ManagerDt_original(self, free);
}
