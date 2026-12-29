#pragma once
#include "game.h"

// Work on the patch's copy only. The C-stick has less travel than the main
// stick. Allow a full flick at radius 80, keeping half travel for manuals.
// Steer() limits the vector to unit length after scaling both axes.
inline void NormalizeGameCube(PADStatus& pad) {
    if (pad.err != 0) return;
    const auto axis = [](s8 raw) {
        const int value = raw * 95 / 80;
        return static_cast<s8>(value < -127 ? -127 : value > 127 ? 127 : value);
    };
    pad.substickX = axis(pad.substickX);
    pad.substickY = axis(pad.substickY);
    if (pad.triggerR >= 150) pad.button |= PAD_TRIGGER_R;
    if (pad.triggerL >= 150) pad.button |= PAD_TRIGGER_L; // the other grab hand
}
