// Driver and kart models of the skaters: a port of the PC version's driver_model.cpp (layouts there).
// g3d computes a model's bone matrices in ScnMdlSimple::ScnMdlSmpl_CalcPosture; they are replaced
// right afterwards.
#include "board.h"
#include "game.h"
#include "hook.h"
#include "rig.h"
#include "skater.h"

namespace {

struct Look {
    Rig rig;
    bool haveRig;
    const Mdl0* body; // the MDL0 made into a board
    BoardModel board;
    f32 boardScale; // what it was made with
    const Mdl0* tireModel[4];
    Tire tire[4];
    V3 size;       // the game's scale of the kart (lightning, Mega, squashed)
    f32 ground;    // from the kart's origin, measured on the grid
    bool measured;
    Mtx deck;      // of this frame, in the world
};
Look g_looks[kMaxPlayers];

struct Part {
    int kind; // 0 body, 1-4 wheels, kDistant, -1 none
    u8* director;
};
constexpr int kDistant = 5; // the whole kart in one piece, for other players' screens

ScnMdl* ModelAt(const u8* director, u32 slot) {
    const void* holder = At<void*>(director, slot);
    ScnMdl* mdl = IsPointer(holder) ? At<ScnMdl*>(holder, 0) : nullptr;
    return IsPointer(mdl) && IsPointer(mdl->Model()) ? mdl : nullptr;
}

const u8* BodyOf(const Skater& s) { return At<u8*>(At<void*>(s.kart, 0), 8); }

Part FindPart(const Skater& s, const ScnMdl* mdl) {
    const auto matches = [&](u8* director) {
        return IsPointer(director) && (ModelAt(director, 0x14) == mdl || ModelAt(director, 0x18) == mdl);
    };
    const u8* body = BodyOf(s);
    if (!IsPointer(body)) {
        return {-1, nullptr};
    }
    if (u8* d = At<u8*>(body, 0x7C); matches(d)) {
        return {0, d};
    }
    if (u8* d = At<u8*>(body, 0x88); matches(d)) {
        return {kDistant, d};
    }
    u8* const* wheels = At<u8**>(At<void*>(s.kart, 0), 0x10);
    for (int w = 0; IsPointer(wheels) && w < 4; ++w) { // bikes have two
        if (IsPointer(wheels[w])) {
            if (u8* d = At<u8*>(wheels[w], 0x7C); matches(d)) {
                return {w + 1, d};
            }
        }
    }
    return {-1, nullptr};
}

bool IsDriver(const Skater& s, const ScnMdl* mdl) {
    const void* controller = At<void*>(At<void*>(s.kart, 0), 0x14);
    const u8* director = IsPointer(controller) ? At<u8*>(controller, 0x6C) : nullptr;
    return IsPointer(director) && (ModelAt(director, 0x14) == mdl || ModelAt(director, 0x10) == mdl);
}

// Handlebar, suspension, ...: other models from the body's file. (The shadow is not placed this way.)
bool IsOtherPart(const Skater& s, const ScnMdl* mdl) {
    const u8* director = IsPointer(BodyOf(s)) ? At<u8*>(BodyOf(s), 0x7C) : nullptr;
    const ScnMdl* body = IsPointer(director) ? ModelAt(director, 0x14) : nullptr;
    return body && body->Model()->Brres() == mdl->Model()->Brres();
}

// The kart's shadow has the kart's shape. Its director (Kart::Link::GetShadow) has a bit for each
// screen that ShadowModelsMgr::Draw leaves it out of; other karts and the Bullet Bill have their own.
void HideShadow(const Skater& s) {
    if (u8* shadow = At<u8*>(At<void*>(s.kart, 0), 0x20); IsPointer(shadow)) {
        At<u16>(shadow, 8) = 0xFFFF;
    }
}

// The model shrinks to points.
void Hide(ScnMdl* mdl) {
    const Mdl0* model = mdl->Model();
    for (u32 i = 0; i < Count(model->Section(Mdl0::kBones)); ++i) {
        Mtx& m = mdl->World()[model->Bone(i)->MatrixId()];
        for (int c = 0; c < 3; ++c) {
            m.SetColumn(c, {0, 0, 0});
        }
    }
}

// The clips are relative to the deck. Where the rider holds it up (Christ Air) the deck must rise and
// the rider stay over the kart, instead of sinking below it. Metres.
f32 Lift(const Pose& p) {
    constexpr f32 kLowest = -0.15f; // no other clip has its feet lower
    return Max(kLowest - Min(p.joint[kLeftFoot].y, p.joint[kRightFoot].y), 0.0f);
}
V3 HeldUp(const Pose& p) {
    const f32 lift = Lift(p);
    return {-p.joint[kHips].x * Min(lift, 1.0f), lift, 0};
}
// The kart's axes, over the ground under the kart -> the world.
Mtx KartToWorld(const Skater& s, const Look& look) {
    const M3 axes{s.right * look.size.x, s.up * look.size.y, s.forward * look.size.z};
    return MakeMtx(axes, s.position + s.up * (look.ground * look.size.y) + axes * (HeldUp(s.pose) * look.rig.Scale()));
}
// Sizes in game units from here on. The rider and the board have scales of their own; they meet at the
// top of the deck, where the soles stand.
f32 DeckTop(const Look& look) { return kBoardTop * look.rig.Scale(); } // over the deck root
f32 DeckHeight(const Look& look) {
    return kBoardTopToGround * kBoardSize * BoardScale(look.rig.Scale()) - DeckTop(look);
}
// A wheel's place from the deck root, in the deck's axes.
V3 WheelPlace(const Look& look, int i) {
    return V3{0, DeckTop(look), 0} + (WheelOnDeck(i) - V3{0, kBoardTop, 0}) * (kBoardSize * BoardScale(look.rig.Scale()));
}
// The driver of this race has been measured; before that the rig may be the last race's.
bool RigReady(const Look& look) { return look.haveRig && look.rig.Ok(); }
M3 DeckAxes(const Pose& p) { return {Cross(p.deckUp, p.deckForward), p.deckUp, p.deckForward}; }
// The axes the wheels follow: the deck's, without its lean to the side in a drift.
M3 WheelAxes(const Skater& s) {
    const M3 deck = DeckAxes(s.pose);
    if (s.leaning <= 0) {
        return deck;
    }
    const V3 flat = Unit(V3{0, 1, 0} - deck.z * deck.z.y, deck.y);
    const V3 up = Unit(Mix(deck.y, flat, s.leaning), deck.y);
    return {Cross(up, deck.z), up, deck.z};
}
// The deck root over the ground. On a tilted board the lowest wheels touch the road.
f32 RootHeight(const Skater& s, const Look& look) {
    f32 lift = 0;
    if (s.tilted > 0) {
        const M3 axes = WheelAxes(s);
        for (int i = 0; i < 4; ++i) {
            const V3 wheel = WheelPlace(look, i);
            lift = Max(lift, wheel.y - (axes * wheel).y);
        }
    }
    return DeckHeight(look) + lift * s.tilted;
}

// The character's arms are not as long as Skate's, and the board is larger: while it is off the feet,
// its rail goes to where the hand really is. From the deck root, in the kart's axes.
V3 IntoHand(const Skater& s, const Look& look, f32 root) {
    const f32 t = Clamp(Lift(s.pose) * 2.0f, 0.0f, 1.0f);
    if (t <= 0) {
        return {0, 0, 0};
    }
    const V3* j = s.pose.joint;
    const int side = Dot(j[kRightHand], j[kRightHand]) < Dot(j[kLeftHand], j[kLeftHand]);
    const M3 axes = DeckAxes(s.pose);
    const V3 hand = Transpose(axes) * j[side ? kRightHand : kLeftHand];
    const f32 size = kBoardSize * BoardScale(look.rig.Scale());
    const V3 rail{(hand.x < 0 ? -kBoardHalfWidth : kBoardHalfWidth) * size,
                  DeckTop(look) - 0.5f * kBoardThick * size, hand.z * size};
    const V3 to = look.rig.Palm(s.pose, root, side) - V3{0, root, 0} - axes * rail;
    return to * (t * t * (3 - 2 * t));
}

void PlaceDriver(const Skater& s, Look& look, ScnMdl* mdl) {
    if (!look.haveRig || look.rig.Model() != mdl->Model()) {
        look.haveRig = true;
        if (look.rig.Build(mdl->Model())) {
            LOG("driver with %u bones, %d units per 10 m\n", look.rig.Bones(), static_cast<s32>(look.rig.Scale() * 10));
        }
    }
    if (!look.rig.Ok()) {
        return;
    }
    static Mtx bones[Rig::kMaxBones];
    look.rig.PoseBones(s.pose, RootHeight(s, look), bones);
    const Mtx toWorld = KartToWorld(s, look);
    for (u32 i = 0; i < look.rig.Bones(); ++i) {
        bones[i] = toWorld * bones[i];
    }
    look.rig.AnimateHead(mdl->World(), bones);
    for (u32 i = 0; i < look.rig.Bones(); ++i) {
        if (look.rig.Uses(i)) {
            mdl->World()[look.rig.MatrixId(i)] = bones[i];
        }
    }
}

// Body and wheels become the board. False: hide the part.
bool PlaceBoardPart(const Skater& s, Look& look, ScnMdl* mdl, int kind) {
    Mdl0* model = mdl->Model();
    const Mtx& game = mdl->World()[model->Bone(0)->MatrixId()];
    if (kind == 0) { // how large the game draws the kart now
        const auto size = [&](int c) {
            const f32 l = Length(game.Column(c));
            return l > 0.02f && l < 5.0f ? l : 1.0f;
        };
        look.size = {size(0), size(1), size(2)};
    } else {
        if (look.tireModel[kind - 1] != model) {
            look.tireModel[kind - 1] = model;
            look.tire[kind - 1] = MeasureTire(model);
        }
        if (s.standing) { // on the grid the tires show where the ground is
            const f32 y = Dot(game.Column(3) - s.position, s.up) - look.tire[kind - 1].radius;
            if (Abs(y) < 120.0f) {
                look.ground = look.measured ? look.ground + (y - look.ground) * 0.1f : y;
                look.measured = true;
            }
        }
    }
    if (!RigReady(look)) {
        return false;
    }
    const f32 scale = BoardScale(look.rig.Scale());
    const M3 axes = kind == 0 ? DeckAxes(s.pose) : WheelAxes(s);
    const f32 height = RootHeight(s, look);
    const V3 root = V3{0, height, 0} + IntoHand(s, look, height);
    const Mtx toWorld = KartToWorld(s, look);
    if (kind == 0) {
        if (look.body != model || look.boardScale != scale) { // always the size of its wheels
            look.body = model;
            look.boardScale = scale;
            look.board = MakeBoard(model, scale);
        }
        if (look.board.ok) {
            // The mesh has its top at kBoardTop in its own scale.
            const V3 top{0, DeckTop(look) - kBoardTop * scale, 0};
            PlaceBoard(mdl, toWorld * MakeMtx(axes, root + axes * top), look.board.skinned);
        }
        return look.board.ok;
    }
    const Tire& tire = look.tire[kind - 1];
    if (tire.radius <= 0 || tire.halfWidth <= 0) {
        return false;
    }
    // Skate wheels are 54 x 35 mm.
    const f32 wide = 0.0175f * scale * kBoardSize / tire.halfWidth, round = 0.027f * scale * kBoardSize / tire.radius;
    const V3 at = root + axes * WheelPlace(look, kind - 1);
    mdl->World()[model->Bone(0)->MatrixId()] = toWorld * MakeMtx({axes.x * wide, axes.y * round, axes.z * round}, at);
    return true;
}

bool PlaceModel(u32 player, ScnMdl* mdl) {
    const Skater& s = SkaterOf(player);
    if (!s.kart || !s.skating) {
        return false;
    }
    Look& look = g_looks[player];
    if (const Part part = FindPart(s, mdl); part.kind >= 0) {
        HideShadow(s);
        if (part.kind != kDistant && PlaceBoardPart(s, look, mdl, part.kind)) {
            At(part.director, 4) |= 0xF0000; // on every player's screen: it has no distance model
        } else {
            Hide(mdl);
        }
        return true;
    }
    if (IsDriver(s, mdl)) {
        PlaceDriver(s, look, mdl);
        return true;
    }
    if (IsOtherPart(s, mdl)) {
        Hide(mdl);
        return true;
    }
    return false;
}

} // namespace

