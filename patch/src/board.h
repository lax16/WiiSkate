#pragma once
#include "mdl.h"

// Skate's board, metres from the deck root: the deck's top and from there down to the road.
constexpr f32 kBoardTop = 0.015f;
constexpr f32 kBoardTopToGround = 0.102f;
constexpr f32 kBoardSize = 2.5f; // drawn this much larger, or it would be thinner than a pixel

// Game units per metre of the board, for a character of so many (Rig::Scale: 20 Baby Mario, 47 Mario,
// 72 Bowser, 106 Rosalina). Boards do not differ as much as legs do: between Mario's and x1.4 or x0.7.
inline f32 BoardScale(f32 character) {
    constexpr f32 kMario = 47.4f, kMarioBoard = 1.1f * kMario;
    const f32 fourth = Sqrt(Sqrt(character / kMario));
    return kMarioBoard * fourth * Sqrt(fourth); // to the power of 3/8
}
constexpr f32 kBoardHalfWidth = 0.105f, kBoardThick = 0.012f; // before kBoardSize

struct BoardModel {
    bool ok;
    bool skinned; // the board went into a skinned object (PlaceBoard)
};
// Rewrites a kart body's MDL0 in memory into deck and trucks: a port of
// wiicompiled-patch/files/runtime/src/wiiskate/board_model.cpp, which documents the format.
// Doing it again gives the same result.
BoardModel MakeBoard(Mdl0* body, f32 scale);

// The kart's shadow is a solid of its shape that reaches through the road; it is drawn where the two meet.
// This makes it the outline of the board: around the origin, from 0 down to -1.
bool MakeShadow(Mdl0* shadow, f32 scale);

// MakeBoard for the vehicle menu, whose karts are one model with the tires (so the board brings its
// own wheels) and must come back: the model is pointed at buffers in here and keeps its own data.
class MenuBoard {
public:
    bool Make(Mdl0* model, f32 scale); // at most once per loaded model; false: impossible
    void Undo();                       // the kart again, if it is still loaded
    void Forget() { m_model = nullptr; }
    const Mdl0* Model() const { return m_model; }
    bool Loaded() const; // false: another model was loaded in its place
    bool Ok() const { return m_ok; }
    bool Skinned() const { return m_skinned; }
    // The kart: middle and size of its box.
    V3 Centre() const { return m_centre; }
    V3 Size() const { return m_size; }

    // Where the board's data goes.
    u8* Take(u32 size);
    bool Room(u32 size) const { return size <= sizeof(m_data); }
    void Set(void* at, u32 value);
    void Use(const void* object); // all its arrays are in place

private:
    static constexpr u32 kChanges = 128;
    struct Change {
        u32* at;
        u32 before, after;
    };
    alignas(32) u8 m_data[12 * 1024];
    Change m_change[kChanges];
    u32 m_used, m_changes;
    void* m_object; // the one with the board
    Mdl0* m_model;
    bool m_ok, m_skinned;
    V3 m_centre, m_size;
};
void PlaceBoard(ScnMdl* body, const Mtx& deck, bool skinned);

struct Tire {
    f32 radius, halfWidth;
};
Tire MeasureTire(const Mdl0* model);
