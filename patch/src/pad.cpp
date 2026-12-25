// The game reads all GameCube controllers with PADRead once a frame. Its own copy goes through
// clamping, so the C-stick is taken here.
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"

namespace {

PADStatus g_pads[4];

// Port of the controller bound to a local player: Racedata's controller channel -> holder; the
// holder points to one of the four GCNControllers (or to another kind of controller).
s32 PortOf(u32 player) {
    if (!g_racedata || !g_input) {
        return -1;
    }
    const u32 channel = g_racedata[0x28 + player * 0xF0 + 0x6];
    if (channel > 3) {
        return -1;
    }
    constexpr u32 kHolder = 236, kController = 176;
    const u32 controllers = reinterpret_cast<u32>(g_input) + 0x3BA0;
    const u32* holder = reinterpret_cast<const u32*>(g_input + 4 + channel * kHolder);
    for (u32 i = 0; i < kHolder / 4; ++i) {
        const u32 offset = holder[i] - controllers;
        if (offset < 4 * kController && offset % kController == 0) {
            return static_cast<s32>(offset / kController);
        }
    }
    return -1;
}

} // namespace

const PADStatus* PadOf(u32 player) {
    const s32 port = PortOf(player);
    return port >= 0 && g_pads[port].err == 0 ? &g_pads[port] : nullptr;
}

#ifdef WIISKATE_SCRIPT
// Test aid: a scripted controller. Steps separated by ';', scripts for further ports by '|'. A step
// is `<frames> [tokens]`, `* [tokens]` (forever), `menu` (tap A until a race loads) or `race [tokens]`
// (until it starts); -DWIISKATE_COURSE=<id> picks the course; tokens:
// A B X Y Z L R START UP DOWN LEFT RIGHT, stick=x,y, cstick=x,y. `loop` returns to the last `mark`.
namespace {

constexpr char kScript[] = WIISKATE_SCRIPT;

struct Player {
    const char* at;
    const char* mark;
    s32 left; // frames of this step; -1 forever, -2 until the race starts, -3 menu
    PADStatus pad;
};
Player g_players[4];

bool Token(const char*& p, const char* word) {
    const char* q = p;
    while (*word) {
        if (*q++ != *word++) {
            return false;
        }
    }
    p = q;
    return true;
}
s32 Number(const char*& p) {
    const bool minus = *p == '-';
    p += minus;
    s32 n = 0;
    while (*p >= '0' && *p <= '9') {
        n = n * 10 + *p++ - '0';
    }
    return minus ? -n : n;
}

void NextStep(Player& s) {
    const char*& p = s.at;
    for (int guard = 0; guard < 8; ++guard) {
        while (*p == ' ' || *p == ';') ++p;
        if (Token(p, "mark")) {
            s.mark = p;
        } else if (Token(p, "loop")) {
            p = s.mark;
        } else {
            break;
        }
    }
    s.pad = {};
    if (!*p || *p == '|') {
        s.left = -1;
        return;
    }
    s.left = Token(p, "*") ? -1 : Token(p, "race") ? -2 : Token(p, "menu") ? -3 : Number(p);
    while (*p && *p != ';' && *p != '|') {
        static const struct { const char* name; u16 bit; } kButtons[] = {
            {"START", PAD_BUTTON_START}, {"UP", PAD_BUTTON_UP}, {"DOWN", PAD_BUTTON_DOWN}, {"LEFT", PAD_BUTTON_LEFT},
            {"RIGHT", PAD_BUTTON_RIGHT}, {"A", PAD_BUTTON_A}, {"B", PAD_BUTTON_B}, {"X", PAD_BUTTON_X},
            {"Y", PAD_BUTTON_Y}, {"Z", PAD_TRIGGER_Z}, {"L", PAD_TRIGGER_L}, {"R", PAD_TRIGGER_R}};
        bool known = false;
        const bool c = Token(p, "cstick=");
        if (c || Token(p, "stick=")) {
            const s8 x = static_cast<s8>(Number(p));
            ++p;
            const s8 y = static_cast<s8>(Number(p));
            (c ? s.pad.substickX : s.pad.stickX) = x;
            (c ? s.pad.substickY : s.pad.stickY) = y;
            continue;
        }
        for (const auto& b : kButtons) {
            if (Token(p, b.name)) {
                s.pad.button |= b.bit;
                known = true;
                break;
            }
        }
        p += !known;
    }
    if (s.pad.button & PAD_TRIGGER_R) s.pad.triggerR = 200;
    if (s.pad.button & PAD_TRIGGER_L) s.pad.triggerL = 200;
}

void ApplyScript(PADStatus* pads) {
    static bool started = false;
    if (!started) {
        started = true;
        int n = 0;
        g_players[n++].at = kScript;
        for (const char* p = kScript; *p; ++p) {
            if (*p == '|' && n < 4) {
                g_players[n++].at = p + 1;
            }
        }
        for (Player& s : g_players) {
            s.mark = s.at;
        }
    }
    static u32 frame = 0;
    const bool racing = g_raceManager && *reinterpret_cast<s32*>(g_raceManager + 0x28) >= 2;
    for (int i = 0; i < 4; ++i) {
        Player& s = g_players[i];
        if (!s.at) {
            continue;
        }
        if (s.left == 0 || (s.left == -2 && racing) || (s.left == -3 && g_raceManager)) {
            NextStep(s);
        }
        s.left -= s.left > 0;
        if (s.left == -3) {
            s.pad.button = ++frame % 60 < 5 ? PAD_BUTTON_A : 0;
        }
        pads[i] = s.pad;
    }
}

} // namespace
#endif

#if defined(WIISKATE_COURSE) || defined(WIISKATE_VEHICLE) || defined(WIISKATE_CPU)
// Test aids: every race goes to this course, with this vehicle for the first player, driven by the
// CPU. Racedata::InitRace (menu scenario -> race scenario)
HOOK(0x805302C4, void, InitRace, (u8* racedata)) {
    [[maybe_unused]] u8* menu = racedata + 0xC10;
#ifdef WIISKATE_COURSE
    At<u32>(menu, 0xB48) = WIISKATE_COURSE;
#endif
#ifdef WIISKATE_VEHICLE
    At<u32>(menu, 0x8 + 0x8) = WIISKATE_VEHICLE;
#endif
    InitRace_original(racedata);
#ifdef WIISKATE_COURSE
    At<u32>(racedata, 0x20 + 0xB48) = WIISKATE_COURSE;
#endif
#ifdef WIISKATE_CPU
    At<u32>(racedata, 0x20 + 0x8 + 0x10) = 1;
#endif
}
#endif

HOOK(0x801AF44C, u32, ReadPads, (PADStatus* pads)) {
    const u32 result = ReadPads_original(pads);
#ifdef WIISKATE_SCRIPT
    if (g_input && reinterpret_cast<u8*>(pads) == g_input + 0x4120) {
        ApplyScript(pads);
    }
#endif
    for (int i = 0; i < 4; ++i) {
        g_pads[i] = pads[i];
    }
    return result;
}
