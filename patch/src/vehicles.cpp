// The skateboard is a vehicle of its own in the menus of Grand Prix, VS and battle. For the game it is
// the Standard Kart of the character's weight class; which of the two a player means is kept here.
#include "game.h"
#include "hook.h"
#include "menu.h"
#include "overlay.h"
#include "skater.h"

extern "C" {
void* OperatorNew(u32 size);
void PushButton_ct(u8* self);
void PushButton_Load(u8* self, const char* folder, const char* control, const char* variant, u32 players, u32, u32);
void PushButton_SetPlayerBitfield(u8* self, u32 players);
void LayoutUIControl_SetPicturePane(u8* self, const char* pane, const char* picture);
void Page_AddControl(u8* page, u32 index, u8* control, u32);
void KartSelect_InitButtonMachine(u8* page, u8* button, s32 vehicle);
u8* ControlGroup_GetControl(u8* self, u32 index);
void TextureHolder_ct(u32* self, u32 width, u32 height, u32 format, Heap* heap);
Heap* Heap_FindContainHeap(const void* block);
s32 GetCharacterWeightClass(s32 character);
extern u8* g_menuModels; // MenuModelMgr
}

namespace {

bool g_picked[kMaxPlayers]; // the last choice in a vehicle menu
bool g_shown[kMaxPlayers];  // under the cursor there now
bool g_naming;              // the text that is being set belongs to the skateboard

template <u32 kSlot, typename... Args> void Virtual(u8* self, Args... args) {
    At<void (*)(u8*, Args...)>(At<void*>(self, 0), kSlot)(self, args...);
}

constexpr u32 kVehicle = 0x240; // of a button
constexpr s32 kBack = -100;
// Both of the pages with buttons
constexpr u32 kButtonCount = 0x4C, kButtons = 0x48, kOtherCount = 0x3D8, kNextControl = 0x654, kPlayers = 0x6BC;

struct OurButton {
    u8 *page, *button;
    bool Is(const u8* p, const u8* b) const { return p == page && b == button; }
};
OurButton g_battle, g_race;

// SectionParams (section manager +0x98): +0x12C a player's character, +0x13C the vehicle chosen last
s32& Chosen(u32 offset, u32 player) { return At<s32>(At<void*>(g_sectionManager, 0x98), offset + 4 * player); }
s32 StandardKart(u32 player) { return GetCharacterWeightClass(Chosen(0x12C, player)); }

void Select(const OurButton& ours) { // as the game does it for its own
    Virtual<0x78>(ours.page, ours.button);
    Virtual<0x64>(ours.page, ours.button, 0u);
}
void Selected(const OurButton& ours, const u8* page, const u8* button) {
    if (At<s32>(button, kVehicle) != kBack) {
        g_naming = g_shown[0] = ours.Is(page, button);
    }
}
void Clicked(const OurButton& ours, const u8* page, const u8* button) {
    if (At<s32>(button, kVehicle) >= 0) {
        g_picked[0] = ours.Is(page, button);
        LOG("P1 picks %s\n", g_picked[0] ? "the skateboard" : "a normal vehicle");
    }
}

} // namespace

bool PicksSkateboard(u32 player) { return player < kMaxPlayers && g_picked[player]; }
bool ShowsSkateboard(u32 player) { return player < kMaxPlayers && g_shown[player]; }
bool NamesSkateboard() { return g_naming; }

// --- One player, battle: Pages::BattleKartSelect, a button for the kart and one for the bike ---

namespace {

constexpr u32 kBattleKartSelect = 0x808D8F40; // virtual tables
constexpr u32 kKartSelect = 0x808D9880;

void PlaceButton(u8* button, f32 x) {
    At<f32>(button, 0x04) = At<f32>(button, 0x1C) = x;
    PlaceControl(button, At<f32>(button, 0x20), 0.75f);
}

} // namespace

