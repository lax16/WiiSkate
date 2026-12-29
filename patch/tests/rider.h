#pragma once
// The actual rider update with stand-ins for the game and the clips.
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
static u32 moved; // the flags the game moved the kart with
static void MovementUpdate_original(void*) { moved = At(state, 4); }
static void KartPass1_original(void*) {}
static void* DynamicsCt_original(void*, u32, u32, u32) { return nullptr; }
static void* ManagerDt_original(void*, s32) { return nullptr; }
void KartLink_SetDamageType(void*, s32) {}
void* KartLink_GetTrick(void*) { return nullptr; }
const PADStatus* PadOf(u32) { return &pad; }
bool ClipsValid() { return true; }
void ForgetModels() {}
void ForgetHud() {}
const Clip& ClipOf(ClipId id) { // the numbers of the recorded clips
    static const Clip trick{72,13,56,0,0,0,0,0,10,0}, grab{228,13,212,0,0,80,140,186,80,0},
        christ{228,13,212,0,0,76,154,166,110,0}, balance{100,0,0,0,0,0,0,0,0,0};
    return id == kChristAir ? christ : id >= kMethod && id <= kCoffin ? grab
         : id == kManual || id == kNoseManual ? balance : trick;
}
Pose Sample(ClipId, u32) { Pose p{}; p.deckUp.y = 1; return p; }
Pose Blend(const Pose&, const Pose& b, f32) { return b; }
Pose Mirrored(const Pose& a) { return a; }
Pose Turned(const Pose& a, f32) { return a; }
const u16* NameOf(ClipId) { static const u16 name[] = {'T',0}; return name; }
const Rules& ScoreRules() {
    static Rules rules{};
    for (f32& f : rules.repeatFactor) f = 1; // repeated tricks count in full
    return rules;
}
#undef HOOK
#define HOOK(addr, result, name, args) result name args
#include "../src/kart.cpp"

static void SetUp() {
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
}
