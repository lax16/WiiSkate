#include "clips.h"
#include "game.h"

struct ClipFile {
    u32 magic, count, patterns, patternsAt, maximumMisses;
    f32 leg;
    V3 wheels[4];
    Rules rules;
    Clip clips[kClips];
};
static const ClipFile* g_clipFile;

static bool Usable(const ClipFile& file, u32 length) {
    if (length < sizeof(ClipFile) || file.magic != 0x434C5034 || file.count != kClips) { // "CLP4"
        return false;
    }
    const Clip& last = file.clips[kClips - 1]; // its frames end the file
    return last.data < length && (last.frames + 1) / 2 * (kJoints + 3) * 3 * sizeof(s16) == length - last.data;
}

bool LoadClips(Heap* heap) {
    alignas(32) DVDFileInfo info;
    const s32 entry = DVDConvertPathToEntrynum("/skate/clips.bin");
    if (entry < 0 || !DVDFastOpen(entry, &info)) {
        return false;
    }
    const u32 size = (info.length + 31) & ~31u;
    void* data = size ? heap->table->alloc(heap, size, 32) : nullptr;
    const bool read = data && DVDReadPrio(&info, data, size, 0, 2) > 0;
    DVDClose(&info);
    if (read && Usable(*static_cast<ClipFile*>(data), info.length)) {
        g_clipFile = static_cast<ClipFile*>(data);
    } else if (data) {
        heap->table->free(heap, data);
    }
    return g_clipFile;
}

bool ClipsValid() {
    return g_clipFile;
}
const Clip& ClipOf(ClipId id) {
    return g_clipFile->clips[id];
}
static const u8* InFile(u32 offset) {
    return reinterpret_cast<const u8*>(g_clipFile) + offset;
}
const u16* NameOf(ClipId id) {
    return reinterpret_cast<const u16*>(InFile(ClipOf(id).name));
}
const Rules& ScoreRules() {
    return g_clipFile->rules;
}
const Pattern* Patterns(u32& count, u32& maximumMisses) {
    count = g_clipFile->patterns;
    maximumMisses = g_clipFile->maximumMisses;
    return reinterpret_cast<const Pattern*>(InFile(g_clipFile->patternsAt));
}
f32 SkateLeg() {
    return g_clipFile->leg;
}
V3 WheelOnDeck(int i) {
    return g_clipFile->wheels[i];
}

static Pose Stored(const Clip& clip, u32 index) {
    constexpr u32 kShorts = (kJoints + 3) * 3;
    const s16* p = reinterpret_cast<const s16*>(InFile(clip.data)) + index * kShorts;
    const auto next = [&](f32 scale) {
        const V3 v{p[0] * scale, p[1] * scale, p[2] * scale};
        p += 3;
        return v;
    };
    Pose pose;
    for (V3& j : pose.joint) {
        j = next(1.0f / 8192);
    }
    pose.headLeft = next(1.0f / 16384);
    pose.deckUp = next(1.0f / 16384);
    pose.deckForward = next(1.0f / 16384);
    pose.grab = 0;
    return pose;
}

Pose Sample(ClipId id, u32 frame) {
    const Clip& clip = ClipOf(id);
    const u32 last = (clip.frames + 1) / 2 - 1, i = frame / 2 < last ? frame / 2 : last;
    Pose pose = Stored(clip, i);
    if (frame & 1 && i < last) {
        pose = Blend(pose, Stored(clip, i + 1), 0.5f);
    }
    pose.grab = id >= kMethod && id <= kChristAir ? 1.0f : 0.0f;
    return pose;
}

Pose Blend(const Pose& a, const Pose& b, f32 w) {
    Pose o;
    for (int j = 0; j < kJoints; ++j) {
        o.joint[j] = Mix(a.joint[j], b.joint[j], w);
    }
    o.headLeft = Unit(Mix(a.headLeft, b.headLeft, w), b.headLeft);
    o.deckUp = Unit(Mix(a.deckUp, b.deckUp, w), b.deckUp);
    const V3 forward = Mix(a.deckForward, b.deckForward, w);
    o.deckForward = Unit(forward - o.deckUp * Dot(forward, o.deckUp), b.deckForward);
    o.grab = a.grab + (b.grab - a.grab) * w;
    return o;
}

Pose Mirrored(const Pose& p) {
    const auto flip = [](V3 v) { return V3{-v.x, v.y, v.z}; };
    constexpr u8 kOther[kJoints] = {kHips, kSpine, kNeck, kHead, kRightArm, kRightForeArm, kRightHand, kLeftArm, kLeftForeArm,
        kLeftHand, kRightUpLeg, kRightLeg, kRightFoot, kRightToe, kLeftUpLeg, kLeftLeg, kLeftFoot, kLeftToe};
    Pose o;
    for (int j = 0; j < kJoints; ++j) {
        o.joint[j] = flip(p.joint[kOther[j]]);
    }
    o.headLeft = flip(p.headLeft) * -1.0f;
    o.deckUp = flip(p.deckUp);
    o.deckForward = flip(p.deckForward);
    o.grab = p.grab;
    return o;
}

Pose Turned(const Pose& p, f32 angle) {
    const f32 s = Sin(angle), c = Sin(angle + 1.5707963f);
    // x is the rider's left as seen by the kart (right x up = forward): turning right moves forward to -x.
    const auto turn = [&](V3 v) { return V3{v.x * c - v.z * s, v.y, v.x * s + v.z * c}; };
    Pose o;
    for (int j = 0; j < kJoints; ++j) {
        o.joint[j] = turn(p.joint[j]);
    }
    o.headLeft = turn(p.headLeft);
    o.deckUp = turn(p.deckUp);
    o.deckForward = turn(p.deckForward);
    o.grab = p.grab;
    return o;
}
