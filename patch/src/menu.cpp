// The Standard Karts look like what they are in the vehicle menu, a skateboard: name, button
// picture and 3D preview with the character standing on it. A port of the PC version's
// menu_board.cpp, which documents the game's structures. Only where picking one means skating:
// single and multiplayer, Grand Prix and VS; Time Trials and online show the kart, and in battle the
// skateboard is a vehicle of its own (battle.cpp). The mode
// can change without a reload, so everything is undone when it no longer applies.
#include "board.h"
#include "board_icon.h"
#include "game.h"
#include "hook.h"
#include "menu.h"
#include "rig.h"
#include "skater.h"

extern "C" {
u8* Layout_FindPane(void* layout, const char* name);
u8* Pane_GetMaterial(u8* pane, u32 index);
}

namespace {

bool MenuShowsSkateboard() {
    const u8* section = g_sectionManager ? At<u8*>(g_sectionManager, 0) : nullptr;
    if (!g_racedata || !section || !ClipsValid()) {
        return false;
    }
    const u32 id = At(section, 0);
    return ((id >= 0x48 && id <= 0x4D) || id == 0x54) && ModeHasSkateboards(g_racedata + 0xC10);
}

bool InBattle() { return At(g_racedata, 0xC10 + 0xB50) == 3; }

// --- Name ---

// Messages in Common.bmg: Standard Kart S, M, L; and in battle, for the red and the blue team.
struct Range {
    u32 first, count;
};
constexpr Range kNames[] = {{0x238C, 3}, {9118, 6}};
constexpr u32 kAllNames = 9;
constexpr char16_t kText[] = u"Skateboard";

struct Names {
    const u8* texts;
    u32 before[kAllNames];
};
Names g_names[4]; // message files changed so far
u32 g_nextNames;

// BMGHolder: INF1 +0x04 (u16 count, entries of 8 from +8: text offset), DAT1 +0x08 (texts), MID1
// +0x10 (u16 count, sorted ids from +8). The entries point to the text here.
void UpdateNames(const u8* holder, bool want) {
    u8* info = At<u8*>(holder, 0x04);
    const u8* texts = At<u8*>(holder, 0x08);
    const u8* ids = At<u8*>(holder, 0x10);
    if (!IsPointer(info) || !IsPointer(texts) || !IsPointer(ids)) {
        return;
    }
    const u32 count = At<u16>(ids, 0);
    const u32 ours = reinterpret_cast<u32>(kText) - reinterpret_cast<u32>(texts);
    u32* entries[kAllNames];
    u32 found = 0;
    for (const Range& range : kNames) {
        u32 first = 0, end = count;
        while (first < end) {
            const u32 middle = (first + end) / 2;
            if (At(ids, 8 + 4 * middle) < range.first) {
                first = middle + 1;
            } else {
                end = middle;
            }
        }
        if (first + range.count > count || At(ids, 8 + 4 * first) != range.first ||
            At(ids, 8 + 4 * (first + range.count - 1)) != range.first + range.count - 1) {
            return; // not the file with the vehicles
        }
        for (u32 i = 0; i < range.count; ++i) {
            entries[found++] = &At(info, 8 + 8 * (first + i));
        }
    }
    if ((*entries[0] == ours) == want) {
        return;
    }
    Names* names = nullptr;
    for (Names& n : g_names) {
        names = n.texts == texts ? &n : names;
    }
    if (!want) {
        for (u32 i = 0; names && i < kAllNames; ++i) {
            *entries[i] = names->before[i];
        }
        return;
    }
    if (!names) {
        names = &g_names[g_nextNames++ % 4];
        names->texts = texts;
    }
    for (u32 i = 0; i < kAllNames; ++i) {
        names->before[i] = *entries[i];
        *entries[i] = ours;
    }
    LOG("menu: the Standard Karts are called Skateboard\n");
}

// --- Models ---

constexpr f32 kMeshScale = 47.4f; // a medium character; placing the board scales it to the rider

struct Pair { // a model's two instances, used in turn every other frame
    ScnMdl* mdl[2];
    bool Has(const ScnMdl* m) const { return m && (mdl[0] == m || mdl[1] == m); }
};
struct View { // what a player sees on the vehicle page
    Pair kart, driver, icon;
    const MenuBoard* board;
    const MenuBoard* iconBoard;
    Rig rig;
    const Mdl0* rigModel;
    u32 rigPrint;
};
View g_views[kMaxPlayers];
MenuBoard g_boards[kMaxPlayers + 1]; // a player's preview and button share the kart model
Pose g_stance;
u32 g_frame;

Pair InstancesOf(const u8* director) {
    Pair p{};
    for (int i = 0; IsPointer(director) && i < 2; ++i) {
        const void* holder = At<void*>(director, 0x14 + 4 * i);
        ScnMdl* mdl = IsPointer(holder) ? At<ScnMdl*>(holder, 0) : nullptr;
        if (!IsPointer(mdl) || !IsPointer(mdl->Model()) || !IsPointer(mdl->World())) {
            return {};
        }
        p.mdl[i] = mdl;
    }
    return p;
}

// The kart model made into a board; null if that is impossible.
const MenuBoard* BoardFor(Mdl0* model) {
    MenuBoard* free = nullptr;
    for (MenuBoard& b : g_boards) {
        if (b.Model() && !b.Loaded()) {
            b.Forget(); // another character's kart was loaded there
        }
        if (b.Model() == model) {
            return b.Ok() ? &b : nullptr;
        }
        free = b.Model() ? free : &b;
    }
    if (!free) {
        return nullptr;
    }
    const bool made = free->Make(model, kMeshScale);
    LOG("menu: kart model %p is a skateboard: %s\n", static_cast<const void*>(model), made ? "yes" : "no");
    return made ? free : nullptr;
}

// The model is a kart again.
void UndoFor(const Pair& kart) {
    for (MenuBoard& b : g_boards) {
        if (kart.mdl[0] && b.Model() == kart.mdl[0]->Model()) {
            b.Undo();
        }
    }
}

// Tells drivers apart that are loaded to the same address.
u32 PrintOf(const Mdl0* model) {
    const u32 bones = Count(model->Section(Mdl0::kBones));
    u32 print = bones;
    for (u32 i = 0; i < bones; ++i) {
        const Mtx& bind = model->Bone(i)->Bind();
        for (int r = 0; r < 3; ++r) {
            print = print * 31 + At(&bind.m[r][3], 0);
        }
    }
    return print;
}

void UpdateView(View& v, u32 player, const u8* drivers, const u8* karts) {
    // MenuKartModelMgr: models per player +0x04 (u8); player p at +16p: models +0x08 (44 bytes each:
    // director +0x04, vehicle +0x08, director of the button's picture +0x1C), selected +0x0C, loaded
    // +0x11, visible +0x12.
    const u8* slot = karts + 16 * player;
    const u8* models = At<u8*>(slot, 0x08);
    const s32 selected = At<s32>(slot, 0x0C);
    if (!slot[0x11] || !IsPointer(models)) {
        return;
    }
    for (s32 i = 0; i < karts[0x04]; ++i) {
        const u8* model = models + 44 * i;
        if (At(model, 0x08) > 2) {
            continue;
        }
        const Pair kart = InstancesOf(At<u8*>(model, 0x04));
        if (InBattle() && !ShowsSkateboard(player)) {
            UndoFor(kart); // its button has the same model
            continue;
        }
        if (const Pair icon = InstancesOf(At<u8*>(model, 0x1C)); icon.mdl[0]) {
            v.iconBoard = BoardFor(icon.mdl[0]->Model());
            v.icon = v.iconBoard ? icon : Pair{};
        }
        if (kart.mdl[0] && (v.board = BoardFor(kart.mdl[0]->Model())) && i == selected) {
            v.kart = kart;
        }
    }
    // MenuDriverModelMgr: player p's model at +0x18 + 12p.
    const u8* driverModel = At<u8*>(drivers, 0x18 + 12 * player);
    if (!v.kart.mdl[0] || !slot[0x12] || !IsPointer(driverModel)) {
        return;
    }
    const Pair driver = InstancesOf(At<u8*>(driverModel, 0x04));
    if (!driver.mdl[0]) {
        return;
    }
    const Mdl0* model = driver.mdl[0]->Model();
    if (const u32 print = PrintOf(model); v.rigModel != model || v.rigPrint != print) {
        v.rigModel = model;
        v.rigPrint = print;
        v.rig.Build(model);
        LOG("menu: P%u's rider has %u bones, %d units per 10 m\n", player + 1, v.rig.Bones(), static_cast<s32>(v.rig.Scale() * 10));
    }
    if (v.rig.Ok()) {
        v.driver = driver;
    }
}

void Forget() {
    for (View& v : g_views) {
        v.kart = v.driver = v.icon = {};
        v.board = v.iconBoard = nullptr;
    }
}

// The button's picture: in the kart's place and as long as it, rolled so that the painted underside
// with the wheels faces the viewer (from the side a board is a thin line).
Mtx IconPlace(const MenuBoard& board) {
    constexpr f32 kCosRoll = -0.80114f, kSinRoll = 0.59847f, kCosYaw = 0.92106f, kSinYaw = -0.38942f; // 2.5, -0.4
    const f32 scale = 0.95f * board.Size().z / (0.8f * kBoardSize * kMeshScale);
    const M3 r{{kCosYaw * kCosRoll, kSinRoll, -kSinYaw * kCosRoll}, {-kCosYaw * kSinRoll, kCosRoll, kSinYaw * kSinRoll},
               {kSinYaw, 0, kCosYaw}};
    return MakeMtx({r.x * scale, r.y * scale, r.z * scale}, board.Centre());
}

} // namespace

