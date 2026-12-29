// Native test of the actual rider update with a simulated kart and speed callback.
#include "patterns.h"
#include "../src/hook.h"
#include "../src/game.h"
#include "../src/mdl.h"
#include <cmath>

static PADStatus pad;
static u32 observed;
alignas(4) static u8 race[64], state[64], parts[64], linkData[256], body[160], physics[384], damage[64], driver[64];
u8* g_raceManager = race;
u8* g_racedata;
f32 g_coastFactor = 0.98f;
static void VehicleSpeed_original(void*) {
    observed = At(state, 4);
    At(state, 4) |= 0x100;
}
static void MovementUpdate_original(void*) {}
static void KartPass1_original(void*) {}
static void* DynamicsCt_original(void*, u32, u32, u32) { return nullptr; }
static void* ManagerDt_original(void*, s32) { return nullptr; }
void KartLink_SetDamageType(void*, s32) {}
void* KartLink_GetTrick(void*) { return nullptr; }
const PADStatus* PadOf(u32) { return &pad; }
bool ClipsValid() { return true; }
void ForgetModels() {}
void ForgetHud() {}
const Clip& ClipOf(ClipId) {
    static const Clip clip{72,13,56,0,0,0,0,0,10,0};
    return clip;
}
Pose Sample(ClipId, u32) { Pose p{}; p.deckUp.y = 1; return p; }
Pose Blend(const Pose&, const Pose& b, f32) { return b; }
Pose Mirrored(const Pose& a) { return a; }
Pose Turned(const Pose& a, f32) { return a; }
const u16* NameOf(ClipId) { static const u16 name[] = {'T',0}; return name; }
const Rules& ScoreRules() {
    static Rules rules{};
    rules.repeatFactor[0] = 1;
    return rules;
}
#undef HOOK
#define HOOK(addr, result, name, args) result name args
#define Sqrt(v) std::sqrt(v)
#include "../src/kart.cpp"

static void speed(u32 input, bool assist) {
    At(state, 4) = input;
    VehicleSpeed(linkData);
    assert(observed == (input | (assist ? 1u : 0u)));
    assert(At(state, 4) == (input | 0x100));
    assert(g_coastFactor == 0.98f);
    At(state, 4) = 0;
}

int main() {
    loadPatterns();
    At<u8*>(linkData,0) = parts;
    At<u8*>(parts,0) = driver;
    At<u8*>(parts,4) = state;
    At<u8*>(parts,8) = body;
    At<u8*>(body,0x90) = body;
    At<u8*>(body,4) = physics;
    At<u8*>(parts,0x2c) = damage;
    At<s32>(damage,0x1c) = -1;
    At(race,0x28) = 2;
    Rider& r = g_riders[0];
    for (int dir = -1; dir <= 1; dir += 2) {
        for (int turns = 0; turns <= 1; ++turns) {
            r = {};
            r.skating = true;
            r.kart = linkData;
            r.move = Move::Trick;
            r.clip = r.flip = kFlick;
            r.frame = 48;
            r.spin = turns * kPi;
            pad = {};
            pad.substickY = dir * 47;
            for (int i = 0; i < 8; ++i) {
                At(state,0x1c) = i < 7 ? 35 + i : 0;
                UpdateRider(r,0,linkData);
                speed(0,false);
            }
            assert(r.mirrored == (turns == 1));
            assert(r.score.points == 10 + 180 * turns);
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual && r.clip == (dir > 0 ? kNoseManual : kManual));
            speed(0,true);
            speed(1,false);
            speed(2,false);
            speed(0x10,false);
            r.damaged = true; speed(0,false); r.damaged = false;
            r.slipPending = true; speed(0,false); r.slipPending = false;
            r.skating = false; speed(0,false); r.skating = true;
            At(race,0x28) = 1; speed(0,false); At(race,0x28) = 2;
            At(state,0x1c) = 1; speed(0,false); At(state,0x1c) = 0;
            for (int i = 0; i < 30; ++i) UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual);
            pad.substickY = dir * 95;
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual);
            pad.substickY = 0;
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual);
            pad.substickY = -dir * 95;
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Trick);
            speed(0,false);
        }
    }
    for (int dir = -1; dir <= 1; dir += 2) {
        r = {};
        r.clip = r.flip = kFlick;
        pad = {};
        pad.stickX = dir * 70;
        r.frame = 13;
        r.InTheAir(&pad,0,0,0);
        assert(r.spin == 0);
        pad.stickX = dir * 71;
        for (r.frame = 13; r.frame < 56; ++r.frame) {
            r.InTheAir(&pad,0,0,0);
            if (r.frame == 17) assert(Abs(r.spin - dir * kPi * 5 / 36) < 0.0001f);
        }
        assert(r.spin == dir * kPi);
    }
    puts("Manual and nose manual chains, spins, gas and brake checks passed");
}
