// The settings: a fourth button on the licence settings page ("WiiSkate Settings"; the game's layout file has a
// place for it that the page does not use) opens them. They belong to the licence and are kept in a small
// file of their own next to the game's save file, which stays as it is.
#include "draw.h"
#include "game.h"
#include "hook.h"
#include "overlay.h"
#include "skater.h"

extern "C" {
void* OperatorNew(u32 size);
void Page_AddControl(u8* page, u32 index, u8* control, u32 d);
void PushButton_ct(u8* self);
void PushButton_Load(u8* self, const char* folder, const char* control, const char* variant, u32 players, u32 e, u32 f);
void PushButton_SetOnClickHandler(u8* self, const void* handler, u32 c);
void PushButton_SetOnSelectHandler(u8* self, const void* handler);
void PushButton_SetSelectionSoundId(u8* self, s32 sound);
void LayoutUIControl_SetTextBoxMessage(u8* self, const char* pane, u32 message, const void* info);
void InstructionText_SetMessage(u8* self, u32 message, const void* info);
void UIControl_PlaySound(void* self, s32 sound, s32 player);
s32 NandMgr_ReadFile(void* self, const char* path, void* to, u32 size, u32 offset);  // 0 = done, 4 = no such file
s32 NandMgr_WriteFile(void* self, const char* path, const void* from, u32 size, u32 offset); // creates it
extern void* g_nandMgr;
extern u8* g_saveMgr; // RKSYS::Mgr*: the current licence +0x36
}

