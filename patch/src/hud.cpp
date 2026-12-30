// The trick's name and points in the race HUD: a port of the PC version's hud_text.cpp, which
// documents the controls. Two controls from the game's own files are added as children of the race
// time (splitscreen: the lap counter, in battle the points), so they slide, draw and disappear with it.
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"

extern "C" {
void* OperatorNew(u32 size);
u32 SCGetAspectRatio(); // 1 = 16:9
void UIControl_InitControlGroup(u8* self, u32 count);
void UIControl_AddControl(u8* self, u32 index, u8* child);
void LayoutUIControl_ct(u8* self);
void LayoutUIControl_SetTextBoxMessage(u8* self, const char* pane, u32 message, const void* info);
void LayoutUIControl_SetPaneVisibility(u8* self, const char* pane, bool visible);
void ControlLoader_Load(void* self, const char* folder, const char* control, const char* variant, const void* animations);
u8* Layout_FindPane(void* layout, const char* name);
}

namespace {

constexpr u32 kMessageMiiName = 9501; // Common.bmg: nothing but a Mii's name, which is our text
constexpr f32 kSize = 0.5f;           // 1 = the game's own score display
constexpr f32 kHeight = -150.0f;      // layout units from the middle of the screen, y up
constexpr f32 kTrickScale = 1.6f;     // live_message's font is about half as large as score's
constexpr char kTextBox[] = "TextBox_00", kPicture[] = "lap_text";

struct Line {
    u8* control;
    u8 info[0x100]; // MessageInfo: Mii pointers from +0x48
    u8 mii[0x100];  // +0x68 name (UTF-16), +0xA4 valid, +0xA5 use another name
    bool label;     // the SCORE picture is shown
    void Text(const u16* text) {
        u16* name = &At<u16>(mii, 0x68);
        bool same = true;
        for (u32 i = 0; i < 29; ++i) {
            same = same && name[i] == text[i];
            name[i] = text[i];
            if (!text[i]) {
                break;
            }
        }
        name[29] = 0;
        if (!same) {
            LayoutUIControl_SetTextBoxMessage(control, kTextBox, kMessageMiiName, info);
        }
    }
};
struct Hud {
    u8* parent;
    Line lines[2]; // trick, points
};
Hud g_huds[kMaxPlayers];

u32 Screens() { return g_racedata ? g_racedata[0x20 + 0x5] : 1; }

void* New(u32 size) {
    u32* p = static_cast<u32*>(OperatorNew(size));
    for (u32 i = 0; p && i < size / 4; ++i) {
        p[i] = 0;
    }
    return p;
}

void Build(u8* parent, u32 slot) {
    if (slot >= kMaxPlayers || !WantsSkateboard(slot) || At(parent, 0x78) != 0) {
        return;
    }
    Hud& hud = g_huds[slot];
    hud = {};
    static const char* const kNames[2][2] = {{"LiveMessage", "LiveMessage"}, {"score", "Common"}};
    u8* controls[2];
    void* loaders[2];
    for (int i = 0; i < 2; ++i) {
        controls[i] = static_cast<u8*>(New(0x400));
        loaders[i] = New(0x80);
        if (!controls[i] || !loaders[i]) {
            LOG("no memory for the trick display\n");
            return;
        }
    }
    // The part of the screen that belongs to this player.
    const u32 screens = Screens();
    const f32 width = SCGetAspectRatio() == 1 ? 832.0f : 608.0f;
    f32 x = 0, y = 0, part = 1, size = kSize;
    if (screens > 1) {
        part = 0.5f;
        y = slot < (screens == 2 ? 1u : 2u) ? 114.0f : -114.0f;
        if (screens > 2) {
            x = slot % 2 ? width / 4 : -width / 4;
            size *= 0.75f;
        }
    }
    const f32 feed = size;
    y += kHeight * part;
    // The children also get the parent's scale: the points' is larger than the lap counter's.
    if (screens > 1 && At(g_racedata, 0x20 + 0xB50) == 3) {
        constexpr f32 kLapScale = 0.7f;
        size *= kLapScale / Max(At<f32>(parent, 0x10), 0.1f);
    }

    UIControl_InitControlGroup(parent, 2);
    for (u32 i = 0; i < 2; ++i) {
        Line& line = hud.lines[i];
        u8* c = line.control = controls[i];
        LayoutUIControl_ct(c);
        UIControl_AddControl(parent, i, c);
        At<u8*>(loaders[i], 0) = c;
        ControlLoader_Load(loaders[i], "game_image", kNames[i][0], kNames[i][1], nullptr);
        At<u8*>(line.info, 0x48) = line.mii;
        line.mii[0xA4] = 1;
        line.label = true;
        // nw4r::lyt::Pane: +0x2C position, +0x44 scale, +0x4C width, +0xBA origin; +0x100 place of
        // the text in the box (4 = centre, 3 = left).
        if (u8* box = Layout_FindPane(c + 0xA8, kTextBox)) {
            const bool trick = i == 0;
            At<f32>(box, 0x2C) = trick ? 0.0f : -16.0f;
            At<f32>(box, 0x30) = trick ? 4.0f : 0.0f;
            At<f32>(box, 0x4C) = trick ? 700.0f / kTrickScale : 320.0f;
            box[0xBA] = box[0x100] = trick ? 4 : 3;
            if (trick) {
                At<f32>(box, 0x44) = At<f32>(box, 0x48) = kTrickScale;
            }
        }
        At<f32>(c, 0x04) = At<f32>(c, 0x1C) = x;
        At<f32>(c, 0x08) = At<f32>(c, 0x20) = y - 46.0f * feed * static_cast<f32>(i);
        static constexpr u32 kScales[] = {0x10, 0x14, 0x28, 0x2C};
        for (const u32 o : kScales) {
            At<f32>(c, o) *= size;
        }
        At<u16>(line.mii, 0x68) = 1; // differs from any text: the first one is set
    }
    hud.parent = parent;
    LOG("trick display for player %u\n", slot + 1);
}

void Refresh(u32 slot, u32 index) {
    const Skater& s = SkaterOf(slot);
    Line& line = g_huds[slot].lines[index];
    const bool on = s.skating && s.score.trick[0];
    static const u16 kNothing[1] = {0};
    if (index == 0) {
        line.Text(on ? s.score.trick : kNothing);
        return;
    }
    u16 digits[12];
    u16* p = digits + 11;
    *p = 0;
    if (on && s.score.points >= 0) {
        s32 n = s.score.points < 9999999 ? s.score.points : 9999999;
        do {
            *--p = static_cast<u16>('0' + n % 10);
        } while (n /= 10);
    }
    if (line.label != (*p != 0)) {
        line.label = *p != 0;
        LayoutUIControl_SetPaneVisibility(line.control, kPicture, line.label);
    }
    line.Text(p);
}

} // namespace

