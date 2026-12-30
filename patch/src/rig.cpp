#include "rig.h"

#include "board.h"
#include "game.h"

namespace {

constexpr V3 kLeft{1, 0, 0}, kUp{0, 1, 0}, kForward{0, 0, 1};
constexpr f32 kPi = 3.14159265f;
constexpr f32 kSkateAnkle = 0.125f; // Skate's ankle over the deck root, metres
constexpr f32 kPalm = 0.12f;        // from the wrist on along the forearm, Skate metres

bool StartsWith(const char* name, const char* start) {
    while (*start && *name == *start) {
        ++name, ++start;
    }
    return !*start;
}

} // namespace

bool Same(const char* a, const char* b) {
    while (*a && *a == *b) {
        ++a, ++b;
    }
    return *a == *b;
}

s32 Rig::Find(const char* name) const {
    const Group* group = m_model->Section(Mdl0::kBones);
    for (u32 i = 0; i < Count(group); ++i) {
        if (Same(group->Name(i), name)) {
            return static_cast<s32>(m_model->Bone(i)->Index());
        }
    }
    return -1;
}

bool Rig::Build(const Mdl0* model) {
    m_model = model;
    m_ok = false;
    const Group* group = model->Section(Mdl0::kBones);
    m_count = Count(group);
    if (m_count == 0 || m_count > kMaxBones) {
        OSReport("[skate] driver with %u bones: not posed\n", m_count);
        return false;
    }
    // Peach, Daisy and Rosalina have two skeletons in the menu: `skl_root`... in the biker suit and
    // `pcd_skl_root`... in the dress. The game shrinks the one it hides, the suit on karts, to
    // nothing. On the board it is the other way round.
    constexpr u32 kDressPrefix = 4;
    const auto isDress = [](const char* name) { return StartsWith(name, "pcd_"); };
    m_tail = {};
    for (u32 i = 0; i < m_count; ++i) {
        const BoneData* data = model->Bone(i);
        if (data->Index() >= m_count) {
            return false;
        }
        Bone& b = m_bones[data->Index()];
        b.parent = data->Parent() ? static_cast<s8>(data->Parent()->Index()) : -1;
        b.role = kRigid;
        b.side = 0;
        const bool tail = StartsWith(group->Name(i), "tail");
        if (tail && m_tail.count < kMaxTail) {
            m_tail.bone[m_tail.count++] = static_cast<u8>(data->Index());
        }
        b.onHead = false;
        b.spare = isDress(group->Name(i));
        b.matrixId = b.animated = static_cast<u16>(data->MatrixId());
        for (u32 k = 0; k < m_count && !b.spare; ++k) { // the dress has the animation
            if (isDress(group->Name(k)) && Same(group->Name(k) + kDressPrefix, group->Name(i))) {
                b.animated = static_cast<u16>(model->Bone(k)->MatrixId());
            }
        }
        const Mtx& bind = data->Bind();
        b.rotation = FrameOf(bind.Column(0), bind.Column(1));
        b.position = bind.Column(3);
    }
    struct Core {
        const char* name;
        Role role;
        u8 side;
        const char* child; // what a limb aims at
    };
    static const Core kCore[] = {
        {"skl_root", kPelvis, 0, nullptr},    {"spin", kTorso, 0, nullptr},
        {"face_1", kHeadRole, 0, nullptr},    {"leg_l1", kThigh, 0, "leg_l2"},
        {"leg_l2", kShin, 0, "ankle_l1"},     {"ankle_l1", kSole, 0, nullptr},
        {"leg_r1", kThigh, 1, "leg_r2"},      {"leg_r2", kShin, 1, "ankle_r1"},
        {"ankle_r1", kSole, 1, nullptr},      {"arm_l1", kUpperArm, 0, "arm_l2"},
        {"arm_l2", kForearm, 0, "wrist_l1"},  {"arm_r1", kUpperArm, 1, "arm_r2"},
        {"arm_r2", kForearm, 1, "wrist_r1"},
    };
    V3 hips[2], ankles[2], knee{};
    m_legless = Find("leg_l1") < 0 && Find("leg_r1") < 0;
    for (const Core& c : kCore) {
        if (m_legless && (c.role == kHeadRole || c.role == kThigh || c.role == kShin || c.role == kSole)) {
            continue;
        }
        const s32 i = Find(c.name), child = c.child ? Find(c.child) : 0;
        if (i < 0 || child < 0) {
            OSReport("[skate] driver without %s: not posed\n", i < 0 ? c.name : c.child);
            return false;
        }
        if (c.role == kForearm) {
            m_wrist[c.side] = child;
        }
        Bone& b = m_bones[i];
        b.role = c.role;
        b.side = c.side;
        const V3 aim = c.child ? m_bones[child].position - b.position : kUp;
        M3 frame{};
        switch (c.role) {
        case kPelvis:
        case kTorso:
            frame = FrameOf(kLeft, kUp);
            if (m_legless) { // the body is the head: tongue and tail keep the game's animation
                m_head = i;
            }
            break;
        case kHeadRole: frame = FrameOf(kUp, kLeft); m_head = i; break;
        case kThigh: hips[c.side] = b.position; frame = FrameOf(aim, kLeft); break;
        case kShin: knee = b.position; frame = FrameOf(aim, kLeft); break;
        // Skate's ankle -> toe slopes down 37 degrees when the sole is flat.
        case kSole: ankles[c.side] = b.position; frame = FrameOf(kForward * 0.8f - kUp * 0.6f, kUp); break;
        default: frame = FrameOf(aim, Cross(aim, kForward)); break;
        }
        b.follow = Transpose(frame) * b.rotation;
    }
    for (u32 i = 0; i < m_count; ++i) {
        Bone& b = m_bones[i];
        if (b.parent >= static_cast<s32>(i)) {
            return false; // parents come first
        }
        b.localOffset = b.position;
        b.localRotation = b.rotation;
        if (b.parent >= 0) {
            const Bone& p = m_bones[b.parent];
            const M3 back = Transpose(p.rotation);
            b.localOffset = back * (b.position - p.position);
            b.localRotation = back * b.rotation;
            b.loose = MakeMtx(b.localRotation, b.localOffset);
            b.onHead = b.role == kRigid && (b.parent == m_head || p.onHead);
        }
    }
    for (u32 i = 0; i < m_tail.count; ++i) { // from the hips on, one after the other
        const s32 parent = m_bones[m_tail.bone[i]].parent;
        if (m_legless || parent < 0 || parent != (i ? static_cast<s32>(m_tail.bone[i - 1]) : Find("skl_root"))) {
            m_tail.count = 0; // King Boo's is animated by the game
        }
    }
    if (m_legless) { // the middle of the body is where others have their hips
        m_thigh = m_shin = m_ankle = 0;
        m_hipCentre = m_bones[Find("skl_root")].position;
        m_scale = m_hipCentre.y / (SkateLeg() + kSkateAnkle);
        m_ok = m_scale > 0.1f;
        return m_ok;
    }
    m_thigh = Length(knee - hips[1]); // the loop ends with the right leg
    m_shin = Length(ankles[1] - knee);
    m_ankle = 0.5f * (ankles[0].y + ankles[1].y);
    m_hipCentre = (hips[0] + hips[1]) * 0.5f;
    m_scale = (m_thigh + m_shin) / SkateLeg();
    m_ok = m_scale > 0.1f;
    return m_ok;
}