// Pages::Menu::OnInit makes as many buttons and other controls as the page has.
HOOK(0x80836B9C, void, MenuPageInit, (u8* page)) {
    const u32 type = At(page, 0);
    OurButton* ours = type == kBattleKartSelect ? &g_battle : type == kKartSelect ? &g_race : nullptr;
    if (ours) {
        *ours = {};
        if (MenuCanSkate()) {
            ours->page = page;
            ++At(page, ours == &g_battle ? kButtonCount : kOtherCount);
        }
    }
    MenuPageInit_original(page);
    if (ours == &g_battle && ours->page) {
        u8* const* buttons = At<u8**>(page, kButtons);
        ours->button = buttons[2];
        PlaceButton(buttons[0], -4.0f);
        PlaceButton(ours->button, 105.0f);
        PlaceButton(buttons[1], 214.0f);
    }
}

// Pages::BattleKartSelect::CreateExternalControl: its layout is there for two buttons.
HOOK(0x8083A1F8, u8*, BattleButton, (u8* page, u32 index)) {
    return BattleButton_original(page, index < 2 ? index : 0);
}

// Pages::BattleKartSelect::OnActivate: fills the two buttons and selects the last vehicle's.
HOOK(0x8083A458, void, BattleKartActivate, (u8* page)) {
    BattleKartActivate_original(page);
    u8* button = g_battle.button;
    if (page != g_battle.page || !button) {
        return;
    }
    At<s32>(button, kVehicle) = StandardKart(0);
    PushButton_SetPlayerBitfield(button, At(page, kPlayers));
    const bool blue = At(g_racedata, 0xC10 + 0x8 + 0xCC) == 1;
    static const char* const kPanes[] = {"chara", "chara_shadow", "chara_c_down", "chara_light_01", "chara_light_02"};
    for (const char* pane : kPanes) {
        LayoutUIControl_SetPicturePane(button, pane, blue ? "M_Kart_Blue" : "M_Kart_Red");
        ShowBoardIcon(button, pane, blue);
    }
    if (g_picked[0]) {
        Select(g_battle);
    }
}

// Pages::BattleKartSelect::OnExternalButtonSelect: name, model and values of the vehicle
HOOK(0x8083AAA4, void, BattleKartSelected, (u8* page, u8* button, u32 player)) {
    Selected(g_battle, page, button);
    BattleKartSelected_original(page, button, player);
    g_naming = false;
}

// Pages::BattleKartSelect::OnButtonClick
HOOK(0x8083A918, void, BattleKartClicked, (u8* page, u8* button, u32 player)) {
    Clicked(g_battle, page, button);
    BattleKartClicked_original(page, button, player);
}

// --- One player, races: Pages::KartSelect, rows with a kart and a bike or with one of them ---

