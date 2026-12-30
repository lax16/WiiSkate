#include "draw.h"

#include "mdl.h"

struct GXTexObj {
    u32 words[8];
};
extern "C" {
void GXSetVtxDesc(u32 attribute, u32 type);
void GXClearVtxDesc();
void GXSetVtxAttrFmt(u32 format, u32 attribute, u32 count, u32 type, u32 fraction);
void GXSetTexCoordGen2(u32 coord, u32 function, u32 source, u32 matrix, u32 normalize, u32 postMatrix);
void GXSetNumTexGens(u32 count);
void GXBegin(u32 primitive, u32 format, u32 vertices);
void GXSetCullMode(u32 mode);
void GXSetNumChans(u32 count);
void GXSetChanCtrl(u32 channel, u32 lit, u32 ambient, u32 material, u32 lights, u32 diffuse, u32 attenuation);
void GXInitTexObj(GXTexObj* to, const void* image, u32 width, u32 height, u32 format, u32 wrapS, u32 wrapT, u32 mipmap);
void GXLoadTexObj(const GXTexObj* object, u32 map);
void GXSetNumIndStages(u32 count);
void GXSetTevDirect(u32 stage);
void GXSetTevOp(u32 stage, u32 mode);
void GXSetTevColorIn(u32 stage, u32 a, u32 b, u32 c, u32 d);
void GXSetTevAlphaIn(u32 stage, u32 a, u32 b, u32 c, u32 d);
void GXSetTevColorOp(u32 stage, u32 op, u32 bias, u32 scale, u32 clamp, u32 out);
void GXSetTevAlphaOp(u32 stage, u32 op, u32 bias, u32 scale, u32 clamp, u32 out);
void GXSetTevSwapMode(u32 stage, u32 rasTable, u32 texTable);
void GXSetTevSwapModeTable(u32 table, u32 r, u32 g, u32 b, u32 a);
void GXSetAlphaCompare(u32 compare0, u32 reference0, u32 op, u32 compare1, u32 reference1);
void GXSetTevOrder(u32 stage, u32 coord, u32 map, u32 colour);
void GXSetNumTevStages(u32 count);
void GXSetBlendMode(u32 type, u32 source, u32 destination, u32 op);
void GXSetZMode(u32 compare, u32 function, u32 update);
void GXLoadPosMtxImm(const Mtx* matrix, u32 slot);
void GXSetCurrentMtx(u32 slot);
}

