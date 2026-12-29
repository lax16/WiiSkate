// Native test of the actual rider update with a simulated kart and speed callback.
#include "rider.h"

static void speed(u32 input, bool assist) {
    At(state, 4) = input;
    VehicleSpeed(linkData);
    assert(observed == (input | (assist ? 1u : 0u)));
    assert(At(state, 4) == (input | 0x100));
    assert(g_coastFactor == 0.98f);
    At(state, 4) = 0;
}

int main() {
    SetUp();
    Rider& r = g_riders[0];
    for (int dir = -1; dir <= 1; dir += 2) {
        for (int turns = 0; turns <= 1; ++turns) {
            r = {};
            r.skating = true;
            r.kart = linkData;
            r.move = Move::Trick;
            r.clip = r.flip = kFlick;
            r.frame = 48;
            r.spin = turns * kPi;
            pad = {};
            pad.substickY = dir * 47;
            for (int i = 0; i < 8; ++i) {
                At(state,0x1c) = i < 7 ? 35 + i : 0;
                UpdateRider(r,0,linkData);
                speed(0,false);
            }
            assert(r.mirrored == (turns == 1));
            assert(r.score.points == 10 + 180 * turns);
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual && r.clip == (dir > 0 ? kNoseManual : kManual));
            speed(0,true);
            speed(1,false);
            speed(2,false);
            speed(0x10,false);
            r.damaged = true; speed(0,false); r.damaged = false;
            r.slipPending = true; speed(0,false); r.slipPending = false;
            r.skating = false; speed(0,false); r.skating = true;
            At(race,0x28) = 1; speed(0,false); At(race,0x28) = 2;
            At(state,0x1c) = 1; speed(0,false); At(state,0x1c) = 0;
            for (int i = 0; i < 30; ++i) UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual);
            pad.substickY = dir * 95;
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual);
            pad.substickY = 0;
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Manual);
            pad.substickY = -dir * 95;
            UpdateRider(r,0,linkData);
            assert(r.move == Move::Trick);
            speed(0,true); // drives on up to the pop
            speed(2,false);
        }
    }
    for (int dir = -1; dir <= 1; dir += 2) {
        r = {};
        r.clip = r.flip = kFlick;
        pad = {};
        pad.stickX = dir * 70;
        r.frame = 13;
        r.InTheAir(&pad,0,0,0);
        assert(r.spin == 0);
        pad.stickX = dir * 71;
        for (r.frame = 13; r.frame < 56; ++r.frame) {
            r.InTheAir(&pad,0,0,0);
            if (r.frame == 17) assert(Abs(r.spin - dir * kPi * 5 / 36) < 0.0001f);
        }
        assert(r.spin == dir * kPi);
    }
    puts("Manual and nose manual chains, spins, gas and brake checks passed");
}
