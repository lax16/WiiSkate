#include "board.h"

#include "game.h"
#include "skater.h"

namespace {

enum Part : u8 { kGrip, kPaint, kMetal, kParts }; // also the UV entry

struct Mesh {
    static constexpr u32 kPositions = 84 + 80, kQuads = 76 + 72; // board + wheels
    V3 position[kPositions];
    V3 normal[kQuads];
    struct Quad {
        u8 corner[4];
        Part part;
    } quad[kQuads];
    u32 positions, quads;

    u8 Add(V3 p) {
        position[positions] = p;
        return static_cast<u8>(positions++);
    }
    // Any corner order; stored clockwise seen from `outside`, GX's front.
    void AddQuad(u8 a, u8 b, u8 c, u8 d, Part part, V3 outside) {
        const bool turn = Dot(Cross(position[b] - position[a], position[d] - position[a]), outside) > 0;
        normal[quads] = Unit(outside, {0, 1, 0});
        quad[quads++] = turn ? Quad{{a, d, c, b}, part} : Quad{{a, b, c, d}, part};
    }
};
Mesh g_mesh;

void BuildMesh(f32 scale, bool wheels) {
    Mesh& m = g_mesh;
    m.positions = m.quads = 0;
    // Enlarged about the centre of the deck's top, where the soles stay.
    const auto at = [&](f32 x, f32 y, f32 z) {
        return m.Add(V3{x * kBoardSize, kBoardTop + (y - kBoardTop) * kBoardSize, z * kBoardSize} * scale);
    };
    constexpr f32 kHalfWidth = kBoardHalfWidth, kThick = kBoardThick, kKickStart = 0.27f, kKick = 0.36397f; // tan 20
    constexpr f32 kEnd = 0.40f - kHalfWidth;
    constexpr f32 kRound[3][2] = {{0.97815f, 0.20791f}, {0.70711f, 0.70711f}, {0.25882f, 0.96593f}}; // cos, sin 12 45 75
    constexpr int kStations = 17;
    u8 tl[kStations], tr[kStations], bl[kStations], br[kStations];
    for (int i = 0; i < kStations; ++i) {
        f32 z, w = kHalfWidth;
        if (i < 3) {
            z = -kEnd - kHalfWidth * kRound[i][0], w *= kRound[i][1];
        } else if (i < 14) {
            z = -0.25f + 0.05f * static_cast<f32>(i - 3);
        } else {
            z = kEnd + kHalfWidth * kRound[16 - i][0], w *= kRound[16 - i][1];
        }
        const f32 top = kBoardTop + Max(0.0f, Abs(z) - kKickStart) * kKick;
        tl[i] = at(w, top, z), tr[i] = at(-w, top, z);
        bl[i] = at(w, top - kThick, z), br[i] = at(-w, top - kThick, z);
    }
    for (int i = 0; i + 1 < kStations; ++i) {
        const int j = i + 1;
        V3 up = Cross(m.position[tl[j]] - m.position[tl[i]], {1, 0, 0});
        up = {0, Abs(up.y), up.y < 0 ? -up.z : up.z};
        m.AddQuad(tl[i], tl[j], tr[j], tr[i], kGrip, up);
        m.AddQuad(bl[i], bl[j], br[j], br[i], kPaint, up * -1.0f);
        m.AddQuad(tl[i], tl[j], bl[j], bl[i], kPaint, {1, 0, 0});
        m.AddQuad(tr[i], tr[j], br[j], br[i], kPaint, {-1, 0, 0});
    }
    constexpr int kLast = kStations - 1;
    m.AddQuad(tl[0], tr[0], br[0], bl[0], kPaint, {0, 0.3f, -1});
    m.AddQuad(tl[kLast], tr[kLast], br[kLast], bl[kLast], kPaint, {0, 0.3f, 1});
    static const f32 kTrucks[] = {0.259f, -0.259f};
    for (const f32 z : kTrucks) {
        u8 c[8];
        for (int k = 0; k < 8; ++k) {
            c[k] = at(k & 1 ? 0.08f : -0.08f, k & 2 ? 0.003f : -0.06f, k & 4 ? z + 0.02f : z - 0.02f);
        }
        m.AddQuad(c[0], c[1], c[3], c[2], kMetal, {0, 0, -1});
        m.AddQuad(c[4], c[5], c[7], c[6], kMetal, {0, 0, 1});
        m.AddQuad(c[0], c[2], c[6], c[4], kMetal, {-1, 0, 0});
        m.AddQuad(c[1], c[3], c[7], c[5], kMetal, {1, 0, 0});
        m.AddQuad(c[0], c[1], c[5], c[4], kMetal, {0, -1, 0});
        // Skate's wheels, 54 x 35 mm, with ten sides.
        for (int side = -1; wheels && side <= 1; side += 2) {
            constexpr int kSides = 10;
            constexpr f32 kRadius = 0.027f, kAxle = -0.06f;
            const f32 out = static_cast<f32>(side);
            u8 a[kSides], b[kSides];
            V3 d[kSides];
            for (int k = 0; k < kSides; ++k) {
                const f32 angle = (static_cast<f32>(k) + 0.5f) * (6.2831853f / kSides);
                d[k] = {0, Sin(angle + 1.5707963f), Sin(angle)};
                a[k] = at(out * 0.080f, kAxle + kRadius * d[k].y, z + kRadius * d[k].z);
                b[k] = at(out * 0.115f, kAxle + kRadius * d[k].y, z + kRadius * d[k].z);
            }
            for (int k = 0; k < kSides; ++k) {
                const int j = (k + 1) % kSides;
                m.AddQuad(a[k], a[j], b[j], b[k], kMetal, d[k] + d[j]);
            }
            for (int k = 0; k + 1 < kSides / 2; ++k) { // the caps in strips
                m.AddQuad(b[k], b[k + 1], b[kSides - 2 - k], b[kSides - 1 - k], kMetal, {out, 0, 0});
                m.AddQuad(a[k], a[k + 1], a[kSides - 2 - k], a[kSides - 1 - k], kMetal, {-out, 0, 0});
            }
        }
    }
}

void BuildShadow(f32 scale) {
    Mesh& m = g_mesh;
    m.positions = m.quads = 0;
    constexpr f32 kEnd = 0.40f - kBoardHalfWidth;
    constexpr f32 kRound[3][2] = {{0.97815f, 0.20791f}, {0.70711f, 0.70711f}, {0.25882f, 0.96593f}}; // as the deck
    constexpr f32 kRim = 0.045f; // it looks out from under the deck all around
    constexpr int kStations = 6;
    u8 corner[kStations][4]; // left top, right top, left bottom, right bottom
    for (int i = 0; i < kStations; ++i) {
        const f32* round = kRound[i < 3 ? i : 5 - i];
        constexpr f32 kHalfWidth = kBoardHalfWidth + kRim;
        const f32 z = (kEnd + kHalfWidth * round[0]) * (i < 3 ? -1.0f : 1.0f), w = kHalfWidth * round[1];
        for (int k = 0; k < 4; ++k) {
            const f32 size = kBoardSize * scale;
            corner[i][k] = m.Add(V3{(k & 1 ? -w : w) * size, k & 2 ? -1.0f : 0.0f, z * size});
        }
    }
    for (int i = 0; i + 1 < kStations; ++i) {
        const u8 *a = corner[i], *b = corner[i + 1];
        m.AddQuad(a[0], b[0], b[1], a[1], kGrip, {0, 1, 0});
        m.AddQuad(a[2], b[2], b[3], a[3], kGrip, {0, -1, 0});
        m.AddQuad(a[0], b[0], b[2], a[2], kGrip, {1, 0, 0});
        m.AddQuad(a[1], b[1], b[3], a[3], kGrip, {-1, 0, 0});
    }
    const u8 *a = corner[0], *b = corner[kStations - 1];
    m.AddQuad(a[0], a[1], a[3], a[2], kGrip, {0, 0, -1});
    m.AddQuad(b[0], b[1], b[3], b[2], kGrip, {0, 0, 1});
}

// --- Vertex arrays ---

const u8* ArrayById(const Mdl0* mdl, int section, s16 id) {
    const Group* group = mdl->Section(section);
    for (u32 i = 0; id >= 0 && i < Count(group); ++i) {
        const u8* array = static_cast<const u8*>(group->Data(i));
        if (At(array, 0x10) == static_cast<u32>(id)) {
            return array;
        }
    }
    return nullptr;
}

// Checks (write = false) or writes vectors into a vertex array, in the array's own format. With
// `own` the array moves there first.
bool Store(const u8* array, int components, const V3* values, u32 n, bool write, MenuBoard* own) {
    const u32 format = At(array, 0x18), stride = At<u8>(array, 0x1D);
    const u32 size = format <= 1 ? 1 : format <= 3 ? 2 : 4;
    static const f32 kMax[] = {255, 127, 65535, 32767, 1e30f};
    static const f32 kMin[] = {0, -128, 0, -32768, -1e30f};
    if (format > 4 || stride < size * components || (!own && n > At<u16>(array, 0x1E))) {
        return false;
    }
    const f32 one = format == 4 ? 1.0f : static_cast<f32>(1u << (At<u8>(array, 0x1C) & 31));
    const bool isSigned = format & 1;
    if (write && own) {
        own->Set(const_cast<u8*>(array) + 0x08, reinterpret_cast<u32>(own->Take(n * stride)) - reinterpret_cast<u32>(array));
    }
    u8* data = const_cast<u8*>(array) + At(array, 0x08);
    for (u32 i = 0; i < n; ++i) {
        const f32 v[3] = {values[i].x, values[i].y, values[i].z};
        for (int c = 0; c < components; ++c) {
            const f32 q = v[c] * one;
            u8* to = data + i * stride + c * size;
            if (!write) {
                if (Abs(q) > kMax[format]) {
                    return false;
                }
            } else if (format == 4) {
                At<f32>(to, 0) = q;
            } else {
                const s32 r = static_cast<s32>(Clamp(q, kMin[format], kMax[format]) + (q < 0 && isSigned ? -0.5f : 0.5f));
                if (size == 1) {
                    *to = static_cast<u8>(r);
                } else {
                    At<u16>(to, 0) = static_cast<u16>(r);
                }
            }
        }
    }
    if (write) {
        DCFlushRange(data, n * stride);
    }
    return true;
}

// Vertex colours would darken the board: all its vertices use the brightest entry.
u32 BrightestColour(const u8* array) {
    if (!array) {
        return 0;
    }
    const u32 format = At(array, 0x18), stride = At<u8>(array, 0x1C), n = At<u16>(array, 0x1E);
    const u8* p = array + At(array, 0x08);
    u32 best = 0, most = 0;
    for (u32 i = 0; i < n; ++i, p += stride) {
        const u32 s = p[0] << 8 | p[1];
        u32 sum;
        switch (format) {
        case 0: sum = (s >> 11) * 8 + (s >> 5 & 63) * 4 + (s & 31) * 8; break;
        case 3: sum = (s >> 12) + (s >> 8 & 15) + (s >> 4 & 15); break;
        case 4: {
            const u32 c = s << 8 | p[2];
            sum = (c >> 18) + (c >> 12 & 63) + (c >> 6 & 63);
            break;
        }
        default: sum = p[0] + p[1] + p[2]; break;
        }
        if (sum > most) {
            most = sum, best = i;
        }
    }
    return best;
}

// --- Colours: three texels of the kart's own texture ---

struct Rgb {
    s32 r, g, b;
    bool solid;
};
Rgb From565(u32 c) {
    return {static_cast<s32>((c >> 11 & 31) * 255 / 31), static_cast<s32>((c >> 5 & 63) * 255 / 63),
            static_cast<s32>((c & 31) * 255 / 31), true};
}
bool Readable(u32 format) { return format <= 6 || format == 14; }

Rgb Texel(const u8* data, u32 width, u32 format, u32 x, u32 y) {
    if (format == 14) { // CMPR: 8x8 blocks of four DXT1 blocks
        const u8* p = data + ((y / 8) * ((width + 7) / 8) + x / 8) * 32 + ((y >> 2 & 1) * 2 + (x >> 2 & 1)) * 8;
        const u32 c0 = At<u16>(p, 0), c1 = At<u16>(p, 2);
        const u32 k = At(p, 4) >> (30 - 2 * ((y & 3) * 4 + (x & 3))) & 3;
        const Rgb a = From565(c0), b = From565(c1);
        if (k < 2) {
            return k ? b : a;
        }
        if (c0 <= c1) {
            return {(a.r + b.r) / 2, (a.g + b.g) / 2, (a.b + b.b) / 2, k == 2};
        }
        const s32 p2 = k == 2 ? 2 : 1, q = 3 - p2;
        return {(p2 * a.r + q * b.r) / 3, (p2 * a.g + q * b.g) / 3, (p2 * a.b + q * b.b) / 3, true};
    }
    const u32 bw = format <= 2 ? 8 : 4, bh = format == 0 ? 8 : 4, bytes = format == 6 ? 64 : 32;
    const u8* p = data + ((y / bh) * ((width + bw - 1) / bw) + x / bw) * bytes;
    const u32 i = (y % bh) * bw + x % bw;
    const auto grey = [](s32 v, bool solid) { return Rgb{v, v, v, solid}; };
    switch (format) {
    case 0: return grey((p[i / 2] >> (i & 1 ? 0 : 4) & 15) * 17, true);
    case 1: return grey(p[i], true);
    case 2: return grey((p[i] & 15) * 17, p[i] >> 4 > 11);
    case 3: return grey(p[2 * i + 1], p[2 * i] >= 200);
    case 4: return From565(At<u16>(p, 2 * i));
    case 5: {
        const u32 v = At<u16>(p, 2 * i);
        if (v & 0x8000) {
            return {static_cast<s32>((v >> 10 & 31) * 255 / 31), static_cast<s32>((v >> 5 & 31) * 255 / 31),
                    static_cast<s32>((v & 31) * 255 / 31), true};
        }
        return {static_cast<s32>((v >> 8 & 15) * 17), static_cast<s32>((v >> 4 & 15) * 17),
                static_cast<s32>((v & 15) * 17), (v >> 12 & 7) > 5};
    }
    default: return {p[2 * i + 1], p[32 + 2 * i], p[33 + 2 * i], p[2 * i] >= 200};
    }
}

// The largest texture of the object's material (TEX0), or null.
const u8* TextureOf(const Mdl0* mdl, u32 object) {
    s32 material = -1;
    const Group* defs = mdl->Section(Mdl0::kDefinitions);
    for (u32 i = 0; i < Count(defs) && material < 0; ++i) {
        if (!Same(defs->Name(i), "DrawOpa") && !Same(defs->Name(i), "DrawXlu")) {
            continue;
        }
        for (const u8* p = static_cast<const u8*>(defs->Data(i)); *p == 4; p += 8) {
            if (static_cast<u32>(p[3] << 8 | p[4]) == object) {
                material = p[1] << 8 | p[2];
                break;
            }
        }
    }
    const void* wanted = nullptr;
    const Group* materials = mdl->Section(Mdl0::kMaterials);
    for (u32 i = 0; i < Count(materials); ++i) {
        if (At<s32>(materials->Data(i), 0x0C) == material) {
            wanted = materials->Data(i);
        }
    }
    const u8* brres = mdl->Brres();
    const Group* folders = reinterpret_cast<const Group*>(brres + At<u16>(brres, 0x0C) + 8);
    const Group* textures = nullptr;
    for (u32 i = 0; i < Count(folders); ++i) {
        if (Same(folders->Name(i), "Textures(NW4R)")) {
            textures = static_cast<const Group*>(folders->Data(i));
        }
    }
    const u8* best = nullptr;
    u32 most = 0;
    const Group* links = mdl->Section(Mdl0::kTextureLinks);
    for (u32 i = 0; textures && i < Count(links); ++i) {
        const u8* link = static_cast<const u8*>(links->Data(i));
        bool used = !wanted;
        for (u32 k = 0; k < At(link, 0) && k < 64; ++k) {
            used |= link + At<s32>(link, 4 + 8 * k) == wanted;
        }
        for (u32 t = 0; used && t < Count(textures); ++t) {
            const u8* tex = static_cast<const u8*>(textures->Data(t));
            const u32 size = At<u16>(tex, 0x1C) * At<u16>(tex, 0x1E);
            if (size > most && Same(textures->Name(t), links->Name(i))) {
                most = size, best = tex;
            }
        }
    }
    return best;
}

// Dark for the grip tape, saturated (the kart's paint) for the underside, light grey for the trucks;
// each in the middle of an even patch, so filtering keeps the colour.
void PickTexels(const u8* tex, V3 (&uv)[kParts]) {
    for (V3& v : uv) {
        v = {0.5f, 0.5f, 0};
    }
    if (!tex || !Readable(At(tex, 0x20))) {
        return;
    }
    const u32 w = At<u16>(tex, 0x1C), h = At<u16>(tex, 0x1E), format = At(tex, 0x20);
    const u8* data = tex + At(tex, 0x10);
    s32 best[kParts] = {-0x7FFFFFFF, -0x7FFFFFFF, -0x7FFFFFFF};
    Rgb picked[kParts] = {};
    const u32 step = w * h > 0x4000 ? 2 : 1;
    for (u32 y = 1; y + 1 < h; y += step) {
        for (u32 x = 1; x + 1 < w; x += step) {
            const Rgb c = Texel(data, w, format, x, y);
            if (!c.solid) {
                continue;
            }
            const auto near = [&](u32 ox, u32 oy) {
                const Rgb o = Texel(data, w, format, ox, oy);
                const auto close = [](s32 a, s32 b) { return a - b <= 20 && b - a <= 20; };
                return close(o.r, c.r) && close(o.g, c.g) && close(o.b, c.b);
            };
            const s32 light = (77 * c.r + 151 * c.g + 28 * c.b) >> 8;
            const s32 high = c.r > c.g ? (c.r > c.b ? c.r : c.b) : (c.g > c.b ? c.g : c.b);
            const s32 low = c.r < c.g ? (c.r < c.b ? c.r : c.b) : (c.g < c.b ? c.g : c.b);
            const s32 vivid = high - low, off = light > 170 ? light - 170 : 170 - light;
            const s32 score[kParts] = {-light, light > 50 ? 5 * vivid + light : -0x7FFFFFFF, -off - 2 * vivid};
            if (score[0] <= best[0] && score[1] <= best[1] && score[2] <= best[2]) {
                continue;
            }
            if (!near(x - 1, y) || !near(x + 1, y) || !near(x, y - 1) || !near(x, y + 1)) {
                continue;
            }
            for (int k = 0; k < kParts; ++k) {
                if (score[k] > best[k]) {
                    best[k] = score[k];
                    picked[k] = c;
                    uv[k] = {(static_cast<f32>(x) + 0.5f) / static_cast<f32>(w), (static_cast<f32>(y) + 0.5f) / static_cast<f32>(h), 0};
                }
            }
        }
    }
    for ([[maybe_unused]] const Rgb& c : picked) {
        LOG("board colour %02x%02x%02x (texture %ux%u, format %u)\n", c.r, c.g, c.b, w, h, format);
    }
}

// --- Objects ---

u8* DisplayList(const u8* object) { return const_cast<u8*>(object) + 0x24 + At(object, 0x2C); }

void Blank(const u8* object) {
    u8* dl = DisplayList(object);
    const u32 size = At(object, 0x24);
    for (u32 i = 0; i < size; ++i) {
        dl[i] = 0; // GX no-op
    }
    DCFlushRange(dl, size);
}

// The object uses the display list `dl` (a multiple of 32 bytes).
void PointTo(const u8* object, const u8* dl, u32 size, MenuBoard& own) {
    u8* tag = const_cast<u8*>(object) + 0x24; // buffer size, used size, offset
    own.Set(tag, size);
    own.Set(tag + 4, size);
    own.Set(tag + 8, reinterpret_cast<u32>(dl) - reinterpret_cast<u32>(tag));
}

// Replaces the object's geometry with the mesh. False (nothing written) if it does not fit.
// With `own` everything written goes there.
bool Fill(const Mdl0* mdl, const u8* object, MenuBoard* own) {
    const Mesh& mesh = g_mesh;
    const u32 low = At(object, 0x0C), high = At(object, 0x10);
    // Position, normal, colours 0-1, UVs 0-7. 0 none, 1 direct, 2 / 3 = 8 / 16-bit index.
    u32 mode[12] = {low >> 9 & 3, low >> 11 & 3, low >> 13 & 3, low >> 15 & 3};
    for (int t = 0; t < 8; ++t) {
        mode[4 + t] = high >> (2 * t) & 3;
    }
    if (mode[0] < 2) {
        return false;
    }
    for (const u32 m : mode) {
        if (m == 1) {
            return false;
        }
    }
    u8* dl = DisplayList(object);
    u32 room = At(object, 0x24);
    // Skinned objects first load the matrices of their first primitives: kept.
    u32 prefix = 0;
    while (prefix < room && !(dl[prefix] & 0x80)) {
        switch (dl[prefix]) {
        case 0x00: case 0x48: prefix += 1; break;
        case 0x08: prefix += 6; break;
        case 0x10: prefix += 5 + 4 * ((dl[prefix + 1] << 8 | dl[prefix + 2]) + 1); break;
        case 0x20: case 0x28: case 0x30: case 0x38: case 0x61: prefix += 5; break;
        default: return false;
        }
    }
    if (prefix >= room) {
        return false;
    }
    const u8 vertexFormat = dl[prefix] & 7;
    u8 direct[9]; // matrix indices of skinned vertices: those of the first one
    u32 directs = 0;
    for (u32 b = 0; b < 9; ++b) {
        if (low >> b & 1) {
            direct[directs] = dl[prefix + 3 + directs];
            ++directs;
        }
    }
    u32 vertex = directs;
    for (const u32 m : mode) {
        vertex += m ? m - 1 : 0;
    }
    const u32 needed = prefix + 3 + mesh.quads * 4 * vertex;
    if (!own && needed > room) {
        return false;
    }
    const auto id = [&](int i) { return At<s16>(object, 0x48 + 2 * i); };
    const u8* positions = ArrayById(mdl, Mdl0::kPositions, id(0));
    const u8* normals = mode[1] ? ArrayById(mdl, Mdl0::kNormals, id(1)) : nullptr;
    if (!positions || (mode[1] && !normals)) {
        return false;
    }
    const int components = At(positions, 0x14) ? 3 : 2;
    if (!Store(positions, components, mesh.position, mesh.positions, false, own) ||
        (normals && !Store(normals, 3, mesh.normal, mesh.quads, false, own))) {
        return false;
    }
    V3 uv[kParts];
    if (mode[4]) {
        PickTexels(TextureOf(mdl, At(object, 0x3C)), uv);
    } else {
        for (V3& v : uv) {
            v = {0.5f, 0.5f, 0};
        }
    }
    const u8* uvs[8] = {};
    for (int t = 0; t < 8; ++t) {
        if (mode[4 + t]) {
            uvs[t] = ArrayById(mdl, Mdl0::kUvs, id(4 + t));
            if (!uvs[t] || !Store(uvs[t], 2, uv, kParts, false, own)) {
                return false;
            }
        }
    }
    const u32 colour[2] = {mode[2] ? BrightestColour(ArrayById(mdl, Mdl0::kColours, id(2))) : 0,
                           mode[3] ? BrightestColour(ArrayById(mdl, Mdl0::kColours, id(3))) : 0};

    if (own) {
        const auto stored = [](const u8* array, u32 n) { return array ? (n * At<u8>(array, 0x1D) + 31) & ~31u : 0; };
        room = (needed + 31) & ~31u;
        u32 total = room + stored(positions, mesh.positions) + stored(normals, mesh.quads);
        for (const u8* array : uvs) {
            total += stored(array, kParts);
        }
        if (!own->Room(total)) {
            LOG("the menu board needs %u bytes\n", total);
            return false;
        }
        u8* to = own->Take(room);
        for (u32 i = 0; i < prefix; ++i) {
            to[i] = dl[i];
        }
        dl = to;
        PointTo(object, dl, room, *own);
    }
    Store(positions, components, mesh.position, mesh.positions, true, own);
    if (normals) {
        Store(normals, 3, mesh.normal, mesh.quads, true, own);
    }
    for (const u8* array : uvs) {
        if (array) {
            Store(array, 2, uv, kParts, true, own);
        }
    }
    if (own) {
        own->Use(object);
    }
    u8* p = dl + prefix;
    const u32 vertices = mesh.quads * 4;
    *p++ = 0x80 | vertexFormat; // GX_QUADS
    *p++ = static_cast<u8>(vertices >> 8);
    *p++ = static_cast<u8>(vertices);
    for (u32 q = 0; q < mesh.quads; ++q) {
        for (const u8 corner : mesh.quad[q].corner) {
            for (u32 i = 0; i < directs; ++i) {
                *p++ = direct[i];
            }
            for (int i = 0; i < 12; ++i) {
                const u32 index = i == 0 ? corner : i == 1 ? q : i < 4 ? colour[i - 2] : mesh.quad[q].part;
                if (mode[i] == 3) {
                    *p++ = static_cast<u8>(index >> 8);
                }
                if (mode[i]) {
                    *p++ = static_cast<u8>(index);
                }
            }
        }
    }
    while (p < dl + room) {
        *p++ = 0;
    }
    DCFlushRange(dl, room);
    return true;
}

alignas(32) const u8 kNothing[32] = {}; // a display list of no-ops

// The largest object the mesh fits into becomes the board, the others become invisible.
BoardModel Rebuild(Mdl0* body, MenuBoard* own) {
    const Group* objects = body->Section(Mdl0::kObjects);
    const auto skinned = [&](u32 i) { return At<s32>(objects->Data(i), 0x08) < 0; };
    // Rigid objects first, then those with the most room.
    u32 tried = 0;
    for (u32 round = 0; round < Count(objects) && round < 32; ++round) {
        s32 next = -1;
        for (u32 i = 0; i < Count(objects) && i < 32; ++i) {
            if (tried >> i & 1) {
                continue;
            }
            if (next < 0 || (skinned(i) != skinned(next) ? !skinned(i)
                                                         : At(objects->Data(i), 0x24) > At(objects->Data(next), 0x24))) {
                next = static_cast<s32>(i);
            }
        }
        tried |= 1u << next;
        if (Fill(body, static_cast<const u8*>(objects->Data(next)), own)) {
            for (u32 i = 0; i < Count(objects); ++i) {
                if (i != static_cast<u32>(next)) {
                    const u8* other = static_cast<const u8*>(objects->Data(i));
                    if (own) {
                        PointTo(other, kNothing, sizeof(kNothing), *own);
                    } else {
                        Blank(other);
                    }
                }
            }
            OSReport("[skate] board built in %s%s\n", objects->Name(next), skinned(next) ? " (skinned)" : "");
            return {true, skinned(next)};
        }
    }
    OSReport("[skate] no room for the board in this kart model\n");
    return {false, false};
}

} // namespace

