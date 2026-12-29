// Native 32-bit test. Replace the Wii driver and hook assembly only.
#include "../src/hook.h"
#include "../src/game.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static WPADCLStatus reports[4];
static PADStatus ports[4];
alignas(4) static u8 manager[0x4200], race[0x400];
u8* g_input = manager;
u8* g_racedata = race;
void KPADGetUnifiedWpadStatus(s32 channel, WPADCLStatus* out, u32 count) {
    assert(channel >= 0 && channel < 4 && count == 1);
    *out = reports[channel];
}
static u32 ReadPads_original(PADStatus*) { return 123; }
#undef HOOK
#define HOOK(addr, result, name, args) result name args
#include "../src/pad.cpp"
static Skater skaters[4];
Skater& SkaterOf(u32 player) { return skaters[player]; }
#include "patterns.h"

static void bindPlayer(u32 player, bool classic, u32 port) {
    const u32 channel = (player + 1) % 4;
    race[0x2e + player * 0xf0] = channel;
    u8* controller = manager + (classic ? 0x1720 + 0x920 * port : 0x3ba0 + 0xb0 * port);
    At<u32>(manager, 4 + 236 * channel + 8) = reinterpret_cast<u32>(controller);
    if (classic) {
        controller[0x50] = 1;
        At<s32>(controller, 0x8d4) = port;
        At<s32>(controller, 0x8d8) = 2;
        reports[port].dev = 2;
        reports[port].format = 6 + port % 3;
    }
}

static void testPair(u32 port, int quantum) {
    bindPlayer(0, false, port);
    bindPlayer(1, true, port);
    auto& gc = ports[port];
    auto& cc = reports[port];
    gc = {};
    cc.buttons = CLASSIC_BUTTON_A | CLASSIC_BUTTON_B;
    gc.button = PAD_BUTTON_A;
    gc.triggerR = cc.triggerR = 149;
    assert(ReadPads(ports) == 123);
    assert(PadOf(0)->button == PAD_BUTTON_A);
    assert(PadOf(1)->button == (PAD_BUTTON_A | PAD_TRIGGER_R));
    cc.buttons = 0;
    assert(PadOf(1)->button == 0);
    gc.triggerR = cc.triggerR = 150;
    ReadPads(ports);
    assert((PadOf(0)->button & PadOf(1)->button & PAD_TRIGGER_R) != 0);
    gc.triggerR = cc.triggerR = 0;
    gc.button = PAD_TRIGGER_R;
    cc.buttons = CLASSIC_TRIGGER_R;
    gc.substickY = -40;
    cc.rightY = 180;
    ReadPads(ports);
    assert((PadOf(0)->button & PadOf(1)->button & PAD_TRIGGER_R) != 0);
    assert(gc.substickY == -40 && PadOf(0)->substickY == -47 && PadOf(1)->substickY == 47);
    cc.err = -1;
    cc.rightY = -180;
    assert(PadOf(1)->substickY == 47);
    cc.err = 0;
    assert(PadOf(1)->substickY == -47);
    manager[0x1720 + 0x920 * port + 0x50] = 0;
    assert(!PadOf(1) && PadOf(0));
    manager[0x1720 + 0x920 * port + 0x50] = 1;
    gc.err = -1;
    ReadPads(ports);
    assert(!PadOf(0) && PadOf(1));
    gc.err = 0;
    gc.button = cc.buttons = 0;
    for (u32 i = 0; i < total; ++i) {
        Flick flick[2]{};
        int result[2] = {-1,-1};
        const Pattern& pat = patterns[i];
        for (u32 j = 0; j < pat.count; ++j) {
            float x = pat.points[j][0], y = -pat.points[j][1];
            gc.substickX = std::round(80*x);
            gc.substickY = std::round(80*y);
            cc.rightX = quantum * std::round(360*x / quantum);
            cc.rightY = quantum * std::round(360*y / quantum);
            ReadPads(ports);
            for (int k = 0; k < 2; ++k) {
                auto p = PadOf(k);
                float a = p->substickX / 95.f, b = p->substickY / 95.f;
                float length = Max(1, std::sqrt(a*a + b*b));
                int id = flick[k].Update(a / length, b / length);
                if (id >= 0) result[k] = id;
            }
        }
        for (int k = 0; k < 2; ++k) {
            if (result[k] != int(pat.trick)) {
                fprintf(stderr, "pattern %u controller %d expected %u got %d\n", i, k, pat.trick, result[k]);
                std::abort();
            }
        }
    }
    printf("Port %u, Classic step %d: both controllers matched all %u patterns\n", port, quantum, total);
}

int main() {
    loadPatterns();
    for (u32 i = 0; i < 4; ++i) {
        testPair(i, 1);
        testPair(i, 32);
    }
    // The game does not see the Coffin's X, the patch does; a normal kart keeps it.
    for (int skating = 0; skating < 2; ++skating) {
        bindPlayer(0, false, 2);
        skaters[0].skating = skating;
        ports[2] = {};
        ports[2].button = PAD_BUTTON_X | PAD_TRIGGER_L | PAD_TRIGGER_R;
        ReadPads(ports);
        assert(!(ports[2].button & PAD_BUTTON_X) == skating && (PadOf(0)->button & PAD_BUTTON_X));
        ports[2].button = PAD_BUTTON_X | PAD_TRIGGER_L;
        ReadPads(ports);
        assert(ports[2].button & PAD_BUTTON_X);
        skaters[0].skating = false;
        ports[2] = {};
    }
    for (int swap = 0; swap < 2; ++swap) {
        for (int i = 0; i < 4; ++i) bindPlayer(i, (i % 2) != swap, i / 2);
        for (int frame = 0; frame < 43; ++frame) {
            for (int i = 0; i < 4; ++i) {
                const int dir = (i == 0 || i == 3) ? -1 : 1;
                const int stick = frame < (i < 2 ? 5 : 43) ? dir : 0;
                if ((i % 2) != swap) reports[i/2].leftX = stick * 180;
                else ports[i/2].stickX = stick * 48;
            }
            ReadPads(ports);
            for (int i = 0; i < 4; ++i) {
                int value = ((i % 2) != swap) ? 47 : 48;
                if (i == 0 || i == 3) value = -value;
                assert(PadOf(i)->stickX == (frame < (i < 2 ? 5 : 43) ? value : 0));
            }
        }
    }
    puts("Four simultaneous players: both controller orders passed");
}