// The middle of a legless body, which reaches down to the ground in the bind pose. It is where the
// rider's soles and hips take it, but rests on the deck instead of sinking into it.
V3 Rig::FloatingBody(const Pose& pose, f32 deck) const {
    constexpr f32 kHover = 0.1f, kTail = 0.35f, kNear = 0.2f; // metres
    const V3* j = pose.joint;
    const V3 left = j[kLeftFoot], right = j[kRightFoot];
    const f32 soles = 0.5f * (left.y + right.y) - kSkateAnkle;
    const f32 stretched = Clamp((j[kHips].y - soles - kSkateAnkle) / SkateLeg(), 0.0f, 1.0f);
    // On his back (Coffin) the tail is below him.
    const V3 front = Unit(Cross(j[kLeftArm] - j[kRightArm], j[kNeck] - j[kSpine]), kForward);
    const f32 radius = m_hipCentre.y / m_scale + kHover * stretched + kTail * Max(Dot(front, pose.deckUp), 0.0f);
    V3 at{j[kHips].x, soles + radius, j[kHips].z};
    // Grabs: along with the deck, which a foot is on (not while it is in a hand).
    const auto off = [&](V3 foot) { return Abs(Dot(foot, pose.deckUp) - kSkateAnkle); };
    const f32 on = Clamp(2.0f - Min(off(left), off(right)) / kNear, 0.0f, 1.0f);
    const f32 sunk = Max(radius - Dot(at, pose.deckUp), 0.0f);
    // Otherwise only up: the deck turns below him, and he does not go around with it. High enough for
    // its edges and trucks, and in a manual for its slope.
    const f32 size = kBoardSize * BoardScale(m_scale) / m_scale;
    const f32 edge = Abs(Cross(pose.deckUp, pose.deckForward).y) * kBoardHalfWidth;
    const f32 trucks = Max(-pose.deckUp.y, 0.0f) * kBoardTopToGround;
    const f32 slope = Clamp((pose.deckUp.y - 0.75f) * 5.0f, 0.0f, 1.0f);
    const f32 up = Max(radius + (edge + trucks) * size - at.y, sunk * slope);
    at = at + pose.deckUp * (sunk * on * pose.grab) + kUp * (Max(up, 0.0f) * (1 - pose.grab));
    return at * m_scale + kUp * deck;
}