namespace {

constexpr u32 kRows = 0xA08, kGroup = 0x24, kChildren = 0x68; // of the page: count, controls; of a control
constexpr u32 kButtonMachine = 0x808D9918, kButtonSize = 0x260; // virtual table; the button with a kart's picture
constexpr u32 kPictureModel = 0x18, kPicture = 0x20, kPictureState = 0x24;          // of a MenuKartModel
constexpr u16 kTaken = 1;                                      // the game's: the picture has been made
// Ours, in this order; a newly loaded model has none of them.
constexpr u16 kPreparing = 0x2000, kTakingOurs = 0x4000, kTakenOurs = 0x8000;
constexpr u32 kPrepareFrames = 4; // until the game has the skateboard's pose
constexpr u32 kMaxRows = 6; // and at least 3

f32 g_rowY[kMaxRows];       // the game's places
alignas(8) u32 g_picture[10]; // TextureHolder with the skateboard's picture
u32 g_prepared;
u32* g_gamePicture;         // the kart's, while ours is made

u8* Child(u8* control, u32 index) { return ControlGroup_GetControl(control + kChildren, index); }

// UIControl: +0x04 position, +0x10 scale, both in its parent; +0x1C, +0x28 on the screen, worked out
// once by the game.
struct Placing {
    f32 x, y, z, scaleX, scaleY;
};
Placing& Local(u8* control) { return At<Placing>(control, 0x04); }
Placing& OnScreen(u8* control) { return At<Placing>(control, 0x1C); }

void Place(u8* control, const Placing& parent, f32 x, f32 y, f32 scale) {
    Local(control) = {x, y, Local(control).z, scale, scale};
    OnScreen(control) = {parent.x + parent.scaleX * x, parent.y + parent.scaleY * y, OnScreen(control).z,
                         parent.scaleX * scale, parent.scaleY * scale};
}

// With the skateboard there is one row more in the same space, and it is the first.
void PlaceRows(u8* page, bool ours) {
    const u32 rows = At(page, kRows);
    const f32 pitch = (g_rowY[0] - g_rowY[rows - 1]) / static_cast<f32>(rows - 1);
    const f32 scale = ours ? static_cast<f32>(rows) / static_cast<f32>(rows + 1) : 1.0f;
    const f32 top = g_rowY[0] + 0.5f * pitch * (1 - scale); // the first row's middle
    for (u32 columns = 1; columns <= 2; ++columns) {
        u8* group = ControlGroup_GetControl(page + kGroup, columns);
        for (u32 i = 0; i < rows; ++i) {
            u8* row = Child(group, i);
            Place(row, OnScreen(group), Local(row).x, ours ? top - static_cast<f32>(i + 1) * pitch * scale : g_rowY[i], scale);
            for (u32 j = 0; j < columns; ++j) {
                u8* button = Child(row, j);
                Place(button, OnScreen(row), Local(button).x, Local(button).y, 1);
            }
        }
        if (columns == 1) { // as if ours were in this group
            u8* first = Child(group, 0);
            const Placing& in = OnScreen(group);
            Place(g_race.button, {0, 0, 0, 1, 1}, in.x + in.scaleX * Local(first).x, in.y + in.scaleY * top, scale);
        }
    }
}

} // namespace

// Pages::KartSelect::CreateControl
HOOK(0x80845150, u8*, RaceControl, (u8* page, u32 index)) {
    const u32 rows = At(page, kRows);
    if (page != g_race.page || index != At(page, kOtherCount) - 1) {
        return RaceControl_original(page, index);
    }
    u32* memory = static_cast<u32*>(OperatorNew(kButtonSize));
    for (u32 i = 0; i < kButtonSize / 4; ++i) {
        memory[i] = 0;
    }
    u8* button = g_race.button = reinterpret_cast<u8*>(memory);
    PushButton_ct(button);
    At(button, 0) = kButtonMachine;
    Page_AddControl(page, At(page, kNextControl)++, button, 0);
    char layout[] = "MachineSelect1_0"; // over the whole width
    layout[sizeof(layout) - 2] = static_cast<char>('0' + rows);
    PushButton_Load(button, "button", layout, "Button0", At(page, kPlayers), 0, 0);
    Virtual<0x8C>(page, button); // SetButtonHandlers
    for (u32 i = 0; i < rows; ++i) {
        g_rowY[i] = Local(Child(ControlGroup_GetControl(page + kGroup, 1), i)).y;
    }
    // As large as MenuKartModelMgr makes the others. Later the heap is locked.
    const f32 stretch = At<f32>(At<void*>(g_sectionManager, 0), 0x3FC); // for 16:9
    const u32 width = static_cast<u32>(static_cast<f32>(static_cast<s32>(At<f32>(page, 0xA00))) * stretch) & ~3u;
    const u32 height = static_cast<u32>(At<f32>(page, 0xA04)) & ~3u;
    TextureHolder_ct(g_picture, width, height, 5, Heap_FindContainHeap(button));
    LOG("races: the skateboard has a button, %u rows, picture %u x %u\n", rows, width, height);
    return button;
}

// The menu's models go, and the pages with them.
void ForgetVehiclePages() {
    g_battle = g_race = {};
}

