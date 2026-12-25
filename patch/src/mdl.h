#pragma once
// nw4r::g3d resources and scene objects in game memory. Offsets: Wiicompiled runtime
// board_model.cpp and driver_model.cpp (PAL); all offsets inside a resource are relative.
#include "math.h"

template <typename T = u32>
inline T& At(const void* base, u32 offset) {
    return *reinterpret_cast<T*>(reinterpret_cast<u32>(base) + offset);
}
inline bool IsPointer(u32 p) { return ((p >= 0x80000000 && p < 0x81800000) || (p >= 0x90000000 && p < 0x94000000)) && !(p & 3); }
inline bool IsPointer(const void* p) { return IsPointer(reinterpret_cast<u32>(p)); }
bool Same(const char* a, const char* b);

// Index group: named entries, the first one (the tree's root) skipped.
struct Group {
    u32 size, count;
    void* Data(u32 i) const { return const_cast<u8*>(reinterpret_cast<const u8*>(this)) + At(this, 8 + (i + 1) * 16 + 12); }
    const char* Name(u32 i) const { return reinterpret_cast<const char*>(this) + At(this, 8 + (i + 1) * 16 + 8); }
};
inline u32 Count(const Group* g) { return g ? g->count : 0; }

struct BoneData {
    u32 Index() const { return At(this, 0x0C); }
    u32 MatrixId() const { return At(this, 0x10); }
    const BoneData* Parent() const {
        const s32 offset = At<s32>(this, 0x5C);
        return offset ? reinterpret_cast<const BoneData*>(reinterpret_cast<const u8*>(this) + offset) : nullptr;
    }
    const Mtx& Bind() const { return At<Mtx>(this, 0x70); }
};

struct Mdl0 {
    enum { kDefinitions, kBones, kPositions, kNormals, kColours, kUvs, kMaterials = 8, kObjects = 10, kTextureLinks = 11 };
    const Group* Section(int i) const {
        const u32 offset = At(this, 0x10 + 4 * i);
        return offset ? reinterpret_cast<const Group*>(reinterpret_cast<const u8*>(this) + offset) : nullptr;
    }
    const char* Name() const { return reinterpret_cast<const char*>(this) + At(this, 0x48); }
    const u8* Brres() const { return reinterpret_cast<const u8*>(this) + At<s32>(this, 0x0C); }
    const BoneData* Bone(u32 i) const { return static_cast<const BoneData*>(Section(kBones)->Data(i)); }
};

struct ScnMdl {
    Mdl0* Model() const { return At<Mdl0*>(this, 0xE8); }
    Mtx* World() const { return At<Mtx*>(this, 0xEC); }
};