namespace {

// --- Kept ---

constexpr u32 kLicences = 4;
constexpr Settings kDefaults{false, false, false, false};
constexpr char kPath[] = "wiiskate.dat";

// Each byte is 1 where the licence has changed something from the default.
struct alignas(32) File {
    u32 magic, version;
    u8 changed[kLicences]; // bit i: kItems[i]
    u8 unused[20];
};
static_assert(sizeof(File) == 32);
constexpr u32 kMagic = 0x57534B53, kVersion = 1; // "WSKS"
File g_file; // the game reads and writes whole blocks of 32 bytes
bool g_loaded;
u32 g_reset; // licences that were erased or are new, one bit each

struct Item {
    bool Settings::*value;
    const char* name;
    const char* text;
};
constexpr Item kItems[] = {
    {&Settings::bloom, "Bloom", "The game's glow around bright things. Changes with the next race."},
    {&Settings::speedometer, "Speedometer", "Shows how fast you are during a race."},
    {&Settings::inputDisplay, "Input Display", "Shows your sticks and buttons during a race."},
    {&Settings::instantMenus, "Instant Menus", "Menu pages appear at once, without sliding in and out."},
};
constexpr u32 kItemCount = sizeof(kItems) / sizeof(Item);

s32 Licence() {
    const s32 licence = g_saveMgr ? At<s16>(g_saveMgr, 0x36) : -1;
    return licence >= 0 && licence < static_cast<s32>(kLicences) ? licence : -1;
}

void Clear() {
    g_file = {};
    g_file.magic = kMagic;
    g_file.version = kVersion;
}

void Load() {
    g_loaded = true;
    const s32 result = NandMgr_ReadFile(g_nandMgr, kPath, &g_file, sizeof(File), 0);
    if (result != 0 || g_file.magic != kMagic || g_file.version != kVersion) {
        Clear();
    }
    LOG("settings read: %d, licences %02x %02x %02x %02x\n", result, g_file.changed[0], g_file.changed[1],
        g_file.changed[2], g_file.changed[3]);
}

void Save() {
    const s32 result = NandMgr_WriteFile(g_nandMgr, kPath, &g_file, sizeof(File), 0);
    if (result != 0) {
        OSReport("[skate] the settings could not be saved: %d\n", result);
    }
    LOG("settings saved: %d\n", result);
}

// Once a frame, where waiting for the console's memory is no problem.
void Keep() {
    if (!g_nandMgr || (Licence() < 0 && !g_reset)) {
        return;
    }
    if (!g_loaded) {
        Load();
    }
    if (g_reset) {
        bool changed = false;
        for (u32 i = 0; i < kLicences; ++i) {
            if (g_reset >> i & 1) {
                changed = changed || g_file.changed[i];
                g_file.changed[i] = 0;
            }
        }
        g_reset = 0;
        if (changed) {
            Save();
        }
    }
}

// --- The page ---

// Pages::LicenseSettings: handlers for clicks +0x44, for the selection +0x94 (0x14 bytes each: virtual table, page,
// member function), manipulators +0xBC, buttons +0x5C8, instruction text +0xF28.
constexpr u32 kClickHandler = 0x44, kSelectHandler = 0x94, kManipulators = 0xBC, kFirstButton = 0x5C8, kInstruction = 0xF28;
constexpr u32 kButtonSize = 0x254, kButtonId = 0x240, kOurId = 6, kOurIndex = 7;
constexpr u32 kControlCount = 0x805ED868; // li r4, 7
constexpr s32 kSoundMove = 7;

struct Handler {
    u32 words[5];
};
Handler g_click, g_select;
FreeText g_label, g_help;
u8* g_page;
u8* g_button;
u32 g_row;
u8 g_before; // the licence's byte when the page was opened

using draw::Colour;
constexpr Colour kPanel{12, 16, 30, 245}, kBand{20, 70, 200, 255}, kCell{255, 255, 255, 20}, kChosen{90, 170, 255, 80};
constexpr Colour kWhite{255, 255, 255, 255}, kSoft{205, 212, 228, 255}, kGold{255, 210, 40, 255};
constexpr Colour kOn{40, 175, 95, 255}, kOff{85, 92, 112, 255};

void DrawSettings(bool wide) {
    const f32 half = wide ? 330.0f : 280.0f, top = 175, bottom = -175;
    draw::Box(-half, bottom, half, top, kPanel);
    draw::Box(-half, top - 40, half, top, kBand);
    draw::Text("WiiSkate Settings", -half + 16, top - 29, 18, kWhite);
    const char note[] = "for this licence";
    draw::Text(note, half - 16 - draw::Width(note, 11), top - 27, 11, kWhite);
    constexpr f32 kRow = 62, kGap = 6;
    const Settings& now = CurrentSettings();
    for (u32 i = 0; i < kItemCount; ++i) {
        const f32 y = top - 50 - static_cast<f32>(i) * (kRow + kGap);
        const bool chosen = i == g_row, on = now.*kItems[i].value;
        draw::Box(-half + 10, y - kRow, half - 10, y, chosen ? kChosen : kCell);
        draw::Text(kItems[i].name, -half + 26, y - 26, 15, chosen ? kGold : kWhite);
        draw::Text(kItems[i].text, -half + 26, y - 48, 10.0f, kSoft);
        // The switch
        const f32 x = half - 60, middle = y - 24;
        const Colour c = on ? kOn : kOff;
        draw::Disc(x - 14, middle, 12, c);
        draw::Disc(x + 14, middle, 12, c);
        draw::Box(x - 14, middle - 12, x + 14, middle + 12, c);
        draw::Disc(on ? x + 14 : x - 14, middle, 9, kWhite);
        const char* word = on ? "On" : "Off";
        draw::Text(word, x - 36 - draw::Width(word, 13), middle - 6, 13, on ? kWhite : kSoft);
    }
    const char foot[] = "Up / Down: choose     A: switch     B: save and go back";
    draw::Text(foot, -0.5f * draw::Width(foot, 10), bottom + 13, 10, kSoft);
}

bool PressInSettings(Overlay::Action action, u32 player) {
    const s32 licence = Licence();
    if (licence < 0 || action == Overlay::kBack || action == Overlay::kStart) {
        UIControl_PlaySound(g_button, kSoundMove, static_cast<s32>(player));
        if (licence >= 0 && g_file.changed[licence] != g_before) {
            Save();
        }
        LOG("settings closed\n");
        return false;
    }
    if (action == Overlay::kUp || action == Overlay::kDown) {
        g_row = (g_row + (action == Overlay::kUp ? kItemCount - 1 : 1)) % kItemCount;
    } else {
        g_file.changed[licence] ^= static_cast<u8>(1u << g_row);
        LOG("setting %u switched, now %02x\n", g_row, g_file.changed[licence]);
    }
    UIControl_PlaySound(g_button, kSoundMove, static_cast<s32>(player));
    return true;
}

// Called by the game like the page's own member functions.
void OnClick(u8* page, u8* button, u32 player) {
    const s32 licence = Licence();
    if (licence < 0 || !g_loaded) {
        return;
    }
    PushButton_SetSelectionSoundId(button, 0);
    g_row = 0;
    g_before = g_file.changed[licence];
    OpenOverlay({page, kManipulators, page + kFirstButton, DrawSettings, PressInSettings, true});
    LOG("settings opened, licence %d\n", licence);
}
void OnSelect(u8* page, u8* button, u32 player) {
    InstructionText_SetMessage(page + kInstruction, FreeText::kMessage, g_help.info);
}

Handler HandlerLike(const u8* page, u32 offset, void (*function)(u8*, u8*, u32)) {
    Handler h = At<Handler>(page, offset);
    h.words[2] = 0;
    h.words[3] = ~0u; // not virtual
    h.words[4] = reinterpret_cast<u32>(function);
    return h;
}

bool g_room; // the page makes room for one more control

} // namespace

