// The kart under the skater: a port of the kart physics mode in the PC version
// (wiicompiled-patch/files/runtime/src/wiiskate/kart_movement_hook.cpp; addresses and layouts:
// CLAUDE.md). The Skate engine's part, the pose, comes from recorded clips instead.
#include "flick.h"
#include "game.h"
#include "hook.h"
#include "menu.h"
#include "mdl.h"
#include "skater.h"

extern "C" void RaceinfoPlayer_EndLap(void* player);

namespace {

constexpr f32 kHopHeight = 800.0f;         // game units
constexpr f32 kGridHop = 200.0f;           // before the start, where the kart stands still
constexpr f32 kCameraBack = 1.0f / 30;     // per frame: after the start the camera follows hops again
constexpr f32 kRollingResistance = 0.1f;   // of what a kart loses without A
constexpr f32 kAirFrames = 43.0f;          // Skate's ollie, pop to landing (as the clips)
constexpr f32 kDoubleAirFrames = 51.0f;    // a double flip needs longer
constexpr u32 kChristOut = 12;             // frames before the landing in which Christ Air comes back
constexpr u32 kChristRoom = 24;            // closer to the landing than this it does not start
constexpr f32 kFeeler = 50.0f;             // the kart is on the ground with its origin this far above it
constexpr u32 kSettle = 45;                // frames after a landing in which the kart may not bounce
constexpr f32 kSettleSpeed = 1.5f;         // the suspension lifts it this fast at most, units per frame
constexpr u32 kLateHop = 10;               // frames after the pop in which a landing kart still hops
constexpr f32 kUpright = 0.7f;             // the deck's up.y; less = still flipping
constexpr u32 kMotorWait = 20;             // rolling this long before pushing again

constexpr f32 kSpinTime = 36.0f;           // frames for a 180
constexpr f32 kPi = 3.14159265f;
constexpr f32 kSpun = 0.45f * kPi;         // turned this far it becomes a 180
constexpr f32 kManualPoints = 0.5f;        // per frame, after kManualFree
constexpr u32 kManualFree = 20, kLoop = 40;       // the manual and drift clips loop from there
constexpr u32 kManualStart = 14;           // the manual clips only stand until there
constexpr u32 kWindUp = 30;                // frames a manual goes on with the stick pulled back for a flick
constexpr u32 kFlickThrough = 8;           // frames the flick may then take
constexpr u32 kManualAir = 25;             // a manual goes on over a jolt this long
constexpr u32 kBuffer = 10;                // a flick this long before the landing still counts
constexpr f32 kCatch = 1.0f / 8;           // per frame: into the manual's pose before the landing
constexpr u32 kCatchFrames = 12;           // before the landing
constexpr u32 kCoffinSit = 24;             // the Coffin clip has both hands on the board from here
constexpr u32 kTriggerSlack = 4;           // frames a button may slip during a grab or a Coffin
constexpr u32 kSwaying = 45;               // frames after a hop until the kart stands still on its springs again

// The mirrored rider does the mirrored trick for the same stick movement (skate-game's
// gesture_mapping_data.rs, order of Trick).
constexpr u8 kMirroredTrick[kTricks] = {0, 2, 1, 6, 7, 8, 3, 4, 5, 12, 13, 14, 9, 10, 11,
                                        15, 17, 16, 21, 22, 23, 18, 19, 20, 27, 28, 29, 24, 25, 26};

// Coffin: lying on the rolling board. Rise: getting up from it.
enum class Move { Ride, Push, Crouch, Manual, Coffin, Rise, Drift, Air, Trick };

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
    u32 windUp;     // frames the stick is pulled back during a manual
    u32 otherWay;   // frames it is held halfway to the other end during a manual
    u32 centred;    // frames it is at rest; `wasCentred`: since the last flick
    bool wasCentred;
    bool nose;      // the manual the stick asks for
    u32 queued, queuedFor; // a flick shortly before the landing, and the frames it still counts
    f32 caught;     // 0-1: in the manual's pose before the landing
    u32 sinceLanding;
    bool lined;     // the trick comes straight from a manual or Coffin
    ClipId balance; // which one
    // Both triggers
    u32 slipped;    // frames a button is up during a grab or a Coffin
    bool stale;     // both still held from a Coffin that a flick ended
    // Trick
    ClipId flip, grab;       // grab: kRide = none
    u32 grabFrames;
    u32 manualFrames;
    bool offRamp;            // the grab began in the air off a ramp, without an ollie
    bool claimTrick;         // give the game a trick for its boost
    bool grabHeld;           // the grab's input is still held: loop its hold
    bool grabEnding;         // the grab was let go or the kart landed: play its out
    f32 spin;                // radians, to the right
    // Kart
    u32 rolled, glided;
    u32 trickFrames, lastAirtime;
    bool hopping, slipPending, damaged;
    u32 hopFrames;
    f32 gravity;             // the game's
    f32 hopTime, hopGravity; // frames from the pop to the ground
    f32 hopHeight, hopSpeed; // above the pop, now
    f32 popped;              // the height it popped at
    f32 cameraStays;         // 0-1: how much of a hop the camera does not follow
    u32 settling;            // frames left in which a landing may not bounce
    u32 swaying;             // frames left until its tires show where the ground is
    V3 place, velocity;      // the kart's, per frame
    f32 fall;                // the game's gravity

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
    void Idle();
    void EndBalance();
    void FaceForward();
    void Catch();
    bool Balancing() const { return move == Move::Manual || move == Move::Coffin; }
    // The Coffin's triggers and buttons are not the kart's.
    bool InCoffin() const { return move == Move::Coffin || (move == Move::Trick && grab == kCoffin && grabHeld); }
    f32 HopLeft() const { return hopTime - static_cast<f32>(hopFrames); }
    void InTheAir(const PADStatus* pad, f32 x, f32 y, u32 player);
    void ExtendHop(f32 frames);
    bool LandsWithin(u32 frames) const;
    ClipId ChooseGrab(const PADStatus* pad, f32 x, f32 y);
    bool ChristHeld(const PADStatus* pad) const;
    bool GrabHeld(ClipId id, const PADStatus* pad, f32 x, f32 y) const;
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

// Kart::Killer: the player is a Bullet Bill.
bool InBullet(const u8* state) { return At(state, 0xC) & 0x8000000; }

} // namespace

