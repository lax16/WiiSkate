#pragma once
#include "clips.h"
#include "mdl.h"

// Skate's pose on a Mario Kart driver: a port of skate-bridge/src/retarget.rs, which explains the
// method. Built from the driver's bind pose (a T-pose) in game memory.
class Rig {
public:
    bool Build(const Mdl0* model); // false: not a driver skeleton it understands
    const Mdl0* Model() const { return m_model; }
    bool Ok() const { return m_ok; }
    f32 Scale() const { return m_scale; } // game units per Skate metre: how large the character is
    u32 Bones() const { return m_count; }
    // False: a bone of a second skeleton, which the game hides itself.
    bool Uses(u32 bone) const { return !m_bones[bone].spare; }
    u32 MatrixId(u32 bone) const { return m_bones[bone].matrixId; }
    // One matrix per bone, in the kart's axes; the deck root at height `deck` over the origin.
    void PoseBones(const Pose& pose, f32 deck, Mtx* out) const;
    // The middle of a hand (0 left, 1 right) in that pose, from the kart's origin.
    V3 Palm(const Pose& pose, f32 deck, int side) const;
    // The bones on the head keep the game's own animation (`world`: matrices by id); tails swing. Once a frame, `placed` in the world.
    void AnimateLoose(const Mtx* world, Mtx* placed);

    static constexpr u32 kMaxBones = 64;

private:
    enum Role : u8 { kPelvis, kTorso, kHeadRole, kThigh, kShin, kSole, kUpperArm, kForearm, kRigid };
    struct Bone {
        s8 parent;
        Role role;
        u8 side; // 0 left, 1 right
        bool onHead;
        bool spare;
        u16 matrixId;
        M3 rotation; // bind
        V3 position;
        V3 localOffset;
        M3 localRotation;
        M3 follow; // pose frame -> bone rotation
    };
    void SwingTail(Mtx* placed);
    s32 Find(const char* name) const;
    V3 FloatingBody(const Pose& pose, f32 deck) const;
    bool HasPrefix(const char* name) const;
    static constexpr u32 kMaxTail = 3;
    struct Tail {
        u32 count;
        u8 bone[kMaxTail];
        bool started;
        f32 yaw[kMaxTail], pitch[kMaxTail], yawSpeed[kMaxTail], pitchSpeed[kMaxTail]; // radians
        f32 phase;
        V3 at, moved; // the hips in the world, and their last step
        M3 axes;
    };
    Tail m_tail{};
    const char* m_prefix = nullptr; // m_prefixLength characters before the names of the used bones
    u32 m_prefixLength = 0;
    const Mdl0* m_model = nullptr;
    bool m_ok = false;
    bool m_legless = false; // King Boo: a round body with arms, which floats over the deck
    u32 m_count = 0;
    s32 m_head = -1, m_wrist[2] = {-1, -1};
    f32 m_scale = 0, m_thigh = 0, m_shin = 0, m_ankle = 0;
    V3 m_hipCentre{};
    Bone m_bones[kMaxBones];
};