const Settings& CurrentSettings() {
    static Settings now;
    const s32 licence = g_loaded ? Licence() : -1;
    const u32 changed = licence < 0 ? 0 : g_file.changed[licence];
    for (u32 i = 0; i < kItemCount; ++i) {
        now.*kItems[i].value = kDefaults.*kItems[i].value != (changed >> i & 1);
    }
    return now;
}

void InstallSettings() {
    g_room = Patch(kControlCount, 0x38800007, 0x38800008);
    if (!g_room) {
        OSReport("[skate] the licence page is not the game's: no settings\n");
    }
}

// Pages::LicenseSettings::OnInit
HOOK(0x805ED7E4, void, LicenceInit, (u8* page)) {
    CloseOverlay();
    LicenceInit_original(page);
    if (!g_room) {
        return;
    }
    u32* memory = static_cast<u32*>(OperatorNew(kButtonSize));
    for (u32 i = 0; i < kButtonSize / 4; ++i) {
        memory[i] = 0;
    }
    g_page = page;
    g_button = reinterpret_cast<u8*>(memory);
    PushButton_ct(g_button);
    Page_AddControl(page, kOurIndex, g_button, 0);
    PushButton_Load(g_button, "button", "LicenseManagementButton", "DriftMode", 1, 0, 0);
    At(g_button, kButtonId) = kOurId;
    // The game's place for it is too close to its neighbours: all four at the same distance.
    u8* const buttons[] = {page + kFirstButton, page + kFirstButton + kButtonSize, g_button, page + kFirstButton + 2 * kButtonSize};
    const f32 top = At<f32>(buttons[0], 0x20), bottom = At<f32>(buttons[3], 0x20);
    for (u32 i = 0; i < 4; ++i) {
        PlaceControl(buttons[i], top + (bottom - top) * static_cast<f32>(i) / 3, 1);
    }
    g_click = HandlerLike(page, kClickHandler, OnClick);
    g_select = HandlerLike(page, kSelectHandler, OnSelect);
    PushButton_SetOnClickHandler(g_button, &g_click, 0);
    PushButton_SetOnSelectHandler(g_button, &g_select);
    g_label.Set("WiiSkate Settings");
    g_help.Set("Bloom, speedometer and more");
    static constexpr const char* kPanes[] = {"text", "text_light_01"};
    for (const char* pane : kPanes) {
        LayoutUIControl_SetTextBoxMessage(g_button, pane, FreeText::kMessage, g_label.info);
    }
    LOG("licence page: settings added\n");
}

// RKSYS::Mgr::EraseLicense, CreateLicense: the next owner starts with the defaults.
HOOK(0x80547FBC, void, EraseLicence, (void* self, u32 licence)) {
    EraseLicence_original(self, licence);
    g_reset |= 1u << (licence & 31);
}
HOOK(0x80548030, void, CreateLicence, (void* self, u32 licence, const void* id, const void* name)) {
    CreateLicence_original(self, licence, id, name);
    g_reset |= 1u << (licence & 31);
}

// Page::UpdateState: once a frame. State +0x08 (3 = coming in, 5 = going out), its end +0x0C.
HOOK(0x80601D24, u32, PageState, (u8* page)) {
    Keep();
    const u32 state = At(page, 0x08);
    if ((state == 3 || state == 5) && CurrentSettings().instantMenus) {
        page[0x0C] = 1;
    }
    return PageState_original(page);
}

// EGG::ScnRenderer::CreatePath: the scene's effects, one bit each.
HOOK(0x8023BD38, void, CreatePath, (void* self, u32 effects, u32 c)) {
    constexpr u32 kBloom = 0x10;
    LOG("effects %x, bloom %s\n", effects, CurrentSettings().bloom ? "on" : "off");
    CreatePath_original(self, CurrentSettings().bloom ? effects : effects & ~kBloom, c);
}
