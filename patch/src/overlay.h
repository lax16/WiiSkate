#pragma once
#include "mdl.h"

// Something that is shown over a page of the game: meanwhile the page's own controls are neither drawn nor operated.
struct Overlay {
    enum Action : u32 { kSelect = 0, kBack, kStart, kUp, kDown, kLeft, kRight, kActions = 9 };
    u8* page;
    u32 manipulators; // offset of the page's ControlsManipulatorManager
    u8* canvas;       // the control of the page that is drawn as the overlay
    void (*draw)(bool wide);                      // between draw::Begin and the next control
    bool (*press)(Action action, u32 player);     // false: close it
    bool menu = false; // not in a race: there the game stretches its layouts to 16:9
};
void OpenOverlay(const Overlay& overlay);
void CloseOverlay(); // also when there is none
bool OverlayOpen();
u32 OverlayTime();   // frames since it was opened or the time was reset
void ResetOverlayTime();

// draw::Begin for the section's screen, in the font that has all letters. False: nothing can be drawn now.
bool BeginScreen(bool menu = false);

// A control's text becomes any text: the message that is nothing but a Mii's name, which is our text.
struct FreeText {
    static constexpr u32 kMessage = 9501;
    u8 info[0x100]; // MessageInfo: Mii pointers from +0x48
    u8 mii[0x100];  // +0x68 name (UTF-16), +0xA4 valid
    void Set(const char* text);
};

// UIControl: +0x04 position, scale; the same again at +0x1C.
inline void PlaceControl(u8* control, f32 y, f32 size) {
    At<f32>(control, 0x08) = At<f32>(control, 0x20) = y;
    static constexpr u32 kScales[] = {0x10, 0x14, 0x28, 0x2C};
    for (const u32 o : kScales) {
        At<f32>(control, o) *= size;
    }
}
