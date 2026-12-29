#pragma once
#include "math.h"

// Skate 3 animation from clips.bin, made by ../../recorder; 60 frames a second.
// Everything is relative to the deck root, in metres and in the kart's axes.
enum Joint {
    kHips, kSpine, kNeck, kHead, kLeftArm, kLeftForeArm, kLeftHand, kRightArm, kRightForeArm, kRightHand,
    kLeftUpLeg, kLeftLeg, kLeftFoot, kLeftToe, kRightUpLeg, kRightLeg, kRightFoot, kRightToe, kJoints
};
// The flick tricks are in the order of the recorder's TRICKS; their clips are kFlick + trick.
using ClipId = u32;
enum : ClipId {
    kOllie = 0, kKickflip = 1, kHeelflip = 2, kNollie = 15, kNollieKickflip = 16, kNollieHeelflip = 17, kTricks = 30,
    kRide = 0, kPush, kCrouch, kCrouchForward, kManual, kNoseManual,
    // Right trigger, then left trigger, in the order of the recorder's directions. The left ones
    // (kTuckKnee to kTailbone) are in the file but not in the game.
    kMethod, kMelon, kCrossBone, kTweak, kTuckKnee, kNosebone, kStiffy, kTailbone,
    // Both triggers.
    kDoubleGrab, kCoffin, kChristAir,
    kFlick, kDoubleFlips = kFlick + kTricks,
    kDriftRight = kDoubleFlips + 4, kDriftLeft, kStand, kClips,
};

struct Pose {
    V3 joint[kJoints];
    V3 headLeft;           // the head's left
    V3 deckUp, deckForward;
    f32 grab;              // 0-1: from the clip of a grab, where the rider goes along with the deck
};

struct Clip {
    u32 frames;       // 60 a second; every second one is stored
    u32 pop, landing; // frames; 0 = none
    u32 data;         // offset in the file
    u32 split;        // a stick still held here makes it the double flip; 0 = no
    u32 loopStart, loopEnd; // grabs: repeat this while the grab is held; 0 = no loop
    u32 outStart;     // grabs: after a release, play from here to the landing
    f32 points;
    u32 name;         // offset in the file
};
struct Rules { // Skate's points
    f32 comboCapacity, comboDrain;
    f32 comboLevels[3][2]; // from so many points: multiplier
    f32 comboRefresh, lineCapacity, lineDrain;
    f32 repeats[8], repeatFactor[8];
};
struct Pattern { // stick movement; y down is positive
    u32 trick, count;
    f32 tolerance2;
    f32 points[4][2];
};

struct Heap;
bool LoadClips(Heap* heap); // false: no usable clips.bin, the game stays as it is
bool ClipsValid();
const Clip& ClipOf(ClipId id);
const u16* NameOf(ClipId id);
const Rules& ScoreRules();
const Pattern* Patterns(u32& count, u32& maximumMisses);
f32 SkateLeg();        // thigh + shin, metres
V3 WheelOnDeck(int i); // in the deck's axes, metres
Pose Sample(ClipId id, u32 frame);
Pose Blend(const Pose& a, const Pose& b, f32 w);
Pose Mirrored(const Pose& p);          // the other stance
Pose Turned(const Pose& p, f32 angle); // about the deck, from above clockwise (to the right)