BoardModel MakeBoard(Mdl0* body, f32 scale) {
    BuildMesh(scale, false);
    return Rebuild(body, nullptr);
}

bool MakeShadow(Mdl0* shadow, f32 scale) {
    const Group* objects = shadow->Section(Mdl0::kObjects);
    if (Count(objects) != 1) {
        return false;
    }
    BuildShadow(scale); // the game draws it without regard to its bone
    return Fill(shadow, static_cast<const u8*>(objects->Data(0)), nullptr);
}

u8* MenuBoard::Take(u32 size) {
    u8* p = m_data + m_used;
    m_used += (size + 31) & ~31u;
    return p;
}

void MenuBoard::Set(void* at, u32 value) {
    if (m_changes < kChanges) {
        u32* word = static_cast<u32*>(at);
        m_change[m_changes++] = {word, *word, value};
        *word = value;
    }
}

void MenuBoard::Use(const void* object) {
    m_object = const_cast<void*>(object);
    ResShp_Init(&m_object);
}

bool MenuBoard::Make(Mdl0* model, f32 scale) {
    m_model = model;
    m_used = m_changes = 0;
    m_object = nullptr;
    V3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    const Group* group = model->Section(Mdl0::kPositions);
    for (u32 g = 0; g < Count(group); ++g) {
        const u8* array = static_cast<const u8*>(group->Data(g));
        const u8* p = array + At(array, 0x08);
        for (u32 i = 0; At(array, 0x14) == 1 && At(array, 0x18) == 4 && i < At<u16>(array, 0x1E); ++i) { // xyz, f32
            const V3 v = At<V3>(p, i * At<u8>(array, 0x1D));
            lo = {Min(lo.x, v.x), Min(lo.y, v.y), Min(lo.z, v.z)};
            hi = {Max(hi.x, v.x), Max(hi.y, v.y), Max(hi.z, v.z)};
        }
    }
    m_centre = (lo + hi) * 0.5f;
    m_size = hi - lo;
    // Each object takes three changes; the arrays a few more.
    m_ok = lo.x < hi.x && Count(model->Section(Mdl0::kObjects)) * 3 + 10 <= kChanges;
    if (m_ok) {
        BuildMesh(scale, true);
        const BoardModel made = Rebuild(model, this);
        m_ok = made.ok;
        m_skinned = made.skinned;
        LOG("the menu board takes %u bytes, %u changes\n", m_used, m_changes);
    }
    if (!m_ok && m_changes == 0) { // to recognise the model by
        Set(&At(model, 0x04), At(model, 0x04));
    }
    return m_ok;
}

