#include "overlay.h"

#include "draw.h"
#include "game.h"
#include "hook.h"
#include "skater.h"

extern "C" {
u32 SCGetAspectRatio(); // 1 = 16:9
void* FontMgr_GetFont(void* self, const char* name); // null: there is no such font
extern void* g_fontMgr; // Text::FontMgr*
void* SectionPad_GetControllerHolder(void* self, u32 player);
}

namespace {

Overlay g_overlay;
bool g_open;
u32 g_time;

} // namespace

void OpenOverlay(const Overlay& overlay) {
    g_overlay = overlay;
    g_open = true;
    g_time = 0;
}
void CloseOverlay() { g_open = false; }
bool OverlayOpen() { return g_open; }
u32 OverlayTime() { return g_time; }
void ResetOverlayTime() { g_time = 0; }

bool BeginScreen(bool menu) {
    const u8* section = g_sectionManager ? At<u8*>(g_sectionManager, 0) : nullptr;
    void* font = g_fontMgr ? FontMgr_GetFont(g_fontMgr, "kart_kanji_font.brfnt") : nullptr;
    if (!section || !font) {
        return false;
    }
    Mtx view = At<Mtx>(section, 0x390 + 0x04);
    if (menu && SCGetAspectRatio() == 1) {
        At<f32>(&view, 0) *= 608.0f / 832.0f; // the whole width is 608 there
    }
    draw::Begin(view, font);
    return true;
}

void FreeText::Set(const char* text) {
    u32 i = 0;
    for (; text[i] && i < 29; ++i) {
        At<u16>(mii, 0x68 + 2 * i) = static_cast<u8>(text[i]);
    }
    At<u16>(mii, 0x68 + 2 * i) = 0;
    mii[0xA4] = 1;
    At<u8*>(info, 0x48) = mii;
}

// ControlsManipulatorManager::CheckActions: active players +0x04, off +0x0C, then per player (from +0x54, 0x5C
// bytes): actions +0x08 with a virtual update, frames since each was pressed (-1 = not) +0x0C, used up +0x30.
HOOK(0x805F0E94, void, CheckActions, (u8* self)) {
    if (!g_open || self != g_overlay.page + g_overlay.manipulators) {
        CheckActions_original(self);
        return;
    }
    ++g_time;
    for (u32 p = 0; p < 5 && !self[0x0C]; ++p) {
        void* holder = At(self, 0x04) >> p & 1 ? SectionPad_GetControllerHolder(g_sectionManager + 0x34, p) : nullptr;
        if (!holder) {
            continue;
        }
        u8* player = self + 0x54 + 0x5C * p;
        At<void (*)(void*, void*)>(At<void*>(player, 0x08), 0x10)(player + 0x08, holder);
        for (u32 a = 0; a <= Overlay::kRight; ++a) {
            if (player[0x30 + a] || At<s32>(player, 0x0C + 4 * a) != 0) {
                continue;
            }
            if (!g_overlay.press(static_cast<Overlay::Action>(a), p)) {
                g_open = false;
                for (u32 u = 0; u < Overlay::kActions; ++u) {
                    player[0x30 + u] = 1; // until they are let go: Start must not end the pause as well
                }
                return;
            }
        }
    }
}

// LayoutUIControl::Draw: one pass per layer (+0x84). Its page: control group +0x64, there +0x0C.
HOOK(0x8063DB84, void, LayoutControlDraw, (u8* self, u32 layer)) {
    if (g_open) {
        const u8* group = At<u8*>(self, 0x64);
        if (group == g_overlay.page + 0x24) {
            if (self == g_overlay.canvas && layer == At(self, 0x84)) {
                if (BeginScreen(g_overlay.menu)) {
                    g_overlay.draw(SCGetAspectRatio() == 1);
                    draw::End();
                } else {
                    g_open = false;
                }
            }
            return;
        }
    }
    LayoutControlDraw_original(self, layer);
    if (layer == At(self, 0x84)) {
        DrawRaceDisplay(self);
    }
}
