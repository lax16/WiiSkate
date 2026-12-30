// In battle the skateboard is a vehicle of its own, next to the Standard Kart and the Standard Bike.
// For the game it is the Standard Kart; which of the two a player means is kept here. Grand Prix and
// VS have no room for one more: there the Standard Kart always is the skateboard.
#include "game.h"
#include "hook.h"
#include "menu.h"
#include "overlay.h"
#include "skater.h"

extern "C" {
void PushButton_SetPlayerBitfield(u8* self, u32 players);
void LayoutUIControl_SetPicturePane(u8* self, const char* pane, const char* picture);
u32 IsOnlineSection(s32 section);
}

namespace {

bool g_picked[kMaxPlayers];  // the last choice in a battle's vehicle menu
bool g_shown[kMaxPlayers];   // under the cursor there now
bool g_naming;               // the text that is being set belongs to the skateboard

bool Offline() {
    const u8* section = g_sectionManager ? At<u8*>(g_sectionManager, 0) : nullptr;
    return section && ClipsValid() && !IsOnlineSection(At<s32>(section, 0));
}

// --- One player: Pages::BattleKartSelect, a button for each vehicle ---

constexpr u32 kBattleKartSelect = 0x808D8F40; // virtual table
constexpr u32 kButtonCount = 0x4C, kButtons = 0x48, kPlayers = 0x6BC;
constexpr u32 kVehicle = 0x240;               // of a button
constexpr s32 kBack = -100;
u8* g_page;
u8* g_button; // ours

void PlaceButton(u8* button, f32 x) {
    constexpr f32 kSize = 0.75f;
    At<f32>(button, 0x04) = At<f32>(button, 0x1C) = x;
    PlaceControl(button, At<f32>(button, 0x20), kSize);
}

template <u32 kSlot, typename... Args> void Virtual(u8* self, Args... args) {
    At<void (*)(u8*, Args...)>(At<void*>(self, 0), kSlot)(self, args...);
}

} // namespace

bool PicksSkateboard(u32 player) { return player < kMaxPlayers && g_picked[player]; }
bool ShowsSkateboard(u32 player) { return player < kMaxPlayers && g_shown[player]; }
bool NamesSkateboard() { return g_naming; }

// Pages::Menu::OnInit makes as many buttons as the page has.
HOOK(0x80836B9C, void, MenuPageInit, (u8* page)) {
    if (At(page, 0) != kBattleKartSelect) {
        MenuPageInit_original(page);
        return;
    }
    g_page = g_button = nullptr;
    const bool ours = Offline() && At(page, kButtonCount) == 2;
    if (ours) {
        At(page, kButtonCount) = 3;
    }
    MenuPageInit_original(page);
    if (ours) {
        g_page = page;
        u8* const* buttons = At<u8**>(page, kButtons);
        g_button = buttons[2];
        PlaceButton(buttons[0], -4.0f);
        PlaceButton(g_button, 105.0f);
        PlaceButton(buttons[1], 214.0f);
        LOG("battle: the skateboard has a button\n");
    }
}

// Pages::BattleKartSelect::CreateExternalControl: its layout is there for two buttons.
HOOK(0x8083A1F8, u8*, BattleButton, (u8* page, u32 index)) {
    return BattleButton_original(page, index < 2 ? index : 0);
}

// Pages::BattleKartSelect::OnActivate: fills the two buttons and selects the last vehicle's.
HOOK(0x8083A458, void, BattleKartActivate, (u8* page)) {
    BattleKartActivate_original(page);
    if (page != g_page) {
        return;
    }
    const u8* kart = At<u8**>(page, kButtons)[0];
    const s32 vehicle = At<s32>(kart, kVehicle);
    if (vehicle < 0 || vehicle > 2) {
        return;
    }
    At<s32>(g_button, kVehicle) = vehicle;
    PushButton_SetPlayerBitfield(g_button, At(page, kPlayers));
    const bool blue = At(g_racedata, 0xC10 + 0x8 + 0xCC) == 1;
    static const char* const kPanes[] = {"chara", "chara_shadow", "chara_c_down", "chara_light_01", "chara_light_02"};
    for (const char* pane : kPanes) {
        LayoutUIControl_SetPicturePane(g_button, pane, blue ? "M_Kart_Blue" : "M_Kart_Red");
        ShowBoardIcon(g_button, pane, blue);
    }
    // SectionParams (section manager +0x98): +0x13C the vehicle chosen last
    if (g_picked[0] && At<s32>(At<void*>(g_sectionManager, 0x98), 0x13C) == vehicle) {
        Virtual<0x78>(page, g_button); // as the game does it for its own
        Virtual<0x64>(page, g_button, 0u);
    }
}