bool ModeHasSkateboards(const u8* scenario) {
    const u32 mode = At(scenario, 0xB50); // 0 Grand Prix, 1 VS, 3 battle
    return mode <= 1 || mode == 3;
}

bool WantsSkateboard(u32 player) {
    const u8* scenario = g_racedata + 0x20;
    const u8* racer = scenario + 0x8 + player * 0xF0;
#ifdef WIISKATE_CPU
    const bool local = player == 0;
#else
    const bool local = At(racer, 0x10) == 0;
#endif
#ifdef WIISKATE_VEHICLE
    const bool picked = true;
#else
    const bool picked = PicksSkateboard(player);
#endif
    return local && At(racer, 0x8) <= 2 && ModeHasSkateboards(scenario) && picked && ClipsValid();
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
    case Move::Coffin: frame = frame >= ClipOf(clip).loopEnd ? ClipOf(clip).loopStart : frame; break;
    case Move::Air: frame = frame >= frames ? 0 : frame; break;
    case Move::Rise:
    case Move::Trick:
        if (frame + 13 >= frames) {
            Show(Move::Ride, kRide, 12);
        }
        break;
    }
}

// A manual or Coffin is over.
void Rider::EndBalance() {
    balance = clip;
    score.Land();
    manualFrames = 0;
}

// Only rides: during a Bullet Bill.
void Rider::Idle() {
    if (Balancing()) {
        EndBalance();
    }
    if (move == Move::Coffin) {
        FaceForward();
    }
    if (move != Move::Ride) {
        Show(Move::Ride, kRide, 10);
    }
    flick = {}; // also a movement half done
    grab = kRide;
    spin = tilted = leaning = caught = 0;
    hopping = offRamp = claimTrick = grabHeld = grabEnding = lined = slipPending = false;
    stale = true; // triggers held through it start nothing
    halfway = queuedFor = settling = trickFrames = rolled = 0;
    score.Update(false);
    Animate();
}

// After a 180 into a Coffin the rider lies the other way round until it ends.
void Rider::FaceForward() {
    if (spin != 0) {
        mirrored = !mirrored;
        spin = 0;
    }
}