void Rig::PoseBones(const Pose& pose, f32 deck, Mtx* out) const {
    const V3* j = pose.joint;
    const f32 lift = deck + m_ankle - m_scale * kSkateAnkle;
    const auto place = [&](V3 p) { return p * m_scale + kUp * lift; };

    const M3 pelvis = FrameOf(j[kLeftUpLeg] - j[kRightUpLeg], j[kSpine] - j[kHips]);
    const M3 torso = FrameOf(j[kLeftArm] - j[kRightArm], j[kNeck] - j[kSpine]);
    const M3 head = FrameOf(j[kHead] - j[kNeck], pose.headLeft);
    // The plane a knee or elbow bends in; `straight` decides when the limb is stretched.
    const auto bend = [](V3 upper, V3 lower, V3 straight) {
        return Cross(upper, lower) + straight * (0.2f * Length(upper) * Length(lower));
    };
    V3 kneeNormal[2], elbowNormal[2];
    for (int s = 0; s < 2; ++s) {
        const int leg = s ? kRightUpLeg : kLeftUpLeg, arm = s ? kRightArm : kLeftArm;
        const V3 thigh = j[leg + 1] - j[leg], upper = j[arm + 1] - j[arm];
        kneeNormal[s] = bend(thigh, j[leg + 2] - j[leg + 1], Unit(Cross(pelvis.z, thigh), pelvis.x));
        elbowNormal[s] = bend(upper, j[arm + 2] - j[arm + 1], Unit(Cross(upper, torso.z), kUp));
    }

    static M3 rotation[kMaxBones];
    static V3 position[kMaxBones];
    M3 shin[2] = {};
    for (u32 i = 0; i < m_count; ++i) {
        const Bone& b = m_bones[i];
        const int s = b.side, leg = s ? kRightUpLeg : kLeftUpLeg, arm = s ? kRightArm : kLeftArm;
        if (b.role == kPelvis) {
            rotation[i] = (m_legless ? torso : pelvis) * b.follow;
            position[i] = (m_legless ? FloatingBody(pose, deck) : place(j[kHips])) + rotation[i] * (Transpose(b.rotation) * (b.position - m_hipCentre));
            continue;
        }
        position[i] = b.parent >= 0 ? position[b.parent] + rotation[b.parent] * b.localOffset : b.position;
        switch (b.role) {
        case kTorso: rotation[i] = torso * b.follow; break;
        case kHeadRole: rotation[i] = head * b.follow; break;
        case kUpperArm: rotation[i] = FrameOf(j[arm + 1] - j[arm], elbowNormal[s]) * b.follow; break;
        case kForearm: rotation[i] = FrameOf(j[arm + 2] - j[arm + 1], elbowNormal[s]) * b.follow; break;
        case kSole: rotation[i] = FrameOf(j[leg + 3] - j[leg + 2], j[leg + 1] - j[leg + 2]) * b.follow; break;
        case kThigh: {
            // Two bones to Skate's ankle; the game character keeps its own leg length.
            const V3 to = place(j[leg + 2]) - position[i];
            const f32 l1 = m_thigh, l2 = m_shin;
            const f32 distance = Clamp(Length(to), Abs(l1 - l2) + 1e-3f, l1 + l2 - 1e-3f);
            const V3 along = Unit(to, {0, -1, 0});
            const V3 across = Unit(Cross(along, kneeNormal[s]), pelvis.z);
            const f32 a = (l1 * l1 - l2 * l2 + distance * distance) / (2 * distance);
            const V3 kneeAt = along * a + across * Sqrt(l1 * l1 - a * a);
            rotation[i] = FrameOf(kneeAt, kneeNormal[s]) * b.follow;
            shin[s] = FrameOf(along * distance - kneeAt, kneeNormal[s]);
            break;
        }
        case kShin: rotation[i] = shin[s] * b.follow; break;
        default: rotation[i] = b.parent >= 0 ? rotation[b.parent] * b.localRotation : b.rotation; break;
        }
    }
    for (u32 i = 0; i < m_count; ++i) {
        out[i] = MakeMtx(rotation[i], position[i]);
        if (m_bones[i].spare) { // out of sight in the hips
            constexpr f32 kNothing = 0.001f;
            out[i] = MakeMtx({V3{kNothing, 0, 0}, V3{0, kNothing, 0}, V3{0, 0, kNothing}}, place(j[kHips]));
        }
    }
}