void ForgetHud() {
    for (Hud& h : g_huds) {
        h.parent = nullptr;
    }
}

// CtrlRaceTime::Load: the parent on a single screen
HOOK(0x807F842C, u32, RaceTimeLoad, (u8* self, const char* variant, u32 slot, u32 d, u32 e)) {
    const u32 result = RaceTimeLoad_original(self, variant, slot, d, e);
    if (Screens() <= 1) {
        SetRaceDisplay(slot, self);
        Build(self, slot);
    }
    return result;
}

// CtrlRaceLap::Load: splitscreen has no race time
HOOK(0x807EF8D0, u32, RaceLapLoad, (u8* self, const char* variant, u32 slot, u32 d, u32 e)) {
    const u32 result = RaceLapLoad_original(self, variant, slot, d, e);
    if (Screens() > 1) {
        SetRaceDisplay(slot, self);
        Build(self, slot);
    }
    return result;
}

// CtrlRaceBattlePoint::Load: battles in splitscreen have one time for all and no laps
HOOK(0x807ED1F0, void, BattlePointLoad, (u8* self, const char* variant, u32 slot)) {
    BattlePointLoad_original(self, variant, slot);
    if (Screens() > 1) {
        SetRaceDisplay(slot, self);
        Build(self, slot);
    }
}

// LayoutUIControl::Update
HOOK(0x8063DB00, void, LayoutControlUpdate, (u8* self)) {
    for (u32 slot = 0; slot < kMaxPlayers; ++slot) {
        const Hud& h = g_huds[slot];
        for (u32 i = 0; h.parent && i < 2; ++i) {
            // Only while it still is our control: after the race its memory is used for other things.
            if (self == h.lines[i].control && At<u8*>(self, 0x64) == h.parent + 0x68 && At(h.parent, 0x78) == 2 &&
                At<u8**>(h.parent, 0x68)[i] == self) {
                Refresh(slot, i);
            }
        }
    }
    LayoutControlUpdate_original(self);
}