bool PlaceMenuModel(ScnMdl* mdl) {
    for (View& v : g_views) {
        const Mtx& own = At<Mtx>(mdl, 0x3C); // the model's own place in the world
        if (v.icon.Has(mdl)) {
            PlaceBoard(mdl, own * IconPlace(*v.iconBoard), v.iconBoard->Skinned());
            return true;
        }
        const bool isKart = v.kart.Has(mdl);
        if (!isKart && !v.driver.Has(mdl)) {
            continue;
        }
        // Both stand on the ground under the kart.
        const f32 scale = v.rig.Ok() && v.driver.mdl[0] ? v.rig.Scale() : kMeshScale;
        const f32 boardScale = BoardScale(scale), top = kBoardTop * scale;
        const f32 height = kBoardTopToGround * kBoardSize * boardScale - top; // of the deck root
        const ScnMdl* kart = v.kart.mdl[mdl == v.kart.mdl[1] || mdl == v.driver.mdl[1] ? 1 : 0];
        const Mtx& ground = At<Mtx>(kart, 0x3C);
        if (isKart) {
            const f32 k = boardScale / kMeshScale;
            const V3 up = g_stance.deckUp, forward = g_stance.deckForward;
            PlaceBoard(mdl, ground * MakeMtx({Cross(up, forward) * k, up * k, forward * k}, V3{0, height, 0} + up * (top - kBoardTop * boardScale)), v.board->Skinned());
            return true;
        }
        static Mtx bones[Rig::kMaxBones];
        v.rig.PoseBones(g_stance, height, bones);
        for (u32 i = 0; i < v.rig.Bones(); ++i) {
            bones[i] = ground * bones[i];
        }
        v.rig.AnimateLoose(mdl->World(), bones);
        for (u32 i = 0; i < v.rig.Bones(); ++i) {
            mdl->World()[v.rig.MatrixId(i)] = bones[i];
        }
        return true;
    }
    return false;
}