namespace draw {
namespace {

enum : u32 { kPosition = 9, kColour0 = 11, kTexture0 = 13, kDirect = 1, kFloat = 4, kRgba8 = 5 };
enum : u32 { kQuads = 0x80, kTriangles = 0x90 };
constexpr u32 kFormat = 6;

void* g_font;
bool g_textured;          // set up for text
const void* g_sheet;      // the texture that is loaded

// The graphics FIFO. In assembly: clang 19 drops one of two volatile writes of neighbouring floats there.
void Put(f32 value) { asm volatile("stfs %0, -0x8000(%1)" : : "f"(value), "b"(0xCC010000) : "memory"); }
void Put(Colour c) {
    const u32 value = static_cast<u32>(c.r) << 24 | c.g << 16 | c.b << 8 | c.a;
    asm volatile("stw %0, -0x8000(%1)" : : "r"(value), "b"(0xCC010000) : "memory");
}
void Vertex(f32 x, f32 y, Colour c) {
    Put(x), Put(y);
    Put(c);
}

void SetUp(bool textured) {
    if (g_textured == textured) {
        return;
    }
    g_textured = textured;
    GXClearVtxDesc();
    GXSetVtxDesc(kPosition, kDirect);
    GXSetVtxDesc(kColour0, kDirect);
    GXSetVtxAttrFmt(kFormat, kPosition, 0, kFloat, 0); // x, y
    GXSetVtxAttrFmt(kFormat, kColour0, 1, kRgba8, 0);
    if (!textured) {
        GXSetNumTexGens(0);
        GXSetTevOrder(0, 0xFF, 0xFF, 4);
        GXSetTevOp(0, 4); // the vertex's colour
        return;
    }
    GXSetVtxDesc(kTexture0, kDirect);
    GXSetVtxAttrFmt(kFormat, kTexture0, 1, kFloat, 0); // s, t
    GXSetNumTexGens(1);
    GXSetTexCoordGen2(0, 1, 4, 60, 0, 125);
    GXSetTevOrder(0, 0, 0, 4);
    // Colour and alpha: texture x vertex. The font's letters are white with a black outline.
    GXSetTevColorIn(0, 15, 10, 8, 15);
    GXSetTevAlphaIn(0, 7, 5, 4, 7);
    GXSetTevColorOp(0, 0, 0, 0, 1, 0);
    GXSetTevAlphaOp(0, 0, 0, 0, 1, 0);
}

Colour Clear(Colour c) { return {c.r, c.g, c.b, 0}; }

// A strip between two lines of points, each with its own colour.
struct Edge {
    f32 x0, y0, x1, y1;
};
void Strip(const Edge& a, Colour ca, const Edge& b, Colour cb) {
    Vertex(a.x0, a.y0, ca);
    Vertex(a.x1, a.y1, ca);
    Vertex(b.x1, b.y1, cb);
    Vertex(b.x0, b.y0, cb);
}

constexpr f32 kSoft = 0.8f; // width of the faded edges, instead of antialiasing
constexpr u32 kSides = 32;

struct Circle {
    f32 x[kSides + 1], y[kSides + 1];
};
const Circle& UnitCircle() {
    static Circle circle;
    static bool made;
    if (!made) {
        made = true;
        for (u32 i = 0; i <= kSides; ++i) {
            const f32 angle = 6.2831853f * static_cast<f32>(i) / kSides;
            circle.x[i] = Sin(angle + 1.5707963f);
            circle.y[i] = Sin(angle);
        }
    }
    return circle;
}

// nw4r::ut::Font: its virtual functions by offset, and Glyph.
struct Glyph {
    const void* image;
    s8 left;
    u8 width;
    s8 advance;
    u8 height;
    u32 format;
    u16 imageWidth, imageHeight, x, y;
};
static_assert(sizeof(Glyph) == 20);
template <typename Result, typename... Arguments>
Result Call(u32 function, Arguments... arguments) {
    return At<Result (*)(void*, Arguments...)>(At<void*>(g_font, 0), function)(g_font, arguments...);
}
Glyph GlyphOf(u16 letter) {
    Glyph g;
    Call<void, Glyph*, u16>(0x50, &g, letter);
    return g;
}
f32 ScaleFor(f32 height) {
    const s32 ascent = Call<s32>(0x24); // the baseline from the top of a letter's cell
    return height / (0.72f * static_cast<f32>(ascent > 0 ? ascent : 40));
}

} // namespace

void Begin(const Mtx& view, void* font) {
    g_font = font;
    g_sheet = nullptr;
    g_textured = true; // so that SetUp runs
    GXLoadPosMtxImm(&view, 0);
    GXSetCurrentMtx(0);
    GXSetCullMode(0);
    GXSetZMode(0, 7, 0);
    GXSetBlendMode(1, 4, 5, 3); // by the source's alpha
    GXSetAlphaCompare(7, 0, 0, 7, 0);
    GXSetNumChans(1);
    GXSetChanCtrl(4, 0, 0, 1, 0, 0, 2); // colour and alpha from the vertices
    GXSetNumIndStages(0);
    GXSetTevDirect(0);
    GXSetTevSwapModeTable(0, 0, 1, 2, 3);
    GXSetTevSwapMode(0, 0, 0);
    GXSetNumTevStages(1);
    SetUp(false);
}

void End() { // as in Section::Draw; the rest every material of a layout sets itself
    GXSetZMode(1, 3, 1);
    GXSetCullMode(2);
}

void Box(f32 left, f32 bottom, f32 right, f32 top, Colour c) {
    SetUp(false);
    GXBegin(kQuads, kFormat, 4);
    Strip({left, bottom, right, bottom}, c, {left, top, right, top}, c);
}

void Triangle(V3 a, V3 b, V3 c, Colour colour) {
    SetUp(false);
    GXBegin(kTriangles, kFormat, 3);
    Vertex(a.x, a.y, colour);
    Vertex(b.x, b.y, colour);
    Vertex(c.x, c.y, colour);
}

void Ring(f32 x, f32 y, f32 radius, f32 width, Colour c) {
    SetUp(false);
    const Circle& u = UnitCircle();
    const f32 inside = Max(radius - 0.5f * width, 0.0f), outside = radius + 0.5f * width;
    const f32 r[] = {Max(inside - kSoft, 0.0f), inside, outside, outside + kSoft};
    const Colour colours[] = {Clear(c), c, c, Clear(c)};
    GXBegin(kQuads, kFormat, 3 * 4 * kSides);
    for (u32 k = 0; k < 3; ++k) {
        for (u32 i = 0; i < kSides; ++i) {
            const auto edge = [&](f32 q) { return Edge{x + q * u.x[i], y + q * u.y[i], x + q * u.x[i + 1], y + q * u.y[i + 1]}; };
            Strip(edge(r[k]), colours[k], edge(r[k + 1]), colours[k + 1]);
        }
    }
}

void Disc(f32 x, f32 y, f32 radius, Colour c) {
    Ring(x, y, 0.5f * radius, radius, c);
}

void Line(f32 x0, f32 y0, f32 x1, f32 y1, f32 width, Colour c) {
    SetUp(false);
    const V3 along = Unit({x1 - x0, y1 - y0, 0}, {1, 0, 0});
    const auto edge = [&](f32 side) {
        const f32 x = -along.y * side, y = along.x * side;
        return Edge{x0 + x, y0 + y, x1 + x, y1 + y};
    };
    const f32 w = 0.5f * width;
    GXBegin(kQuads, kFormat, 12);
    Strip(edge(-w - kSoft), Clear(c), edge(-w), c);
    Strip(edge(-w), c, edge(w), c);
    Strip(edge(w), c, edge(w + kSoft), Clear(c));
}

template <typename C>
f32 Width(const C* text, f32 height, u32 most) {
    f32 width = 0;
    for (; *text && most; ++text, --most) {
        width += static_cast<f32>(Call<s32, u16>(0x48, static_cast<u16>(*text)));
    }
    return width * ScaleFor(height);
}

template <typename C>
void Text(const C* text, f32 x, f32 baseline, f32 height, Colour c, u32 most) {
    SetUp(true);
    const f32 scale = ScaleFor(height);
    const f32 top = baseline + scale * static_cast<f32>(Call<s32>(0x24));
    for (; *text && most; ++text, --most) {
        const Glyph g = GlyphOf(static_cast<u16>(*text));
        if (*text != ' ' && g.width && g.image && g.imageWidth && g.imageHeight) {
            if (g_sheet != g.image) {
                g_sheet = g.image;
                GXTexObj texture;
                GXInitTexObj(&texture, g.image, g.imageWidth, g.imageHeight, g.format, 0, 0, 0);
                GXLoadTexObj(&texture, 0);
            }
            const f32 left = x + scale * g.left, right = left + scale * g.width, bottom = top - scale * g.height;
            const f32 u = 1.0f / g.imageWidth, v = 1.0f / g.imageHeight;
            const f32 s0 = u * g.x, s1 = u * (g.x + g.width), t0 = v * g.y, t1 = v * (g.y + g.height);
            GXBegin(kQuads, kFormat, 4);
            Vertex(left, top, c), Put(s0), Put(t0);
            Vertex(right, top, c), Put(s1), Put(t0);
            Vertex(right, bottom, c), Put(s1), Put(t1);
            Vertex(left, bottom, c), Put(s0), Put(t1);
        }
        x += scale * g.advance;
    }
}

template f32 Width(const char*, f32, u32);
template f32 Width(const u16*, f32, u32);
template void Text(const char*, f32, f32, f32, Colour, u32);
template void Text(const u16*, f32, f32, f32, Colour, u32);

void Paragraph(const char* text, f32 x, f32 baseline, f32 height, f32 width, f32 lineFeed, Colour c) {
    while (*text) {
        u32 fits = 0, n = 0;
        for (;;) { // word by word
            while (text[n] && text[n] != ' ') ++n;
            if (fits && Width(text, height, n) > width) {
                break;
            }
            fits = n;
            if (!text[n]) {
                break;
            }
            ++n;
        }
        Text(text, x, baseline, height, c, fits);
        text += fits;
        while (*text == ' ') ++text;
        baseline -= lineFeed;
    }
}

} // namespace draw