bool MenuBoard::Loaded() const {
    for (u32 i = 0; m_model && i < m_changes; ++i) {
        if (*m_change[i].at != m_change[i].after) {
            return false;
        }
    }
    return m_model != nullptr;
}

void MenuBoard::Undo() {
    if (Loaded()) {
        for (u32 i = m_changes; i-- > 0;) {
            *m_change[i].at = m_change[i].before;
        }
        if (m_object) {
            ResShp_Init(&m_object);
        }
    }
    m_model = nullptr;
}

void PlaceBoard(ScnMdl* body, const Mtx& deck, bool skinned) {
    const Mdl0* model = body->Model();
    for (u32 i = 0; i < Count(model->Section(Mdl0::kBones)); ++i) {
        const BoneData* bone = model->Bone(i);
        // Skinning applies the inverse bind matrix.
        body->World()[bone->MatrixId()] = skinned ? deck * bone->Bind() : deck;
    }
}

Tire MeasureTire(const Mdl0* model) {
    Tire t{0, 0};
    const Group* group = model->Section(Mdl0::kPositions);
    for (u32 g = 0; g < Count(group); ++g) {
        const u8* array = static_cast<const u8*>(group->Data(g));
        const u32 format = At(array, 0x18), stride = At<u8>(array, 0x1D);
        if (format != 3 && format != 4) {
            continue;
        }
        const f32 one = 1.0f / static_cast<f32>(1u << (At<u8>(array, 0x1C) & 31));
        const u8* p = array + At(array, 0x08);
        for (u32 i = 0; i < At<u16>(array, 0x1E); ++i, p += stride) {
            const V3 v = format == 4 ? At<V3>(p, 0) : V3{At<s16>(p, 0) * one, At<s16>(p, 2) * one, At<s16>(p, 4) * one};
            t.radius = Max(t.radius, Sqrt(v.y * v.y + v.z * v.z));
            t.halfWidth = Max(t.halfWidth, Abs(v.x));
        }
    }
    return t;
}
