#pragma once
#include "math.h"

// Shapes and text in a layout's space (y up, from the middle of the screen), drawn directly with GX.
namespace draw {

struct Colour {
    u8 r, g, b, a;
};

// Between two controls of a layout: `view` is the screen's own matrix (nw4r::lyt::DrawInfo +0x04), `font` one
// of the game's (nw4r::ut::Font).
void Begin(const Mtx& view, void* font);
// Always afterwards: what the game sets only once a frame, before all its layouts.
void End();

void Box(f32 left, f32 bottom, f32 right, f32 top, Colour c);
void Disc(f32 x, f32 y, f32 radius, Colour c);
void Ring(f32 x, f32 y, f32 radius, f32 width, Colour c);
void Line(f32 x0, f32 y0, f32 x1, f32 y1, f32 width, Colour c);
void Triangle(V3 a, V3 b, V3 c, Colour colour);

// `height`: of a capital letter, about. C: char or u16. Text ends at 0 or after `most` letters.
template <typename C> f32 Width(const C* text, f32 height, u32 most = ~0u);
template <typename C> void Text(const C* text, f32 x, f32 baseline, f32 height, Colour c, u32 most = ~0u);
// Broken at spaces to fit `width`.
void Paragraph(const char* text, f32 x, f32 baseline, f32 height, f32 width, f32 lineFeed, Colour c);

} // namespace draw