// Lands a trick on two wheels: over the last frames of the air into the pose of the manual the stick
// already asks for.
void Rider::Catch() {
    const bool turned = Abs(spin) >= kPi - 0.01f;
    const bool holding = grab != kRide && clip == grab && grabHeld;
    const bool ending = move == Move::Air ? lastAirtime > 5
                      : InAir() && !holding && (hopping ? HopLeft() <= static_cast<f32>(kCatchFrames)
                                                        : frame + kCatchFrames >= ClipOf(clip).landing);
    const bool wanted = ending && halfway >= 3 && (spin == 0 || turned) && pose.deckUp.y > 0.85f;
    caught = Clamp(caught + (wanted ? kCatch : -kCatch), 0.0f, 1.0f);
    if (caught <= 0 || (move != Move::Trick && move != Move::Air)) {
        caught = 0;
        return;
    }
    Pose manual = Sample(nose ? kNoseManual : kManual, kLoop);
    if (mirrored != turned) {
        manual = Mirrored(manual);
    }
    if (Dot(pose.deckForward, manual.deckForward) < 0) {
        pose.deckForward = pose.deckForward * -1.0f; // the board looks the same from both ends
    }
    pose = Blend(pose, manual, caught * caught * (3 - 2 * caught));
}

// Flick-it, manuals, the Coffin and what happens in the air.
void Rider::Steer(const PADStatus* pad, u32 player) {
    const bool usable = pad && !damaged && !slipPending;
    f32 x = usable ? static_cast<f32>(pad->substickX) / 95.0f : 0.0f, y = usable ? static_cast<f32>(pad->substickY) / 95.0f : 0.0f;
    const f32 length = Sqrt(x * x + y * y);
    if (length > 1) {
        x *= 1 / length, y *= 1 / length;
    }
    s32 found = flick.Update(x, y);
    const bool triggers = usable && (pad->button & PAD_TRIGGER_L) && (pad->button & PAD_TRIGGER_R);
    stale = stale && triggers;
    ++sinceLanding;
    centred = length < 0.25f ? centred + 1 : 0;
    wasCentred = wasCentred || centred >= 3;
    const bool canTrick = move != Move::Trick || frame >= ClipOf(clip).landing;
    // A flick during a jump must not interrupt a spin or the manual setup. Shortly before the landing
    // it is kept for the ground. It must be a new movement (not the stick on its way back from the
    // last flick), and not a grab's.
    if (found >= 0 && !canTrick && frame >= 6 && wasCentred && grab == kRide &&
        !(pad->button & (PAD_TRIGGER_L | PAD_TRIGGER_R))) {
        queued = static_cast<u32>(found);
        queuedFor = kBuffer;
    } else if (queuedFor) {
        --queuedFor;
        if (halfway >= 3 || !usable) {
            queuedFor = 0; // a manual instead
        } else if (found < 0 && canTrick && lastAirtime == 0) {
            found = static_cast<s32>(queued);
        }
    }
    if (found >= 0 && (canTrick || frame < 6)) {
        queuedFor = 0;
        wasCentred = false;
        if (move == Move::Coffin) {
            stale = triggers;
            FaceForward();
        }
        const ClipId id = kFlick + (mirrored ? kMirroredTrick[found] : static_cast<u32>(found));
        if (canTrick) {
            const bool balanced = Balancing();
            if (balanced) {
                EndBalance();
            }
            lined = balanced || move == Move::Rise;
            balance = move == Move::Rise ? static_cast<ClipId>(kCoffin) : balance;
            Show(Move::Trick, id, lined ? 8 : 5);
            flip = id;
            offRamp = false;
            grab = kRide;
            grabFrames = 0;
            grabHeld = grabEnding = false;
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
    // The kart often bounces after a landing; a trigger in the air is a grab.
    const bool grabs = usable && (pad->button & (PAD_TRIGGER_L | PAD_TRIGGER_R));
    const bool thrown = lastAirtime > (grabs ? 5 : kManualAir);
    if (move == Move::Manual) {
        // Balance on while the stick is pulled back for the next flick and while it crosses the
        // centre, so that the trick comes straight out of the manual.
        const bool rolling = usable && !thrown;
        if (rolling && wound && ++windUp <= kWindUp) {
            halfway = kFlickThrough;
            otherWay = 0;
            return;
        }
        if (rolling && !wound && !manual && halfway > 1) {
            --halfway;
            return;
        }
        if (manual) {
            windUp = 0;
            // From one end to the other: the other manual.
            otherWay = (y > 0) != (clip == kNoseManual) ? otherWay + 1 : 0;
            if (rolling && otherWay >= 5) {
                EndBalance();
                Show(Move::Manual, y > 0 ? kNoseManual : kManual, 14);
                frame = kLoop;
                otherWay = 0;
            }
        }
    }
    if (manual) {
        nose = y > 0;
    }
    halfway = manual ? (move == Move::Manual ? 5 : halfway + 1) : 0;
    if (move == Move::Coffin) {
        slipped = triggers ? 0 : slipped + 1;
        if (!usable || slipped > kTriggerSlack) {
            EndBalance();
            FaceForward();
            Show(Move::Rise, kCoffin, 10);
            frame = ClipOf(kCoffin).outStart;
            LOG("P%u gets up\n", player + 1);
        }
        return;
    }
    if (move == Move::Air) {
        // Off a ramp: the same trigger and stick combinations start a grab, from the grab's frame.
        // Not off a mere bump, with the buttons still held from the last grab.
        const ClipId wanted = lastAirtime > 5 ? ChooseGrab(pad, x, y) : static_cast<ClipId>(kRide);
        if (wanted != kRide) {
            Show(Move::Trick, wanted, 6);
            frame = ClipOf(wanted).pop;
            flip = kFlick + kOllie;
            grab = wanted;
            offRamp = true;
            grabFrames = 0;
            grabHeld = true;
            grabEnding = false;
            slipped = 0;
            claimTrick = true;
            LOG("P%u ramp grab %u\n", player + 1, wanted - kMethod);
        }
        return;
    }
    if (!canTrick) {
        return;
    }
    if (triggers && !stale && (pad->button & PAD_BUTTON_A) && (pad->button & PAD_BUTTON_X) && lastAirtime == 0) {
        if (move == Move::Manual) {
            EndBalance();
        }
        Show(Move::Coffin, kCoffin, 12);
        frame = kCoffinSit;
        slipped = 0;
        LOG("P%u coffin\n", player + 1);
        return;
    }
    if (wound) {
        sinceWound = 0;
        const ClipId id = y > 0.15f ? kCrouchForward : kCrouch;
        if (move == Move::Manual) {
            EndBalance();
        }
        if (move != Move::Crouch) {
            Show(Move::Crouch, id, 8);
        } else if (clip != id) {
            Change(id, 8);
        }
    } else if (++sinceWound > 10 && move == Move::Crouch && !manual) {
        Show(Move::Ride, kRide, 14);
    } else if (halfway >= 5 && move != Move::Manual && lastAirtime == 0) {
        // Straight from the air: on two wheels at once.
        const bool landing = sinceLanding < 20;
        Show(Move::Manual, y > 0 ? kNoseManual : kManual, 8);
        frame = landing ? kLoop : kManualStart;
        windUp = otherWay = 0;
        LOG("P%u manual%s\n", player + 1, landing ? " from the landing" : "");
    } else if (move == Move::Manual && (!manual || thrown)) {
        EndBalance();
        Show(Move::Ride, kRide, 14);
    }
}

// Stretch the hop that is already in the air: a double flip takes longer.
void Rider::ExtendHop(f32 frames) {
    if (!hopping || frames <= hopTime) {
        return;
    }
    const f32 t = static_cast<f32>(hopFrames), left = frames - t;
    if (left <= 0 || hopHeight <= 0) {
        return;
    }
    // From where the kart is now: an earlier stretch may have changed its path already.
    const f32 rise = hopHeight + hopSpeed * left;
    if (rise > 0) {
        hopGravity = -2 * rise / (left * left);
        hopTime = frames;
    } else { // falling too fast for that: fall no faster, but never rise again
        hopGravity = 0;
        hopTime = t - hopHeight / hopSpeed;
    }
    LOG("hop extended to %d frames\n", static_cast<s32>(hopTime));
}

// Where the kart will be over the next frames: does it touch the road there? A hop is timed for flat
// ground only; downhill or off a ledge it takes longer, uphill it is over sooner.
bool Rider::LandsWithin(u32 frames) const {
    if (!g_courseMgr) {
        return hopping && HopLeft() <= static_cast<f32>(frames);
    }
    constexpr u32 kFloor = 0x20E80DFF; // every kind of road a kart drives on
    constexpr u32 kStep = 2;           // a falling kart does not get through the road in this time
    const f32 speed = hopping ? hopSpeed : velocity.y, gravity = hopping ? hopGravity : fall;
    for (u32 i = frames % kStep; i <= frames; i += kStep) {
        const f32 t = static_cast<f32>(i);
        const V3 at = place + V3{velocity.x * t, speed * t + gravity * t * t / 2, velocity.z * t};
        if (speed + gravity * t < 0 && CourseMgr_IsColliding(g_courseMgr, kFeeler, &at, &g_nowhere, kFloor, nullptr, nullptr, 0)) {
            return true;
        }
    }
    return false;
}

bool Rider::ChristHeld(const PADStatus* pad) const {
    const u16 hand = mirrored ? PAD_TRIGGER_L : PAD_TRIGGER_R, other = mirrored ? PAD_TRIGGER_R : PAD_TRIGGER_L;
    return (pad->button & hand) && !(pad->button & other) && (pad->button & PAD_BUTTON_B);
}

// The grab a flick-and-trigger combination asks for. The right trigger
// with the right stick, both triggers together, or the two special ones.
ClipId Rider::ChooseGrab(const PADStatus* pad, f32 x, f32 y) {
    if (!pad) {
        return kRide;
    }
    const bool lt = pad->button & PAD_TRIGGER_L, rt = pad->button & PAD_TRIGGER_R;
    const bool both = lt && rt;
    // Christ Air: the trigger of the hand that takes the board, and B. The other stance, the other hand.
    if (ChristHeld(pad)) {
        return kChristAir;
    }
    if (both && stale) {
        return kRide;
    }
    if (both) {
        return pad->button & PAD_BUTTON_A && pad->button & PAD_BUTTON_X ? kCoffin : kDoubleGrab;
    }
    if (rt && x * x + y * y > 0.25f) {
        const f32 side = mirrored ? -x : x;
        if (Abs(side) > Abs(y)) {
            return side > 0 ? kMethod : kCrossBone;
        }
        return y > 0 ? kMelon : kTweak;
    }
    // The game's own ramp trick (the D-pad) also gets a Skate animation instead of the hidden kart one.
    if (!lt && !rt) {
        if (pad->button & PAD_BUTTON_UP) return kMelon;
        if (pad->button & PAD_BUTTON_DOWN) return kTweak;
        if (pad->button & PAD_BUTTON_LEFT) return kCrossBone;
        if (pad->button & PAD_BUTTON_RIGHT) return kMethod;
    }
    return kRide;
}

bool Rider::GrabHeld(ClipId id, const PADStatus* pad, f32 x, f32 y) const {
    if (!pad) {
        return false;
    }
    const bool lt = pad->button & PAD_TRIGGER_L, rt = pad->button & PAD_TRIGGER_R;
    if (id == kChristAir) {
        // Once it is on, the other trigger does not matter.
        return (pad->button & (mirrored ? PAD_TRIGGER_L : PAD_TRIGGER_R)) && (pad->button & PAD_BUTTON_B);
    }
    if (id == kDoubleGrab || id == kCoffin) {
        return lt && rt;
    }
    if (rt && x * x + y * y > 0.25f) {
        return true;
    }
    // A grab started with the game's own D-pad trick lasts while that direction is held.
    const u16 direction = id == kMelon ? PAD_BUTTON_UP : id == kTweak ? PAD_BUTTON_DOWN
                        : id == kCrossBone ? PAD_BUTTON_LEFT : id == kMethod ? PAD_BUTTON_RIGHT : 0;
    return direction && (pad->button & direction);
}

void ClaimGameTrick(void* link) {
    // Kart::Trick: next trick (1 = up) and its 14-frame timer, as from the D-pad. The game does the
    // trick (and gives the boost) if the kart leaves a ramp.
    if (void* t = KartLink_GetTrick(link)) {
        At<u8>(t, 0x18) = 1;
        At<u16>(t, 0x1A) = 14;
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
                ExtendHop(kDoubleAirFrames);
                LOG("P%u doubles it\n", player + 1);
                break;
            }
        }
    }
    const u32 pop = ClipOf(flip).pop;
    if (frame < pop || frame >= ClipOf(clip).landing) { // landed: the grab is over, do not come out of it again
        return;
    }
    // The triggers and the right stick: a grab. The clips are ollies on the same time line.
    const bool ollie = flip == kFlick + kOllie || flip == kFlick + kNollie;
    const bool grabbing = clip != flip;
    ClipId wanted = ChooseGrab(pad, x, y);
    const bool holding = grabbing && !grabEnding;
    if (wanted == kChristAir && !(holding && grab == kChristAir) && LandsWithin(kChristRoom)) {
        wanted = kRide; // no time to come back
    }
    // A button that is up for a moment does not end a grab.
    slipped = grabbing && GrabHeld(grab, pad, x, y) ? 0 : slipped + 1;
    const bool held = holding ? slipped <= kTriggerSlack : grabbing && !slipped;
    const Clip& gc = ClipOf(grab);
    grabHeld = held;
    // Christ Air comes out in time to be back on the board, however long the kart is in the air. The
    // other grabs are held to the landing.
    const bool comingDown = holding && grab == kChristAir && LandsWithin(kChristOut);
    if (!grabbing && wanted != kRide && grab == kRide && frame < pop + 24 && frame > pop + (ollie ? 2 : 18) &&
        pose.deckUp.y > (ollie ? 0.5f : 0.9f)) {
        grab = wanted;
        grabEnding = false;
        slipped = 0;
        Change(grab, 6);
        LOG("P%u grab %u\n", player + 1, grab - kMethod);
    } else if (grabbing && grab != kChristAir && !grabEnding && wanted == kChristAir) {
        grab = kChristAir; // B joins another grab
        Change(grab, 8);
        frame = pop + 12;  // a hand is on the board already
        grabFrames = 0;
        grabHeld = true;
        grabEnding = false;
        slipped = 0;
        LOG("P%u Christ Air\n", player + 1);
    } else if (grabbing && grab == kChristAir && grabEnding && wanted == kChristAir) {
        Change(grab, 16); // once more: there is still time
        frame = gc.loopStart;
        grabHeld = true;
        grabEnding = false;
        LOG("P%u Christ Air again\n", player + 1);
    } else if (grabbing && (!held || comingDown) && !grabEnding && (gc.loopEnd > gc.loopStart || frame < pop + 26)) {
        if (gc.loopEnd > gc.loopStart) {
            grabEnding = true;
            Change(grab, comingDown ? 10 : 8);
            LOG("P%u lets go%s\n", player + 1, comingDown ? " to land" : "");
            frame = gc.outStart ? gc.outStart : gc.loopEnd;
            if (comingDown || (hopping && HopLeft() > 0)) { // only as much of the out as there is time for
                const u32 left = comingDown ? kChristOut : static_cast<u32>(HopLeft());
                frame = left < gc.landing - frame ? gc.landing - left : frame;
            }
        } else {
            Change(flip, 8); // let go early
        }
    }
    // A hop lasts as long with a grab as without: the long entries of these two go twice as fast.
    if (grabbing && !grabEnding && held && hopping && (grab == kChristAir || grab == kCoffin) && frame + 1 < gc.loopStart) {
        ++frame;
    }
    grabFrames += grabbing && held;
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

// A kart springs back up from its suspension and the landing impulse; a skateboard stays down. Before
// the game integrates the frame's forces: speed (+0x78), force (+0x114), gravity (+0x148), all upward.
void Settle(Rider& r, const u8* state, u8* dynamics, u32 airtime, u32 lastAirtime) {
    if (airtime == 0 && lastAirtime > 2) {
        r.settling = kSettle;
    }
    constexpr u32 kHop = 1u << 19, kJumpPad = 1u << 30, kRampBoost = 1u << 31;
    constexpr u32 kInAction = 1u << 0, kCannonStart = 1u << 3, kInCannon = 1u << 4, kOverZipper = 1u << 10;
    if (r.hopping || r.damaged || (At(state, 0x4) & (kHop | kJumpPad | kRampBoost)) ||
        (At(state, 0x8) & (kInAction | kCannonStart | kInCannon | kOverZipper)) || Respawning(state)) {
        r.settling = 0; // these throw it up on purpose
    }
    if (!r.settling) {
        return;
    }
    --r.settling;
    f32& speed = At<f32>(dynamics, 0x78);
    f32& force = At<f32>(dynamics, 0x114);
    speed = Min(speed, kSettleSpeed);
    force = Min(force, kSettleSpeed - speed - At<f32>(dynamics, 0x148));
}

void UpdateRider(Rider& r, u32 player, void* link) {
    u8* state = StateOf(link);
    u8* dynamics = DynamicsOf(link);
    const PADStatus* pad = PadOf(player);
    const u32 airtime = At(state, 0x1C);
    r.damaged = At<s32>(At<void*>(PartsOf(link), 0x2C), 0x1C) != -1;
    const V3 place = At<V3>(dynamics, 0x68);
    r.velocity = place - r.place;
    r.place = place;
    r.fall = At<f32>(dynamics, 0x148);
    const bool respawning = Respawning(state);
    if (InBullet(state)) { // no tricks: whatever was going on is over, and nothing starts
        r.Idle();
        r.lastAirtime = airtime;
        return;
    }
    // Left a ramp (not a hop of ours): an air, in which the grabs can start.
    // A bump does not end a manual or a crouch; Steer() ends the manual when the air gets longer.
    if ((airtime > 5 || (airtime > 0 && r.lastAirtime == 0 && r.move != Move::Crouch && r.move != Move::Rise)) &&
        !r.hopping && !r.Balancing() && r.move != Move::Trick && r.move != Move::Air && r.move != Move::Drift &&
        RaceStage() >= 2 && !respawning && !r.damaged) {
        r.Show(Move::Air, kRide, 8);
        r.flip = kFlick + kOllie;
        r.grab = kRide;
        r.grabFrames = 0;
        r.spin = 0;
        r.trickFrames = 0;
    }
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

    if (respawning && r.Balancing()) {
        r.EndBalance();
        r.FaceForward();
        r.Show(Move::Ride, kRide, 10);
    }
    r.Steer(pad, player);
    if (r.claimTrick) {
        r.claimTrick = false;
        ClaimGameTrick(link);
    }
    const bool trick = r.move == Move::Trick;
    const Clip& clip = ClipOf(r.clip);
    const bool popped = trick && r.frame == clip.pop;
    const bool inAir = r.InAir();
    const bool rolling = r.move == Move::Ride || r.move == Move::Push || (trick && r.frame >= clip.landing);
    const bool atRest = !pad || (Abs(pad->substickX) < 25 && Abs(pad->substickY) < 25);
    r.rolled = rolling && atRest ? r.rolled + 1 : 0;
    r.trickFrames = inAir ? r.trickFrames + 1 : 0;
    // A held grab repeats its loop; the recorded clip is far longer than any one ramp.
    if (r.move == Move::Trick && r.grab != kRide && r.grabHeld && !r.grabEnding) {
        const Clip& g = ClipOf(r.clip);
        if (g.loopEnd > g.loopStart && r.frame >= g.loopEnd) {
            r.frame = g.loopStart + (r.frame - g.loopEnd) % (g.loopEnd - g.loopStart);
        }
    }
    r.Animate();
    // The kart is still higher than the clip expects (off a ledge, down a slope): wait for the ground.
    if (inAir && airtime > 0 && r.move == Move::Trick && r.frame >= ClipOf(r.clip).landing && !respawning && !r.damaged) {
        r.frame = ClipOf(r.clip).landing - 1;
    }
    r.Catch();

    const bool landed = airtime == 0 && r.lastAirtime > 0;
    const u32 flown = r.lastAirtime;
    r.lastAirtime = airtime;
    // Popped just before the kart came down: the hop follows now.
    const bool late = landed && !r.hopping && !r.offRamp && r.trickFrames > 1 && r.trickFrames < kLateHop;
    if (landed && r.trickFrames >= kLateHop && r.pose.deckUp.y < kUpright && !(r.grab != kRide && (r.grabHeld || r.grabEnding))) {
        LOG("P%u bails: landed while the board was flipping\n", player + 1);
        r.slipPending = RaceStage() >= 2; // no spinning out on the grid
        r.trickFrames = 0;
        r.spin = 0;
        r.Show(Move::Ride, kRide, 10);
        r.score.Bail();
        r.grabHeld = r.grabEnding = false;
    } else if (landed && r.move == Move::Air) {
        r.sinceLanding = 0;
        r.Show(Move::Ride, kRide, 10);
        r.grabHeld = r.grabEnding = false;
    } else if (r.lined && r.move == Move::Trick && r.frame <= clip.pop) {
        // The manual counts on until the pop.
        r.score.Ride(r.balance, kManualPoints * static_cast<f32>(r.frame));
    } else if (inAir) {
        if (popped && r.lined) {
            r.score.Land();
        }
        // The kart is down before the clip is: on to the clip's landing.
        const bool down = airtime == 0 && r.InAir() &&
                          (r.trickFrames >= kLateHop || (landed && r.offRamp));
        const bool lies = down && r.InCoffin() && r.clip == kCoffin && !r.damaged;
        if (down && !lies) {
            r.Change(r.clip, 6);
            r.frame = ClipOf(r.clip).landing;
        }
        r.score.Show(r.flip, r.grabFrames >= 8 ? r.grab : static_cast<ClipId>(kRide), Abs(r.spin) >= kSpun);
        if (lies) { // and rides on like that, from the same frame of the clip
            r.score.Land();
            if (r.spin != 0 || r.frame < kCoffinSit) {
                r.Change(kCoffin, 8);
            }
            r.spin = Abs(r.spin) >= kSpun ? (r.spin > 0 ? kPi : -kPi) : 0.0f;
            r.frame = r.frame < kCoffinSit ? kCoffinSit : r.frame;
            r.move = Move::Coffin;
            r.slipped = r.manualFrames = 0;
            r.grabHeld = r.grabEnding = false;
            LOG("P%u lands in a coffin\n", player + 1);
        } else if (r.move == Move::Trick && r.frame >= ClipOf(r.clip).landing) {
            r.sinceLanding = 0;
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
            r.grabHeld = r.grabEnding = false;
        }
    } else if (r.Balancing() && (++r.manualFrames > kManualFree || r.score.Chained())) {
        // Straight from a trick it counts at once; otherwise a short one does not.
        r.score.Ride(r.clip, kManualPoints * static_cast<f32>(r.manualFrames));
    }
    if (r.Balancing() && r.manualFrames % 30 == 0) {
        LOG("P%u balances for %u frames, speed %d\n", player + 1, r.manualFrames, static_cast<s32>(At<f32>(dynamics, 0xE0)));
    }
    if (!r.Balancing()) {
        r.manualFrames = 0;
    }
    if (r.move != Move::Trick) {
        r.lined = false;
    }
    // The line's time also stands still between a manual and the pop of the next trick.
    r.score.Update(inAir || r.Balancing() || r.move == Move::Rise || (r.lined && r.frame < clip.pop));
    r.tilted = Clamp(r.tilted + (r.move == Move::Manual ? 0.12f : -0.08f), r.caught, 1.0f);
    if (trick && r.move == Move::Trick && r.frame <= clip.pop + 1) {
        ClaimGameTrick(link);
    }
    if ((popped || late) && airtime == 0 && !r.hopping && !r.damaged && !respawning) {
        // As Kart::Movement::Hop, with a gravity that makes it last as long as Skate's ollie.
        r.gravity = At<f32>(dynamics, 0x148);
        const f32 top = RaceStage() < 2 ? kGridHop : kHopHeight;
        At<f32>(dynamics, 0x78) = 4.0f * top / kAirFrames;        // external velocity, up
        At<f32>(dynamics, 0x114) = 0.0f;                          // vertical force
        r.hopTime = kAirFrames;
        r.hopGravity = -8.0f * top / (kAirFrames * kAirFrames);
        r.hopHeight = 0;
        r.popped = At<f32>(dynamics, 0x6C);
        r.hopSpeed = 4.0f * top / kAirFrames;
        r.hopping = true;
        r.hopFrames = 0;
        LOG("P%u hops at y %d\n", player + 1, static_cast<s32>(At<f32>(dynamics, 0x6C)));
    }
    r.swaying = r.hopping ? kSwaying : r.swaying - (r.swaying > 0);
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
            r.hopHeight += r.hopSpeed + r.hopGravity / 2;
            r.hopSpeed += r.hopGravity;
        }
    }

    Settle(r, state, dynamics, airtime, flown);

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
    const u32 player = PlayerOf(self);
    // In a Coffin the board drives by itself: the held triggers must not brake, reverse, hop or
    // drift. The game reads its buttons into these flags anew every frame.
    if (player < kMaxPlayers && g_riders[player].kart == self && g_riders[player].skating && g_riders[player].InCoffin()) {
        const Rider& r = g_riders[player];
        u8* state = StateOf(self);
        if (RaceStage() == 2 && !r.damaged && !r.slipPending && !Respawning(state)) {
            constexpr u32 kGas = 1, kBrake = 2, kDriftInput = 4, kHopStart = 0x80;
            At(state, 4) = (At(state, 4) & ~(kBrake | kDriftInput | kHopStart)) | kGas;
        }
    }
    MovementUpdate_original(self);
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
    r.standing = RaceStage() < 2 && !r.swaying;
    r.cameraStays = RaceStage() < 2 ? 1.0f : Max(r.cameraStays - kCameraBack, 0.0f);
    if (r.slipPending && (At(StateOf(self), 0x1C) == 0 || Respawning(StateOf(self)))) {
        r.slipPending = false;
        KartLink_SetDamageType(self, 0); // refuses by itself during a star, a respawn, ...
    }
}

// RaceCamera::Update. On the grid it is close to the ground, circling the kart: following a hop it
// would look into the sky. It sees the kart where it popped.
HOOK(0x805A21D0, void, CameraUpdate, (void* self, u32 paused)) {
    const u32 player = At<u8>(self, 0x9C);
    const Rider* r = player < kMaxPlayers ? &g_riders[player] : nullptr;
    if (!r || !r->kart || !r->skating || !r->hopping || r->cameraStays <= 0) {
        CameraUpdate_original(self, paused);
        return;
    }
    f32& y = At<f32>(DynamicsOf(r->kart), 0x6C);
    const f32 there = y;
    y = there - (there - r->popped) * r->cameraStays;
    asm volatile("" ::: "memory");
    CameraUpdate_original(self, paused);
    y = there;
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
    const bool drives = r.Balancing() || r.move == Move::Rise || (r.move == Move::Trick && r.lined);
    const bool assist = r.kart == self && drives && !r.damaged && !r.slipPending &&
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
    ForgetRaceDisplay();
    return ManagerDt_original(self, free);
}
