// The trick list: a third button on the pause screen of Grand Prix and VS races ("Trick List") opens pages
// that show every trick, what it is and how to move the stick for it. The button is one that the game's
// layout file has but the page does not use. While the list is open the page's own controls are
// neither drawn nor operated; the list is drawn in their place.
#include "draw.h"
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"
#include "stick_path.h"

extern "C" {
u32 SCGetAspectRatio(); // 1 = 16:9
void* FontMgr_GetFont(void* self, const char* name); // null: there is no such font
extern void* g_fontMgr; // Text::FontMgr*
void LayoutUIControl_SetTextBoxMessage(u8* self, const char* pane, u32 message, const void* info);
void UIControl_PlaySound(void* self, s32 sound, s32 player);
void PushButton_SetSelectionSoundId(u8* self, s32 sound);
void* SectionPad_GetControllerHolder(void* self, u32 player);
}

namespace {

// --- What is in it ---

enum class Stick : u8 {
    None,    // buttons only
    Flick,   // the movement of trick `clip`
    FlickHeld, // the same, and the stick stays there
    Push,    // the trick stick goes to x, y
    Spin,    // the control stick, fully to one side
};
struct Entry {
    ClipId clip;         // its name is the trick's, unless there is another one here
    const char* name;
    Stick stick;
    u8 trick;            // Flick, FlickHeld
    f32 x, y;            // Push
    const char* buttons; // to hold, separated by spaces
    const char* text;
};
struct Sheet {
    const char* title;
    const char* hint;
    const Entry* entries;
    u32 count;
};

#define FLICK(TRICK, TEXT) {kFlick + (TRICK), nullptr, Stick::Flick, (TRICK), 0, 0, nullptr, TEXT}

constexpr Entry kFlips1[] = {
    FLICK(0, "The basic jump. Pull the stick back and flick it straight up."),
    FLICK(1, "The board rolls around its long axis once, flicked with the toes."),
    FLICK(2, "The board rolls the other way once, flicked with the heel."),
    FLICK(3, "The board turns half around below you, without a flip."),
    FLICK(4, "Pop Shuvit and Kickflip in one."),
    FLICK(5, "Pop Shuvit and Heelflip in one."),
};
constexpr Entry kFlips2[] = {
    FLICK(6, "The board turns half around the other way, without a flip."),
    FLICK(7, "FS Pop Shuvit and Heelflip in one."),
    FLICK(8, "FS Pop Shuvit and Kickflip in one: the board flips between your legs."),
    FLICK(9, "The board turns all the way around, without a flip."),
    FLICK(10, "360 Pop Shuvit and Kickflip in one."),
    FLICK(11, "360 Pop Shuvit and Heelflip in one."),
};
constexpr Entry kFlips3[] = {
    FLICK(12, "The full turn to the other side."),
    FLICK(13, "FS 360 Pop Shuvit and Heelflip in one."),
    FLICK(14, "FS 360 Pop Shuvit and Kickflip in one."),
    {kDoubleFlips + 0, nullptr, Stick::FlickHeld, 1, 0, 0, nullptr, "Do a Kickflip and keep the stick where it ends."},
    {kDoubleFlips + 1, nullptr, Stick::FlickHeld, 2, 0, 0, nullptr, "Do a Heelflip and keep the stick where it ends."},
    {kRide, "180", Stick::Spin, 0, 0, 0, nullptr, "In the air: hold the steering stick left or right. Afterwards all moves are mirrored."},
};
constexpr Entry kNollies1[] = {
    FLICK(15, "A jump off the nose. Push the stick up and flick it straight down."),
    FLICK(16, "A Kickflip off the nose."),
    FLICK(17, "A Heelflip off the nose."),
    FLICK(18, "Off the nose, the board turns half around."),
    FLICK(19, "Nollie Pop Shuvit and Kickflip in one."),
    FLICK(20, "Nollie Pop Shuvit and Heelflip in one."),
};
constexpr Entry kNollies2[] = {
    FLICK(21, "Off the nose, half around to the other side."),
    FLICK(22, "Nollie FS Pop Shuvit and Heelflip in one."),
    FLICK(23, "Nollie FS Pop Shuvit and Kickflip in one."),
    FLICK(24, "Off the nose, the board turns all the way around."),
    FLICK(25, "Nollie 360 Pop Shuvit and Kickflip in one."),
    FLICK(26, "Nollie 360 Pop Shuvit and Heelflip in one."),
};
constexpr Entry kNollies3[] = {
    FLICK(27, "Off the nose, the full turn to the other side."),
    FLICK(28, "Nollie FS 360 Pop Shuvit and Heelflip in one."),
    FLICK(29, "Nollie FS 360 Pop Shuvit and Kickflip in one."),
    {kDoubleFlips + 2, nullptr, Stick::FlickHeld, 16, 0, 0, nullptr, "Do a Nollie Kickflip and keep the stick where it ends."},
    {kDoubleFlips + 3, nullptr, Stick::FlickHeld, 17, 0, 0, nullptr, "Do a Nollie Heelflip and keep the stick where it ends."},
};
constexpr Entry kGrabs[] = {
    {kMelon, nullptr, Stick::Push, 0, 0, 1, "R", "In the air: hold R, stick up."},
    {kMethod, nullptr, Stick::Push, 0, 1, 0, "R", "In the air: hold R, stick right."},
    {kCrossBone, nullptr, Stick::Push, 0, -1, 0, "R", "In the air: hold R, stick left."},
    {kTweak, nullptr, Stick::Push, 0, 0, -1, "R", "In the air: hold R, stick down."},
    {kDoubleGrab, nullptr, Stick::None, 0, 0, 0, "L R", "In the air: hold both triggers to grab with both hands."},
    {kChristAir, nullptr, Stick::None, 0, 0, 0, "R B", "In the air: hold R and B. Arms out, board in one hand."},
};
constexpr Entry kBalance[] = {
    {kManual, nullptr, Stick::Push, 0, 0, -0.5f, nullptr, "Hold the stick halfway down to ride on the back wheels. Links tricks into a line."},
    {kNoseManual, nullptr, Stick::Push, 0, 0, 0.5f, nullptr, "Hold the stick halfway up to ride on the front wheels."},
    {kCoffin, nullptr, Stick::None, 0, 0, 0, "L R A X", "Lie down on the board. Keep L and R held, let go to get up."},
    {kRide, "Drift", Stick::None, 0, 0, 0, "R", "Hold R in a turn, as on a kart. The rider grabs the board."},
};

#define SHEET(TITLE, HINT, ENTRIES) {TITLE, HINT, ENTRIES, sizeof(ENTRIES) / sizeof(Entry)}
constexpr char kFlickHint[] = "Follow the line with the C-stick / right stick, then let go";
constexpr char kHeldHint[] = "As before; where there is a ring at the end, keep the stick there";
constexpr Sheet kSheets[] = {
    SHEET("Flip Tricks", kFlickHint, kFlips1),
    SHEET("Flip Tricks", kFlickHint, kFlips2),
    SHEET("Flip Tricks", kHeldHint, kFlips3),
    SHEET("Nollie Tricks", kFlickHint, kNollies1),
    SHEET("Nollie Tricks", kFlickHint, kNollies2),
    SHEET("Nollie Tricks", kHeldHint, kNollies3),
    SHEET("Grabs", "After a 180, left and right are swapped, and so are L and R", kGrabs),
    SHEET("On the Ground", "Hold a manual when you land to keep the score counting", kBalance),
};
constexpr u32 kSheetCount = sizeof(kSheets) / sizeof(Sheet);

// --- State ---

u8* g_page; // Pages::RaceMenu with our button; while the list is open it cannot go away
bool g_open;
u32 g_sheet, g_time; // frames since the page was turned

// Pages::RaceMenu: manipulators +0x11C, controls +0x24, buttons +0x48 (0x254 bytes each).
constexpr u32 kManipulators = 0x11C, kControls = 0x24, kButtons = 0x48, kButton = 0x254;
constexpr u32 kButtonId = 0x240;
constexpr u32 kSpareVariant = 2, kOurId = kSpareVariant; // "ButtonRestart"; Grand Prix and VS have no such button
constexpr s32 kSoundMove = 7;

u8* Button(u32 i) { return At<u8*>(g_page, kButtons) + i * kButton; }

void Turn(s32 by, u32 player) {
    g_sheet = (g_sheet + kSheetCount + static_cast<u32>(by)) % kSheetCount;
    g_time = 0;
    UIControl_PlaySound(Button(1), kSoundMove, static_cast<s32>(player));
}

// --- The button ---

constexpr char16_t kLabel[] = u"Trick List";
constexpr u32 kGrandPrixPause = 0x808BDDF0, kVsPause = 0x808BDD74; // virtual tables
constexpr u32 kVariants[3] = {0, kSpareVariant, 1};               // continue, ours, quit
alignas(4) u8 g_info[0x100], g_mii[0x100];

const u32* PauseVariants(void*) {
    static constexpr u32 kGame[2] = {0, 1};
    return SomeoneSkates() ? kVariants : kGame;
}
u32 PauseButtons(void*) { return SomeoneSkates() ? 3 : 2; }

void AddButton(u8* page) {
    g_page = page;
    // Below the picture of the controller; splitscreen has none and more room.
    const bool split = g_racedata[0x20 + 0x5] > 1;
    const f32 first = split ? 75.0f : -66.0f, step = split ? 75.0f : 56.0f, size = split ? 1.0f : 0.8f;
    for (u32 i = 0; i < 3; ++i) {
        u8* b = Button(i);
        At<f32>(b, 0x08) = At<f32>(b, 0x20) = first - step * static_cast<f32>(i);
        static constexpr u32 kScales[] = {0x10, 0x14, 0x28, 0x2C};
        for (const u32 o : kScales) {
            At<f32>(b, o) *= size;
        }
    }
    // As in hud.cpp: the message that is nothing but a Mii's name, which is our text.
    for (u32 i = 0; i < sizeof(kLabel) / 2; ++i) {
        At<u16>(g_mii, 0x68 + 2 * i) = kLabel[i];
    }
    g_mii[0xA4] = 1;
    At<u8*>(g_info, 0x48) = g_mii;
    LayoutUIControl_SetTextBoxMessage(Button(1), "text", 9501, g_info);
    LayoutUIControl_SetTextBoxMessage(Button(1), "text_light_01", 9501, g_info);
    LOG("pause screen: trick list added\n");
}

// --- Drawing ---

using draw::Colour;
constexpr Colour kPanel{12, 16, 30, 242}, kBand{20, 70, 200, 235}, kCell{255, 255, 255, 20};
constexpr Colour kWhite{255, 255, 255, 255}, kSoft{205, 212, 228, 255}, kGold{255, 210, 40, 255};
constexpr Colour kGate{120, 130, 155, 255}, kWell{0, 0, 0, 130}, kGrey{225, 228, 235, 255};
constexpr f32 kRadius = 33;

// The movement, over and over: to the start, a moment there, the flick, a moment at the end.
constexpr u32 kGo = 12, kWait = 24, kMove = 34, kStay = 34, kLoop = kGo + kWait + kMove + kStay;

f32 Part(u32 frame, u32 from, u32 length) {
    return frame <= from ? 0.0f : Min(static_cast<f32>(frame - from) / static_cast<f32>(length), 1.0f);
}

void Arrow(StickPath::Point tip, StickPath::Point from, f32 x, f32 y, Colour c) {
    const V3 d = Unit({tip.x - from.x, tip.y - from.y, 0}, {0, 1, 0}), side{-d.y, d.x, 0};
    const V3 end{x + kRadius * tip.x, y + kRadius * tip.y, 0};
    draw::Triangle(end + d * 5.0f, end - d * 6.0f + side * 7.0f, end - d * 6.0f - side * 7.0f, c);
}

void DrawStick(const Entry& e, f32 x, f32 y) {
    draw::Disc(x, y, kRadius + 7, kWell);
    draw::Ring(x, y, kRadius + 7, 2.0f, kGate);
    const u32 frame = g_time % kLoop;
    StickPath::Point at{0, 0};
    Colour stick = kGold;
    const auto line = [&](StickPath::Point a, StickPath::Point b, Colour c) {
        draw::Line(x + kRadius * a.x, y + kRadius * a.y, x + kRadius * b.x, y + kRadius * b.y, 4.0f, c);
    };
    constexpr Colour kPath{90, 170, 255, 255};
    if (e.stick == Stick::Flick || e.stick == Stick::FlickHeld) {
        const StickPath path(e.trick);
        if (!path.Ok()) {
            return;
        }
        constexpr u32 kLines = 28;
        for (u32 i = 0; i < kLines; ++i) {
            line(path.At(static_cast<f32>(i) / kLines), path.At(static_cast<f32>(i + 1) / kLines), kPath);
        }
        const StickPath::Point start = path.Start(), end = path.At(1);
        draw::Disc(x + kRadius * start.x, y + kRadius * start.y, 5.0f, kPath);
        if (e.stick == Stick::FlickHeld) {
            draw::Ring(x + kRadius * end.x, y + kRadius * end.y, 11.0f, 2.5f, kPath);
        }
        Arrow(end, path.At(0.88f), x, y, kPath);
        const f32 out = Part(frame, 0, kGo);
        at = frame < kGo + kWait ? StickPath::Point{start.x * out, start.y * out} : path.At(Part(frame, kGo + kWait, kMove));
    } else {
        StickPath::Point to{e.x, e.y};
        if (e.stick == Stick::Spin) {
            stick = kGrey;
            line({-1, 0}, {1, 0}, kPath);
            Arrow({1, 0}, {0, 0}, x, y, kPath);
            Arrow({-1, 0}, {0, 0}, x, y, kPath);
            to = {g_time / kLoop % 2 ? -1.0f : 1.0f, 0};
        } else {
            line({0, 0}, to, kPath);
            Arrow(to, {0, 0}, x, y, kPath);
        }
        const f32 out = Part(frame, kGo, kGo);
        at = {to.x * out, to.y * out};
    }
    const f32 dx = x + kRadius * at.x, dy = y + kRadius * at.y;
    draw::Disc(dx, dy, 9.5f, {0, 0, 0, 200});
    draw::Disc(dx, dy, 8.0f, stick);
    draw::Ring(dx, dy, 4.5f, 1.2f, {0, 0, 0, 90});
}

// "L R A": in the colours of the GameCube controller, in rows of two.
void DrawButtons(const char* names, f32 x, f32 y, f32 radius) {
    u32 count = 1;
    for (const char* p = names; *p; ++p) {
        count += *p == ' ';
    }
    const u32 rows = (count + 1) / 2;
    const f32 step = 2 * radius + 6;
    for (u32 i = 0; i < count; ++i) {
        const char name = names[2 * i];
        const u32 inRow = count - i / 2 * 2 < 2 ? 1 : 2;
        const f32 bx = x + step * (static_cast<f32>(i % 2) - 0.5f * static_cast<f32>(inRow - 1));
        const f32 by = y - step * (static_cast<f32>(i / 2) - 0.5f * static_cast<f32>(rows - 1));
        const Colour c = name == 'A' ? Colour{30, 160, 90, 255} : name == 'B' ? Colour{200, 40, 50, 255} : Colour{110, 116, 130, 255};
        draw::Disc(bx, by, radius + 1.5f, {0, 0, 0, 200});
        draw::Disc(bx, by, radius, c);
        const f32 height = 1.1f * radius;
        draw::Text(&name, bx - 0.5f * draw::Width(&name, height, 1), by - 0.5f * height, height, kWhite, 1);
    }
}

void DrawEntry(const Entry& e, f32 left, f32 top, f32 width, f32 height) {
    draw::Box(left, top - height, left + width, top, kCell);
    const f32 x = left + 50, y = top - 0.5f * height;
    if (e.stick == Stick::None) {
        DrawButtons(e.buttons, x, y, 15);
    } else {
        DrawStick(e, x, y);
        if (e.buttons) {
            DrawButtons(e.buttons, left + 14, top - height + 14, 10);
        }
    }
    const f32 text = left + 98, room = width - 104;
    constexpr f32 kName = 13.0f;
    f32 fit = 1;
    if (e.name) {
        draw::Text(e.name, text, top - 24, kName, kGold);
    } else {
        const u16* name = NameOf(e.clip);
        fit = Min(room / Max(draw::Width(name, kName), 1.0f), 1.0f); // "Nollie Varial Heelflip" on 4:3
        draw::Text(name, text, top - 24, kName * fit, kGold);
    }
    draw::Paragraph(e.text, text, top - 43, 10.0f, room, 16.0f, kWhite);
}

void DrawList() {
    const bool wide = SCGetAspectRatio() == 1;
    const f32 half = wide ? 372.0f : 284.0f, top = 206, bottom = -206;
    const u8* section = At<u8*>(g_sectionManager, 0);
    void* font = g_fontMgr ? FontMgr_GetFont(g_fontMgr, "kart_kanji_font.brfnt") : nullptr; // has all letters
    if (!section || !font) {
        g_open = false;
        return;
    }
    draw::Begin(At<Mtx>(section, 0x390 + 0x04), font);
    const Sheet& sheet = kSheets[g_sheet];
    draw::Box(-half, bottom, half, top, kPanel);
    draw::Box(-half, top - 36, half, top, kBand);
    draw::Text(sheet.title, -half + 14, top - 26, 17, kWhite);
    const char number[] = {static_cast<char>('1' + g_sheet), ' ', '/', ' ', static_cast<char>('0' + kSheetCount), 0};
    draw::Text(number, half - 14 - draw::Width(number, 13), top - 25, 13, kWhite);
    draw::Text(sheet.hint, -half + 14, top - 52, 9.5f, kSoft);

    constexpr f32 kGap = 6, kTop = 60, kFoot = 26;
    const f32 width = (2 * half - 3 * kGap) / 2, height = (top - bottom - kTop - kFoot - 2 * kGap) / 3;
    for (u32 i = 0; i < sheet.count; ++i) {
        DrawEntry(sheet.entries[i], -half + kGap + static_cast<f32>(i % 2) * (width + kGap),
                  top - kTop - static_cast<f32>(i / 2) * (height + kGap), width, height);
    }
    const char foot[] = "Left / Right: turn the page     A: next     B: back";
    draw::Text(foot, -0.5f * draw::Width(foot, 9.5f), bottom + 8, 9.5f, kSoft);
}

} // namespace