// The game makes a picture of each vehicle once, after loading: next, one of the Standard Kart as a
// skateboard. True: `model` must be a skateboard for it.
bool TakesBoardPicture(u8* model) {
    u16& state = At<u16>(model, kPictureState);
    u32*& picture = At<u32*>(model, kPicture);
    if (!g_race.button) {
        return false;
    }
    if (state & kTakingOurs && state & kTaken) {
        picture = g_gamePicture;
        state = static_cast<u16>((state & ~kTakingOurs) | kTakenOurs);
        LOG("races: the skateboard has a picture\n");
    } else if (state == kTaken && picture) {
        state = kTaken | kPreparing;
        g_prepared = 0;
    } else if (state & kPreparing && ++g_prepared == kPrepareFrames) {
        g_gamePicture = picture;
        picture = g_picture;
        state = kTakingOurs;
    }
    const bool ours = state & (kPreparing | kTakingOurs);
    if (ours) {
        Virtual<0x14>(model + kPictureModel, 1u); // visible: the game has just hidden it, as it has its picture
    }
    return ours;
}

// ButtonMachine: shows the picture of its vehicle, if it has been made.
HOOK(0x808478F4, u32, ButtonPicture, (u8* button)) {
    const u8* karts = g_menuModels ? At<u8*>(g_menuModels, 0x18) : nullptr;
    u8* model = karts && karts[0x11] ? At<u8*>(karts, 0x08) : nullptr;
    const s32 vehicle = At<s32>(button, kVehicle);
    for (u32 i = 0; model && i < karts[0x04]; ++i, model += 44) {
        if (vehicle < 0 || vehicle > 2 || At<s32>(model, 0x08) != vehicle) {
            continue;
        }
        const u16 state = At<u16>(model, kPictureState);
        u32*& picture = At<u32*>(model, kPicture);
        if (state & kTakingOurs || (button == g_race.button && !(state & kTakenOurs))) {
            return 0; // later
        }
        if (button == g_race.button) {
            u32* game = picture;
            picture = g_picture;
            const u32 shown = ButtonPicture_original(button);
            picture = game;
            return shown;
        }
    }
    return ButtonPicture_original(button);
}

// Pages::KartSelect::OnActivate: gives the buttons their vehicles and selects the last one's.
HOOK(0x80845510, void, RaceKartActivate, (u8* page)) {
    u8* button = page == g_race.page ? g_race.button : nullptr;
    const bool shown = button && MenuShowsSkateboard();
    if (button) {
        PlaceRows(page, shown);
        At<u8>(button, 0x80) = !shown; // hidden
    }
    RaceKartActivate_original(page);
    if (shown) {
        KartSelect_InitButtonMachine(page, button, StandardKart(0));
        if (g_picked[0]) {
            Select(g_race);
        }
    } else if (button) {
        At<s32>(button, kVehicle) = -1;
        PushButton_SetPlayerBitfield(button, 0);
    }
}

// Pages::KartSelect::OnExternalButtonSelect: name, model and values of the vehicle
HOOK(0x80846EA4, void, RaceKartSelected, (u8* page, u8* button, u32 player)) {
    Selected(g_race, page, button);
    RaceKartSelected_original(page, button, player);
    g_naming = false;
}

// ControlManipulator::CalcDistance: how far it is from one button to another in a direction (1 up,
// 2 down). Ours lies between the columns, but is right above both of them. +0x10: a button's middle.
HOOK(0x805F2384, u32, ButtonDistance, (u8* from, u8* to, u32 direction, u32 wrapX, u32 wrapY)) {
    const u8* ours = g_race.button;
    const auto isOurs = [ours](const u8* control) { return ours && control >= ours && control < ours + kButtonSize; };
    if ((direction != 1 && direction != 2) || isOurs(from) == isOurs(to)) {
        return ButtonDistance_original(from, to, direction, wrapX, wrapY);
    }
    f32& x = At<f32>(to, 0x10);
    const f32 before = x;
    x = At<f32>(from, 0x10);
    const u32 distance = ButtonDistance_original(from, to, direction, wrapX, wrapY);
    x = before;
    return distance;
}

