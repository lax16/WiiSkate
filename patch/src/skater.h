#pragma once
#include "score.h"

#ifdef WIISKATE_LOG
#include "game.h"
#define LOG(...) OSReport("[skate] " __VA_ARGS__)
#else
#define LOG(...) static_cast<void>(0)
#endif

constexpr u32 kMaxPlayers = 4;

// A local player on a skateboard. The game drives the kart; this adds pose, tricks and hops.
struct Skater {
    void* kart;       // Kart::Link; null = not in this race
    bool skating;     // otherwise a normal kart
    Pose pose;        // of this frame
    V3 right, up, forward, position; // the kart, after its collisions
    bool standing;    // on the grid
    f32 tilted;       // 0-1: the wheels stay on the road although the board tilts (manuals)
    f32 leaning;      // 0-1: the deck leans on its trucks, the wheels stay flat (drifts)
    Score score;
};
Skater& SkaterOf(u32 player);

// Single and multiplayer Grand Prix, VS and battle; not Time Trials, missions or online.
bool ModeHasSkateboards(const u8* scenario);
// Standard Kart S / M / L in one of them; in battle only if the player picked the skateboard.
bool WantsSkateboard(u32 player);
// tutorial.cpp: any local player, once the race's data is there.
bool SomeoneSkates();
// The trick list on the pause screen.
void InstallTutorial();

// settings.cpp: chosen per licence, on the licence settings page.
struct Settings {
    bool bloom, speedometer, inputDisplay, instantMenus;
};
const Settings& CurrentSettings();
// The settings' button on that page.
void InstallSettings();

// display.cpp: speedometer and input display, drawn with this control of the race's HUD.
void SetRaceDisplay(u32 slot, u8* control);
void ForgetRaceDisplay();
void DrawRaceDisplay(const u8* control);

// models.cpp: the race's models are gone or new.
void ForgetModels();
// The board's wheels on the road, game units from the kart's origin; false until it was drawn.
struct BoardWheels {
    f32 halfTrack;   // sideways, to the middle of a wheel
    f32 rear, front; // forward
    f32 tail;        // forward: the rear end of the deck
    f32 height;      // of the deck's top above the road
};
bool BoardWheelsOf(u32 player, BoardWheels& out);

// menu.cpp: the skateboard in the vehicle menu. False: not one of its models.
struct ScnMdl;
bool PlaceMenuModel(ScnMdl* mdl);

// hud.cpp: the race's HUD is gone.
void ForgetHud();

// pad.cpp: the player's GameCube or Classic Controller as the game read it last (of the latter only
// the sticks, A and R); null when they have neither.
struct PADStatus;
const PADStatus* PadOf(u32 player);