V3 Rig::Palm(const Pose& pose, f32 deck, int side) const {
    static Mtx bones[kMaxBones];
    PoseBones(pose, deck, bones);
    const s32 wrist = m_wrist[side], elbow = m_bones[wrist].parent;
    const V3 at = bones[wrist].Column(3);
    return elbow < 0 ? at : at + Unit(at - bones[elbow].Column(3), {0, -1, 0}) * (kPalm * m_scale);
}

void Rig::AnimateLoose(const Mtx* world, Mtx* placed) {
    for (u32 i = 0; i < m_count; ++i) { // parents come first
        Bone& b = m_bones[i];
        if (!b.onHead) {
            continue;
        }
        const Mtx& parent = world[m_bones[b.parent].animated];
        const V3 x = parent.Column(0), y = parent.Column(1), z = parent.Column(2);
        const f32 det = Dot(x, Cross(y, z));
        if (Abs(det) > 1e-6f) { // else hidden already, by an earlier call in this frame
            const f32 k = 1.0f / det;
            const M3 back = Transpose({Cross(y, z) * k, Cross(z, x) * k, Cross(x, y) * k});
            b.loose = MakeMtx(back, back * parent.Column(3) * -1.0f) * world[b.animated];
        }
        placed[i] = placed[b.parent] * b.loose;
    }
    SwingTail(placed);
}

// The game hides most tails in the seat, so they get a motion of their own: they sway, stay behind
// when the rider turns, and swing when he jumps or lands. Angles are those of the bind pose.
void Rig::SwingTail(Mtx* placed) {
    Tail& t = m_tail;
    if (!t.count) {
        return;
    }
    const s32 root = m_bones[t.bone[0]].parent;
    const Mtx& hips = placed[root];
    const M3 body = M3{hips.Column(0), hips.Column(1), hips.Column(2)} * Transpose(m_bones[root].rotation);
    const M3 axes{Unit(body.x, kLeft), Unit(body.y, kUp), Unit(body.z, kForward)};
    const V3 at = hips.Column(3);
    const V3 moved = at - t.at, turned = Transpose(t.axes) * axes.z;
    // Drawn again without a new frame, or paused: nothing has moved.
    if (!t.started || Dot(moved, moved) > 0 || turned.z < 0.9999999f) {
        const f32 yaw = t.started ? Clamp(turned.x, -0.3f, 0.3f) : 0.0f;
        const f32 pitch = t.started ? Clamp(-turned.y, -0.3f, 0.3f) : 0.0f;
        const f32 push = t.started ? Clamp(Dot(moved - t.moved, axes.y) * 0.004f, -0.06f, 0.06f) : 0.0f;
        t.phase += 0.055f;
        if (t.phase > 20 * kPi) { // whole periods of both waves
            t.phase -= 20 * kPi;
        }
        for (u32 i = 0; i < t.count; ++i) {
            const f32 n = static_cast<f32>(i), stiff = 0.06f - 0.015f * n;
            const f32 side = (0.12f + 0.12f * n) * Sin(t.phase - 0.7f * n);
            const f32 up = (0.04f + 0.04f * n) * Sin(0.7f * t.phase - 0.7f * n);
            t.yawSpeed[i] = (t.yawSpeed[i] + (side - t.yaw[i]) * stiff) * 0.86f;
            t.pitchSpeed[i] = (t.pitchSpeed[i] + (up - t.pitch[i]) * stiff - push) * 0.86f;
            t.yaw[i] = Clamp(t.yaw[i] + t.yawSpeed[i] - yaw * 0.6f, -0.9f, 0.9f);
            t.pitch[i] = Clamp(t.pitch[i] + t.pitchSpeed[i] - pitch * 0.6f, -0.6f, 0.6f);
        }
        t.moved = t.started ? moved : V3{0, 0, 0};
        t.at = at;
        t.axes = axes;
        t.started = true;
    }
    // Diddy Kong's is long and straight in the bind pose: down from the hips, and the end curls up.
    constexpr f32 kCurl[kMaxTail] = {-0.6f, 0.0f, 0.9f};
    for (u32 i = 0; i < t.count; ++i) {
        const Bone& b = m_bones[t.bone[i]];
        const f32 a = t.yaw[i], p = t.pitch[i] + (t.count == kMaxTail ? kCurl[i] : 0.0f);
        const f32 sa = Sin(a), ca = Sin(a + 0.5f * kPi), sp = Sin(p), cp = Sin(p + 0.5f * kPi);
        const M3 swing = M3{{ca, 0, -sa}, {0, 1, 0}, {sa, 0, ca}} * M3{{1, 0, 0}, {0, cp, sp}, {0, -sp, cp}};
        const V3 from = (placed[b.parent] * MakeMtx(b.localRotation, b.localOffset)).Column(3);
        placed[t.bone[i]] = MakeMtx(body * swing * b.rotation, from);
    }
}
