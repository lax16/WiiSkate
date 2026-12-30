// The pause screen explains the controller in use. On a skateboard its picture gets one more
// pointer: the C-stick (Classic Controller: the right stick) does the tricks. The game's layout is
// copied and extended while it is loaded: the new parts are copies of the ones next to them.
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"
#include "stick_icon.h"

extern "C" {
u8* Pane_FindPaneByName(u8* pane, const char* name, bool recursive);
u8* Pane_GetMaterial(u8* pane, u32 index);
void LayoutUIControl_SetTextBoxMessage(u8* self, const char* pane, u32 message, const void* info);
}

namespace {

// In the layout's units, y up, from the middle of the controller's group of panes.
struct Pointer {
    const char* control;
    const char* button; // the part the new button is a copy of
    f32 x, stick, y;    // the stick on the controller's picture, and the button below it
    f32 text, textUp;   // the text, from the button
};
constexpr Pointer kPointers[] = {
    {"PadInfoDolphin", "a_tn", 21.1f, 18.9f, -60.0f, 30.0f, 3.2f},
    {"PadInfoClassic", "stick", 20.6f, 41.1f, -21.1f, 26.7f, 3.3f},
};
constexpr char kButton[] = "skate_btn", kLabelName[] = "skate";
constexpr char16_t kText[] = u"Skate Tricks";
constexpr u32 kPic1 = 0x70696331, kTxt1 = 0x74787431, kPae1 = 0x70616531; // names of sections

const Pointer* g_pointer; // for the control that is being loaded
alignas(32) u8 g_layout[0x1600];
alignas(4) u8 g_info[0x100], g_mii[0x100];
bool g_extended;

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

void Copy(u8* to, const u8* from, u32 size) {
    for (u32 i = 0; i < size; ++i) {
        to[i] = from[i];
    }
}

// Layout file (RLYT): size +0x08, first section +0x0C (u16), sections +0x0E (u16). Section: name,
// size. Panes: name +0x0C (16), position +0x24, rotation +0x38, size +0x44; txt1: text's length in
// bytes +0x4E (u16), its place +0x58, the text +0x74.
const u8* Extended(const u8* file, const Pointer& p) {
    const u32 size = At(file, 0x08), sections = At<u16>(file, 0x0E);
    constexpr u32 kPicture = 0x80, kLabel = (0x74 + sizeof(kText) + 3) & ~3u, kMore = 3 * kPicture + kLabel;
    if (At(file, 0) != 0x524C5954 || size + kMore > sizeof(g_layout)) { // "RLYT"
        return nullptr;
    }
    const u8 *bar = nullptr, *line = nullptr, *button = nullptr, *label = nullptr;
    u32 end = 0; // of the group with the pointers
    u32 at = At<u16>(file, 0x0C);
    for (u32 i = 0; i < sections && at + 8 <= size; ++i) {
        const u8* s = file + at;
        const u32 kind = At(s, 0);
        const char* name = reinterpret_cast<const char*>(s + 0x0C);
        if (kind == kPic1 && At(s, 4) == kPicture) {
            bar = Same(name, "check_a") ? s : bar;
            line = Same(name, "line_s") ? s : line;
            button = Same(name, p.button) ? s : button;
        } else if (kind == kTxt1 && Same(name, "accel")) {
            label = s;
        } else if (kind == kPae1 && !end) {
            end = at;
        }
        at += At(s, 4);
    }
    if (!bar || !line || !button || !label || !end || at != size || At<u16>(label, 0x4C) < sizeof(kText) || At(label, 0x58) != 0x74) {
        return nullptr;
    }
    Copy(g_layout, file, end);
    u8* to = g_layout + end;
    const auto add = [&](const u8* from, u32 bytes, const char* name, f32 x, f32 y) {
        u8* s = to;
        Copy(s, from, bytes < At(from, 4) ? bytes : At(from, 4));
        for (u32 i = 0; i < 16; ++i) {
            s[0x0C + i] = *name ? static_cast<u8>(*name++) : 0;
        }
        At<f32>(s, 0x24) = x;
        At<f32>(s, 0x28) = y;
        At(s, 4) = bytes;
        to += bytes;
        return s;
    };
    add(bar, kPicture, "check_skate", p.x, p.y + 1.0f);
    u8* pointer = add(line, kPicture, "line_skate", p.x, 0.5f * (p.stick + p.y));
    At<f32>(pointer, 0x38) = 90.0f;
    At<f32>(pointer, 0x44) = p.stick - p.y;
    add(button, kPicture, kButton, p.x, p.y);
    u8* text = add(label, kLabel, kLabelName, p.x + p.text, p.y + p.textUp);
    At<u16>(text, 0x4E) = sizeof(kText);
    for (u32 i = 0; i < (kLabel - 0x74) / 2; ++i) {
        At<u16>(text, 0x74 + 2 * i) = i < sizeof(kText) / 2 ? kText[i] : 0;
    }
    Copy(to, file + end, size - end);
    At(g_layout, 0x08) = size + kMore;
    At<u16>(g_layout, 0x0E) = static_cast<u16>(sections + 4);
    return g_layout;
}

} // namespace

// ControlLoader::Load
HOOK(0x805C2C60, void, LoadControl, (void* self, const char* folder, const char* control, const char* variant, const void* animations)) {
    g_pointer = nullptr;
    g_extended = false;
    for (const Pointer& p : kPointers) {
        if (Same(control, p.control) && SomeoneSkates()) {
            g_pointer = &p;
        }
    }
    LoadControl_original(self, folder, control, variant, animations);
    if (g_extended) { // the game has just emptied the texts that it has no message for
        // As in hud.cpp: the message that is nothing but a Mii's name, which is our text.
        constexpr u32 kMessageMiiName = 9501;
        for (u32 i = 0; i < sizeof(kText) / 2; ++i) {
            At<u16>(g_mii, 0x68 + 2 * i) = kText[i];
        }
        g_mii[0xA4] = 1;
        At<u8*>(g_info, 0x48) = g_mii;
        LayoutUIControl_SetTextBoxMessage(At<u8*>(self, 0), kLabelName, kMessageMiiName, g_info);
    }
    g_pointer = nullptr;
}

// nw4r::lyt::Layout::Build: +0x10 the root pane. Nothing refers to the file afterwards.
HOOK(0x8007A170, bool, BuildLayout, (u8* self, const u8* file, void* resources)) {
    const Pointer* p = g_pointer;
    const u8* extended = p ? Extended(file, *p) : nullptr;
    if (!extended) {
        return BuildLayout_original(self, file, resources);
    }
    const bool built = g_extended = BuildLayout_original(self, extended, resources);
    u8* root = built ? At<u8*>(self, 0x10) : nullptr;
    u8* button = root && p == &kPointers[0] ? Pane_FindPaneByName(root, kButton, true) : nullptr;
    u8* material = button ? Pane_GetMaterial(button, 0) : nullptr;
    // Its first texture (Material +0x40): pixels +0x00, width +0x08, height +0x0A, format +0x18 (upper 4 bits).
    u8* texture = material ? At<u8*>(material, 0x40) : nullptr;
    if (texture && At<u16>(texture, 0x08) == 40 && At<u16>(texture, 0x0A) == 40 && texture[0x18] >> 4 == 5) {
        DCFlushRange(kStickIcon, sizeof(kStickIcon));
        At<const void*>(texture, 0x00) = kStickIcon;
    }
    LOG("pause screen: %s extended, stage %d, button %s\n", p->control, At<s32>(g_raceManager, 0x28), texture ? "drawn" : "as it is");
    return built;
}