// MenuModelMgr::Update: the menu's models may just have been loaded, and are drawn afterwards.
HOOK(0x8059E4A8, void, MenuModelsUpdate, (u8* self)) {
    MenuModelsUpdate_original(self);
    Forget();
    if (!MenuShowsSkateboard()) {
        for (MenuBoard& b : g_boards) {
            b.Undo();
        }
        return;
    }
    const u8* drivers = At<u8*>(self, 0x14);
    const u8* karts = At<u8*>(self, 0x18);
    if (!IsPointer(drivers) || !IsPointer(karts)) {
        return;
    }
    g_frame = g_frame + 1 < ClipOf(kStand).frames ? g_frame + 1 : 0;
    g_stance = Sample(kStand, g_frame);
    // The local players (type 0) come first in the menu's scenario.
    for (u32 p = 0; p < kMaxPlayers && (p == 0 || At(g_racedata, 0xC10 + 0x8 + p * 0xF0 + 0x10) == 0); ++p) {
        UpdateView(g_views[p], p, drivers, karts);
    }
}

// MenuModelMgr::__dt: the menu closes, its models go.
HOOK(0x8059E0E4, void*, MenuModelsDt, (void* self, s32 free)) {
    Forget();
    for (MenuBoard& b : g_boards) {
        b.Forget();
    }
    for (View& v : g_views) {
        v.rigModel = nullptr;
    }
    return MenuModelsDt_original(self, free);
}

// BMGHolder::GetMsgId: the lookup before every text.
HOOK(0x805F8C88, s32, GetMsgId, (const u8* self, s32 id)) {
    for (const Range& range : kNames) {
        if (static_cast<u32>(id) - range.first < range.count) {
            UpdateNames(self, MenuShowsSkateboard() && (!InBattle() || NamesSkateboard()));
        }
    }
    return GetMsgId_original(self, id);
}

void ShowBoardIcon(u8* control, const char* pane, bool isBlue) {
    alignas(32) static u16 blue[kBoardIconWidth * kBoardIconHeight];
    if (!blue[0]) {
        for (u32 i = 0; i < kBoardIconWidth * kBoardIconHeight; ++i) { // red and blue change places
            const u32 c = kBoardIcon[i];
            blue[i] = static_cast<u16>(c & 0x8000 ? (c & 0x83E0) | (c & 31) << 10 | (c >> 10 & 31)
                                                  : (c & 0x70F0) | (c & 15) << 8 | (c >> 8 & 15));
        }
        DCFlushRange(blue, sizeof(blue));
        DCFlushRange(kBoardIcon, sizeof(kBoardIcon));
    }
    u8* target = Layout_FindPane(control + 0xA8, pane);
    u8* material = target ? Pane_GetMaterial(target, 0) : nullptr;
    // Its first texture, as in pause.cpp; the control's own copy.
    u8* texture = material ? At<u8*>(material, 0x40) : nullptr;
    if (texture && texture[0x18] >> 4 == 5) {
        At<const void*>(texture, 0x00) = isBlue ? blue : kBoardIcon;
        At<u16>(texture, 0x08) = kBoardIconWidth;
        At<u16>(texture, 0x0A) = kBoardIconHeight;
    }
}
