// The controllers with two sticks. The game reads all GameCube controllers with PADRead once a frame;
// its own copy goes through clamping, so the C-stick is taken here. A Classic Controller is read
// from where the game keeps it and translated: the rest of the patch only knows PADStatus.
#include "game.h"
#include "gamecube.h"
#include "hook.h"
#include "math.h"
#include "mdl.h"
#include "skater.h"

namespace {

PADStatus g_pads[4];
PADStatus g_classicPads[4]; // Classic Controllers, translated

// Input::Manager has four WiiControllers (one per Wii Remote), then four GCNControllers.
constexpr u32 kWiiControllers = 0x1720, kWiiController = 0x920;
constexpr u32 kGcnControllers = 0x3BA0, kGcnController = 0xB0;
static_assert(kWiiControllers + 4 * kWiiController == kGcnControllers);

struct Bound {
    s32 index;    // -1 = none
    bool remote;  // a Wii Remote, with or without something plugged in
};

// The controller bound to a local player: Racedata's controller channel -> holder; the holder
// points to one of the controllers above (or to another kind).
Bound ControllerOf(u32 player) {
    if (!g_racedata || !g_input) {
        return {-1, false};
    }
    const u32 channel = g_racedata[0x28 + player * 0xF0 + 0x6];
    if (channel > 3) {
        return {-1, false};
    }
    constexpr u32 kHolder = 236;
    const u32 manager = reinterpret_cast<u32>(g_input);
    const u32* holder = reinterpret_cast<const u32*>(g_input + 4 + channel * kHolder);
    for (u32 i = 0; i < kHolder / 4; ++i) {
        const u32 gcn = holder[i] - (manager + kGcnControllers), wii = holder[i] - (manager + kWiiControllers);
        if (gcn < 4 * kGcnController && gcn % kGcnController == 0) {
            return {static_cast<s32>(gcn / kGcnController), false};
        }
        if (wii < 4 * kWiiController && wii % kWiiController == 0) {
            return {static_cast<s32>(wii / kWiiController), true};
        }
    }
    return {-1, false};
}

// WiiController: connected +0x50, channel +0x8D4, kind +0x8D8 (0 = Wii Remote, 1 = Nunchuk,
// 2 = Classic Controller). The sticks come from the driver, as for the game's own buttons: in the
// KPADStatus at +0x90 they are already at the end two thirds of the way, too early for manuals.
const PADStatus* ClassicPad(u32 index) {
    const u8* controller = g_input + kWiiControllers + index * kWiiController;
    if (!At<u8>(controller, 0x50) || At<s32>(controller, 0x8D8) != 2) {
        return nullptr;
    }
    PADStatus& pad = g_classicPads[index];
    WPADCLStatus status;
    KPADGetUnifiedWpadStatus(At<s32>(controller, 0x8D4), &status, 1);
    if (status.err != 0 || status.dev != 2 || status.format < 6 || status.format > 8) {
        return &pad; // a report got lost: as in the last frame
    }
    // All the way over: 360 of 512 here (the game's own clamping ends at 308), 95 on a GameCube stick.
    const auto stick = [](s16 value) {
        return static_cast<s8>(Clamp(static_cast<f32>(value) * (95.0f / 360.0f), -127.0f, 127.0f));
    };
    pad = {};
    pad.stickX = stick(status.leftX);
    pad.stickY = stick(status.leftY);
    pad.substickX = stick(status.rightX);
    pad.substickY = stick(status.rightY);
    if (status.buttons & CLASSIC_BUTTON_A) {
        pad.button |= PAD_BUTTON_A;
    }
    // The game drifts with either, and takes the analog trigger from 150 on.
    if ((status.buttons & CLASSIC_TRIGGER_R) || status.triggerR >= 150) {
        pad.button |= PAD_TRIGGER_R;
    }
    // L/ZL: the other grab hand.
    if ((status.buttons & (CLASSIC_TRIGGER_L | CLASSIC_TRIGGER_ZL)) || status.triggerL >= 150) {
        pad.button |= PAD_TRIGGER_L;
    }
    // B alone is the right trigger; together with a trigger it is Skate's B, as Y always is.
    if (status.buttons & CLASSIC_BUTTON_B) {
        pad.button |= pad.button & (PAD_TRIGGER_L | PAD_TRIGGER_R) ? PAD_BUTTON_B : PAD_TRIGGER_R;
    }
    // The face buttons Skate uses for Coffin and Christ Air.
    if (status.buttons & CLASSIC_BUTTON_X) {
        pad.button |= PAD_BUTTON_X;
    }
    if (status.buttons & CLASSIC_BUTTON_Y) {
        pad.button |= PAD_BUTTON_B;
    }
    pad.triggerL = status.triggerL;
    pad.triggerR = status.triggerR;
    return &pad;
}

} // namespace

const PADStatus* PadOf(u32 player) {
    const Bound bound = ControllerOf(player);
    if (bound.index < 0) {
        return nullptr;
    }
    if (bound.remote) {
        return ClassicPad(static_cast<u32>(bound.index));
    }
    return g_pads[bound.index].err == 0 ? &g_pads[bound.index] : nullptr;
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

#if defined(WIISKATE_COURSE) || defined(WIISKATE_VEHICLE) || defined(WIISKATE_CHARACTER) || defined(WIISKATE_CPU)
// Test aids: every race goes to this course, with this vehicle and character (of its weight class) for the
// first player, driven by the CPU. Racedata::InitRace (menu scenario -> race scenario)
HOOK(0x805302C4, void, InitRace, (u8* racedata)) {
    [[maybe_unused]] u8* menu = racedata + 0xC10;
#ifdef WIISKATE_COURSE
    At<u32>(menu, 0xB48) = WIISKATE_COURSE;
#endif
#ifdef WIISKATE_VEHICLE
    At<u32>(menu, 0x8 + 0x8) = WIISKATE_VEHICLE;
#endif
#ifdef WIISKATE_CHARACTER
    At<u32>(menu, 0x8 + 0xC) = WIISKATE_CHARACTER;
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
        NormalizeGameCube(g_pads[i]);
    }
    // X with both triggers is the Coffin: the game must not look back meanwhile.
    for (u32 player = 0; player < kMaxPlayers; ++player) {
        const Bound bound = SkaterOf(player).skating ? ControllerOf(player) : Bound{-1, false};
        constexpr u16 kBoth = PAD_TRIGGER_L | PAD_TRIGGER_R;
        if (bound.index >= 0 && !bound.remote && (g_pads[bound.index].button & kBoth) == kBoth) {
            pads[bound.index].button &= ~PAD_BUTTON_X;
        }
    }
    return result;
}
