// The speedometer and the input display in the race's HUD, for all vehicles.
#include "draw.h"
#include "game.h"
#include "mdl.h"
#include "overlay.h"
#include "skater.h"

extern "C" {
u32 SCGetAspectRatio(); // 1 = 16:9
s8 CtrlRaceBase_GetPlayerId(const u8* self);
extern u8* g_kartManager; // Kart::Manager*: karts +0x20
}

namespace {

u8* g_controls[kMaxPlayers];

using draw::Colour;
constexpr Colour kWhite{255, 255, 255, 255}, kBack{10, 14, 26, 150}, kGate{150, 160, 185, 255};
constexpr Colour kIdle{88, 95, 116, 235}, kGold{255, 210, 40, 255}, kGrey{225, 228, 235, 255};

// Input::ControllerHolder, the race's input: buttons +0x2C, stick +0x30, D-pad +0x3A.
enum : u16 { kAccelerate = 1, kBrake = 2, kItem = 4, kDrift = 8 };

void Speed(u32 player, f32 x, f32 y, f32 size) {
    const u8* kart = At<u8**>(g_kartManager, 0x20)[player];
    const u8* movement = kart ? At<u8*>(At<u8*>(kart, 0), 0x28) : nullptr;
    if (!movement) {
        return;
    }
    const f32 speed = Clamp(At<f32>(movement, 0x20), -999.0f, 999.0f);
    const bool back = speed < 0;
    u32 value = static_cast<u32>((back ? -speed : speed) + 0.5f);
    char digits[5];
    char* p = digits + 4;
    *p = 0;
    do {
        *--p = static_cast<char>('0' + value % 10);
    } while (value /= 10);
    if (back && !Same(p, "0")) {
        *--p = '-';
    }
    // The number ends at x, so that it does not move about.
    draw::Text(p, x - draw::Width(p, 24 * size), y, 24 * size, kWhite);
    draw::Text("km/h", x + 6 * size, y, 11 * size, kGold);
}

void Stick(f32 x, f32 y, f32 radius, f32 dx, f32 dy, Colour c) {
    draw::Disc(x, y, radius, kBack);
    draw::Ring(x, y, radius, 2, kGate);
    const f32 travel = 0.62f * radius;
    draw::Disc(x + travel * dx, y + travel * dy, 0.42f * radius, c);
}

void Button(const char* name, f32 x, f32 y, f32 radius, bool down, Colour c) {
    draw::Disc(x, y, radius, down ? c : kIdle);
    const f32 height = 1.05f * radius;
    draw::Text(name, x - 0.5f * draw::Width(name, height), y - 0.5f * height, height, down ? kWhite : kGrey);
}

void Inputs(u32 player, f32 x, f32 y, f32 size) {
    const u8* racer = At<u8**>(g_raceManager, 0x0C)[player];
    const u8* holder = racer ? At<u8*>(racer, 0x48) : nullptr;
    if (!holder) {
        return;
    }
    const u16 buttons = At<u16>(holder, 0x2C);
    const f32 mirror = g_input[0x4155] ? -1.0f : 1.0f; // the game has turned it around
    const f32 radius = 20 * size;
    Stick(x, y, radius, mirror * Clamp(At<f32>(holder, 0x30), -1.0f, 1.0f), Clamp(At<f32>(holder, 0x34), -1.0f, 1.0f), kGrey);
    // The trick stick of a skater; on karts the D-pad does the tricks.
    const f32 second = x + 50 * size;
    const PADStatus* pad = player < kMaxPlayers && SkaterOf(player).skating ? PadOf(player) : nullptr;
    if (pad) {
        Stick(second, y, radius, Clamp(static_cast<f32>(pad->substickX) / 95, -1.0f, 1.0f),
              Clamp(static_cast<f32>(pad->substickY) / 95, -1.0f, 1.0f), kGold);
    } else {
        const u8 trick = At<u8>(holder, 0x3A); // 1 up, 2 down, 3 left, 4 right
        static constexpr s8 kAt[4][2] = {{0, 1}, {0, -1}, {-1, 0}, {1, 0}};
        const f32 half = 5.5f * size;
        for (u32 i = 0; i < 4; ++i) {
            const u32 shown = mirror < 0 && i >= 2 ? 5 - i : i;
            const f32 cx = second + 2 * half * kAt[shown][0], cy = y + 2 * half * kAt[shown][1];
            draw::Box(cx - half, cy - half, cx + half, cy + half, trick == i + 1 ? kGold : kIdle);
        }
        draw::Box(second - half, y - half, second + half, y + half, kIdle);
    }
    const f32 row = y - 34 * size, r = 9.5f * size;
    Button("A", x - 10 * size, row, r, buttons & kAccelerate, {30, 160, 90, 255});
    Button("B", x + 13 * size, row, r, buttons & kBrake, {200, 40, 50, 255});
    Button("L", x + 36 * size, row, r, buttons & kItem, {60, 120, 220, 255});
    Button("R", x + 59 * size, row, r, buttons & kDrift, {60, 120, 220, 255});
}

} // namespace

void SetRaceDisplay(u32 slot, u8* control) {
    if (slot < kMaxPlayers) {
        g_controls[slot] = control;
    }
}
void ForgetRaceDisplay() {
    for (u8*& c : g_controls) {
        c = nullptr;
    }
}

void DrawRaceDisplay(const u8* control) {
    u32 slot = 0;
    while (slot < kMaxPlayers && g_controls[slot] != control) {
        ++slot;
    }
    const Settings& settings = CurrentSettings();
    if (slot == kMaxPlayers || !(settings.speedometer || settings.inputDisplay) || !g_racedata || !g_raceManager || !g_kartManager) {
        return;
    }
    const u8* section = At<u8*>(g_sectionManager, 0);
    if (!section || section[0x38B]) { // paused: the game's displays are away
        return;
    }
    const s32 player = CtrlRaceBase_GetPlayerId(control);
    if (player < 0 || player >= 12 || !BeginScreen()) {
        return;
    }
    // The part of the screen that belongs to this player.
    const u32 screens = g_racedata[0x20 + 0x5];
    f32 half = SCGetAspectRatio() == 1 ? 416.0f : 304.0f, bottom = -228, x = 0, size = 1;
    if (screens > 1) {
        size = 0.75f;
        bottom = slot < (screens == 2 ? 1u : 2u) ? 0.0f : -228.0f;
        if (screens > 2) {
            half /= 2;
            x = slot % 2 ? half : -half;
        }
    }
    // It slides in and out with the control (UIControl: moved by +0x34, +0x38).
    x += At<f32>(control, 0x34);
    bottom += At<f32>(control, 0x38);
    if (settings.speedometer) {
        // Above the inputs, or in their place.
        Speed(static_cast<u32>(player), x - half + 86 * size, bottom + (settings.inputDisplay ? 206 : 126) * size, size);
    }
    if (settings.inputDisplay) {
        Inputs(static_cast<u32>(player), x - half + 48 * size, bottom + 172 * size, size);
    }
    draw::End();
}