bool SomeoneSkates() {
    if (!g_racedata || !g_raceManager) {
        return false;
    }
    for (u32 p = 0; p < kMaxPlayers; ++p) {
        if (WantsSkateboard(p)) {
            return true;
        }
    }
    return false;
}

void InstallTutorial() {
    static constexpr u32 kTables[] = {kGrandPrixPause, kVsPause};
    static constexpr u32 kCounts[] = {0x806333E8, 0x80633340}, kArrays[] = {0x806333DC, 0x80633334};
    for (u32 i = 0; i < 2; ++i) {
        u32& count = At(reinterpret_cast<void*>(kTables[i]), 0x6C);
        u32& variants = At(reinterpret_cast<void*>(kTables[i]), 0x70);
        if (count != kCounts[i] || variants != kArrays[i]) {
            OSReport("[skate] the pause page is not the game's: no trick list\n");
            continue;
        }
        count = reinterpret_cast<u32>(PauseButtons);
        variants = reinterpret_cast<u32>(PauseVariants);
    }
}

// Pages::RaceMenu::OnInit: also the pages after a race and those of other modes.
HOOK(0x80858D60, void, RaceMenuInit, (u8* page)) {
    g_open = false;
    RaceMenuInit_original(page);
    const u32 table = At(page, 0);
    if ((table == kGrandPrixPause || table == kVsPause) && At(page, 0x54) == 3) {
        AddButton(page);
    }
}