bool BoardWheelsOf(u32 player, BoardWheels& out) {
    const Look& look = g_looks[player];
    if (!RigReady(look) || !look.body) {
        return false;
    }
    const f32 scale = BoardScale(look.rig.Scale());
    f32 front = 0, rear = 0, half = 0;
    for (int i = 0; i < 4; ++i) {
        const V3 w = WheelPlace(look, i);
        front = Max(front, w.z);
        rear = Min(rear, w.z);
        half = Max(half, Abs(w.x));
    }
    out = {half * look.size.x, rear * look.size.z, front * look.size.z, -0.4f * scale * kBoardSize * look.size.z,
           kBoardTopToGround * scale * kBoardSize * look.size.y};
    return true;
}

void ForgetModels() {
    for (Look& look : g_looks) {
        look.haveRig = look.measured = false;
        look.body = nullptr;
        for (const Mdl0*& t : look.tireModel) {
            t = nullptr;
        }
        look.size = {1, 1, 1};
        look.ground = -30.0f;
    }
}

HOOK(0x80070EC0, void, CalcPosture, (ScnMdl* self, u32 a, u32 b, u32 c, u32 d)) {
    CalcPosture_original(self, a, b, c, d);
    if (!IsPointer(self) || !IsPointer(self->Model()) || !IsPointer(self->World())) {
        return;
    }
    for (u32 player = 0; player < kMaxPlayers; ++player) {
        if (PlaceModel(player, self)) {
            return;
        }
    }
    PlaceMenuModel(self);
}