// Pages::BattleKartSelect::OnExternalButtonSelect: name, model and values of the vehicle
HOOK(0x8083AAA4, void, BattleKartSelected, (u8* page, u8* button, u32 player)) {
    if (At<s32>(button, kVehicle) != kBack) {
        g_naming = g_shown[0] = page == g_page && button == g_button;
    }
    BattleKartSelected_original(page, button, player);
    g_naming = false;
}

// Pages::BattleKartSelect::OnButtonClick
HOOK(0x8083A918, void, BattleKartClicked, (u8* page, u8* button, u32 player)) {
    if (At<s32>(button, kVehicle) != kBack) {
        g_picked[0] = page == g_page && button == g_button;
        LOG("battle: P1 picks %s\n", g_picked[0] ? "the skateboard" : "a normal vehicle");
    }
    BattleKartClicked_original(page, button, player);
}

// --- Several players: Pages::MultiKartSelect, a list for each one ---

namespace {

constexpr u32 kTexts = 0x24B0, kTextSize = 0x474; // the control with a list's text, for each player
constexpr u32 kChosen = 0x204;                    // UpDownControl: place in the list
constexpr u32 kOurs = 1;                          // our place: kart, skateboard, bike
bool g_listed[kMaxPlayers];
s32 g_filled = -1; // the player whose list was just made

s32& Listed(u8* page, u32 player, u32 i) { return At<s32>(page, 0x6D8 + 16 * i + 4 * player); }

} // namespace

// Pages::MultiKartSelect::FillPossibleKarts: returns how many
HOOK(0x8084A3F8, s32, FillKarts, (u8* page, u32 player)) {
    const s32 count = FillKarts_original(page, player);
    if (player >= kMaxPlayers) {
        return count;
    }
    const s32 kart = Listed(page, player, 0);
    g_listed[player] = Offline() && At(g_racedata, 0xC10 + 0xB50) == 3 && count == 2 && kart >= 0 && kart <= 2;
    if (!g_listed[player]) {
        return count;
    }
    Listed(page, player, 2) = Listed(page, player, 1);
    Listed(page, player, kOurs) = kart;
    g_filled = static_cast<s32>(player);
    return count + 1;
}

// UpDownControl::SelectInitial: the game looks for the last vehicle and finds ours for the kart, too.
HOOK(0x8063F0C0, void, SelectInitial, (u8* control, s32 count, s32 initial)) {
    if (g_filled >= 0 && initial == kOurs && !g_picked[g_filled]) {
        initial = 0;
    }
    g_filled = -1;
    SelectInitial_original(control, count, initial);
}

// Pages::MultiKartSelect::OnTextChange: name, model and values of the vehicle
HOOK(0x8084A2A8, void, KartTextChange, (u8* page, u8* text, u32 place)) {
    const u8* control = At<u8*>(At<void*>(text, 0x64), 0x08);
    for (u32 p = 0; p < kMaxPlayers; ++p) {
        if (control == page + kTexts + p * kTextSize) {
            g_naming = g_shown[p] = g_listed[p] && place == kOurs;
        }
    }
    KartTextChange_original(page, text, place);
    g_naming = false;
}

// Pages::MultiKartSelect::OnUpDownClick
HOOK(0x8084A100, void, KartListClick, (u8* page, u8* control, u32 player)) {
    if (player < kMaxPlayers && At(g_racedata, 0xC10 + 0xB50) == 3) {
        g_picked[player] = g_listed[player] && At(control, kChosen) == kOurs;
        LOG("battle: P%u picks %s\n", player + 1, g_picked[player] ? "the skateboard" : "a normal vehicle");
    }
    KartListClick_original(page, control, player);
}