// Pages::RaceMenu::OnActivate
HOOK(0x80859A2C, void, RaceMenuActivate, (u8* page)) {
    g_open = false;
    RaceMenuActivate_original(page);
}

// Pages::RaceMenu::OnButtonClick
HOOK(0x8085A0F4, void, RaceMenuClick, (u8* page, u8* button, u32 player)) {
    const u32 table = At(page, 0);
    if (page == g_page && (table == kGrandPrixPause || table == kVsPause) && At(button, kButtonId) == kOurId) {
        PushButton_SetSelectionSoundId(button, 0);
        g_open = true;
        g_time = 0;
        LOG("trick list opened\n");
        return;
    }
    RaceMenuClick_original(page, button, player);
}

// ControlsManipulatorManager::CheckActions: active players +0x04, off +0x0C, then per player (from +0x54, 0x5C
// bytes): actions +0x08 with a virtual update, frames since each was pressed (-1 = not) +0x0C, used up +0x30.
HOOK(0x805F0E94, void, CheckActions, (u8* self)) {
    if (!g_open || self != g_page + kManipulators) {
        CheckActions_original(self);
        return;
    }
    ++g_time;
    enum : u32 { kSelect = 0, kBack, kStart, kLeft = 5, kRight = 6, kActions = 9 };
    for (u32 p = 0; p < 5 && !self[0x0C]; ++p) {
        void* holder = At(self, 0x04) >> p & 1 ? SectionPad_GetControllerHolder(g_sectionManager + 0x34, p) : nullptr;
        if (!holder) {
            continue;
        }
        u8* player = self + 0x54 + 0x5C * p;
        At<void (*)(void*, void*)>(At<void*>(player, 0x08), 0x10)(player + 0x08, holder);
        const auto pressed = [&](u32 action) { return !player[0x30 + action] && At<s32>(player, 0x0C + 4 * action) == 0; };
        if (pressed(kBack) || pressed(kStart)) {
            g_open = false;
            UIControl_PlaySound(Button(1), kSoundMove, static_cast<s32>(p));
            for (u32 a = 0; a < kActions; ++a) {
                player[0x30 + a] = 1; // until they are let go: Start must not end the pause as well
            }
            LOG("trick list closed\n");
            return;
        }
        if (pressed(kSelect) || pressed(kRight)) {
            Turn(1, p);
        } else if (pressed(kLeft)) {
            Turn(-1, p);
        }
    }
}

// LayoutUIControl::Draw: one pass per layer (+0x84).
HOOK(0x8063DB84, void, LayoutControlDraw, (u8* self, u32 layer)) {
    if (g_open && At<u8*>(self, 0x64) == g_page + kControls) {
        if (self == Button(0) && layer == At(self, 0x84)) {
            DrawList();
        }
        return;
    }
    LayoutControlDraw_original(self, layer);
}