// Pages::KartSelect::OnButtonClick
HOOK(0x80846C1C, void, RaceKartClicked, (u8* page, u8* button, u32 player)) {
    Clicked(g_race, page, button);
    RaceKartClicked_original(page, button, player);
}

// --- Several players: Pages::MultiKartSelect, a list for each one ---

namespace {

constexpr u32 kTexts = 0x24B0, kTextSize = 0x474; // the control with a list's text, for each player
constexpr u32 kChosen = 0x204;                    // UpDownControl: place in the list
constexpr s32 kOurs = 1;                          // our place: after the first of the game's
bool g_listed[kMaxPlayers];
const u8* g_filledPage; // the list that was just made: page, player, the game's count
u32 g_filledPlayer;
s32 g_filledCount;

s32& Listed(u8* page, u32 player, u32 i) { return At<s32>(page, 0x6D8 + 16 * i + 4 * player); }

// The page's list has no room for more than the game's vehicles. While this lives, its first one is
// the Standard Kart for our place, and `place` is the game's.
class ListPlace {
public:
    ListPlace(u8* page, u32 player, s32& place) : m_first(Listed(page, player, 0)), m_vehicle(m_first), m_place(place), m_before(place) {
        m_ours = g_listed[player] && place == kOurs;
        if (m_ours) {
            m_first = StandardKart(player);
        }
        if (g_listed[player] && place >= kOurs) {
            --place;
        }
    }
    ~ListPlace() {
        m_first = m_vehicle;
        m_place = m_before;
    }
    bool Ours() const { return m_ours; }

private:
    s32& m_first;
    s32 m_vehicle;
    s32& m_place;
    s32 m_before;
    bool m_ours;
};

} // namespace

// Pages::MultiKartSelect::FillPossibleKarts: returns how many
HOOK(0x8084A3F8, s32, FillKarts, (u8* page, u32 player)) {
    const s32 count = FillKarts_original(page, player);
    g_filledPage = nullptr;
    if (player >= kMaxPlayers) {
        return count;
    }
    g_listed[player] = count > 0 && MenuShowsSkateboard();
    if (!g_listed[player]) {
        return count;
    }
    g_filledPage = page;
    g_filledPlayer = player;
    g_filledCount = count;
    return count + 1;
}

// UpDownControl::SelectInitial: the game has looked for the last vehicle in its own list.
HOOK(0x8063F0C0, void, SelectInitial, (u8* control, s32 count, s32 initial)) {
    if (u8* page = const_cast<u8*>(g_filledPage)) {
        g_filledPage = nullptr;
        initial = g_picked[g_filledPlayer] ? kOurs : 0;
        for (s32 i = kOurs; !g_picked[g_filledPlayer] && i < g_filledCount; ++i) {
            if (Listed(page, g_filledPlayer, static_cast<u32>(i)) == Chosen(0x13C, g_filledPlayer)) {
                initial = i + 1;
            }
        }
    }
    SelectInitial_original(control, count, initial);
}

// Pages::MultiKartSelect::OnTextChange: name, model and values of the vehicle
HOOK(0x8084A2A8, void, KartTextChange, (u8* page, u8* text, s32 place)) {
    const u8* control = At<u8*>(At<void*>(text, 0x64), 0x08);
    for (u32 p = 0; p < kMaxPlayers; ++p) {
        if (control == page + kTexts + p * kTextSize) {
            const ListPlace list(page, p, place);
            g_naming = g_shown[p] = list.Ours();
            KartTextChange_original(page, text, place);
            g_naming = false;
            return;
        }
    }
    KartTextChange_original(page, text, place);
}

// Pages::MultiKartSelect::OnUpDownClick
HOOK(0x8084A100, void, KartListClick, (u8* page, u8* control, u32 player)) {
    if (player >= kMaxPlayers) {
        KartListClick_original(page, control, player);
        return;
    }
    const ListPlace list(page, player, At<s32>(control, kChosen));
    g_picked[player] = list.Ours();
    LOG("P%u picks %s\n", player + 1, list.Ours() ? "the skateboard" : "a normal vehicle");
    KartListClick_original(page, control, player);
}
