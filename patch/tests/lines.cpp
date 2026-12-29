// Native test of whole lines: tricks, grabs, manuals and the Coffin on a simulated kart.
#include "rider.h"

constexpr u16 kLR = PAD_TRIGGER_L | PAD_TRIGGER_R, kChord = kLR | PAD_BUTTON_A | PAD_BUTTON_X;
static Rider& r = g_riders[0];
static f32 y, vy, z, speed;
static bool down;

static void Reset() {
    r = {};
    r.kart = linkData;
    r.skating = true;
    r.clip = kRide;
    pad = {};
    y = vy = ground = z = speed = slope = 0;
    down = true;
    At(state,0x1c) = 0;
}
// One frame as the game does it: gravity and the input flags are new every time.
static void Frame(u16 buttons = 0, int cx = 0, int cy = 0) {
    pad.button = buttons;
    pad.substickX = cx, pad.substickY = cy;
    At(state,4) = (buttons & PAD_BUTTON_A ? 1 : 0) | (buttons & (PAD_TRIGGER_R | PAD_BUTTON_B) ? 2 : 0) |
                  (buttons & PAD_TRIGGER_R ? 4 : 0);
    z += speed;
    const f32 road = ground + slope * z;
    if (down && vy <= 0 && y - road < 40) y = road; // rolls down a slope
    At<V3>(physics,0x68) = {0,y,z};
    if (y > road + 0.01f) ++At(state,0x1c);
    else At(state,0x1c) = 0;
    At<f32>(physics,0x148) = -1.3f;
    At<f32>(physics,0x78) = vy;
    MovementUpdate(linkData);
    vy = At<f32>(physics,0x78) + At<f32>(physics,0x148);
    y += vy;
    down = y <= road + 0.01f;
    if (down) y = road, vy = 0;
}
static void Ollie() {
    for (int i = 0; i < 20; ++i) Frame(0,0,-95);
    for (int i = 0; i < 6 && r.move != Move::Trick; ++i) Frame(0,0,95);
    assert(r.move == Move::Trick);
}
static bool Airborne() { return At(state,0x1c) > 0; }

struct Hop { int frames; f32 top, fall; bool grabbed; };
static Hop Jump(u16 buttons, int cx, int cy, int from) {
    Reset();
    Ollie();
    Hop h{};
    for (int i = 0; i < 300; ++i) {
        const bool now = Airborne() && int(At(state,0x1c)) >= from;
        Frame(now ? buttons : 0, now ? cx : 0, now ? cy : 0);
        h.grabbed |= r.grab != kRide;
        h.top = Max(h.top, y);
        h.fall = Min(h.fall, vy);
        if (Airborne()) ++h.frames;
        else if (h.frames) return h;
    }
    assert(!"never landed");
    return h;
}

static void Falling() {
    const Hop plain = Jump(0,0,0,0);
    printf("ollie: %d frames, top %.0f, fall %.1f\n", plain.frames, plain.top, plain.fall);
    const struct { u16 b; int x, y; } grabs[] = {{PAD_TRIGGER_R,0,95}, {PAD_TRIGGER_R,95,0}, {PAD_TRIGGER_R,0,-95},
        {kLR,0,0}, {kChord,0,0}, {PAD_TRIGGER_R | PAD_BUTTON_B,0,0}};
    for (const auto& g : grabs)
        for (int from = 1; from < 22; ++from) {
            const Hop h = Jump(g.b, g.x, g.y, from);
            assert(h.frames == plain.frames && h.top == plain.top && h.fall == plain.fall);
            assert(h.grabbed || (g.b & PAD_BUTTON_B));
            assert(!r.slipPending);
        }
    const Hop christ = Jump(PAD_TRIGGER_R | PAD_BUTTON_B,0,0,1);
    assert(christ.grabbed && r.grabFrames >= 8);
}

static void CoffinRide() {
    for (int spin = -1; spin <= 1; ++spin) { // from an ollie, also with a 180
        Reset();
        Ollie();
        pad.stickX = spin * 100;
        for (int i = 0; i < 80 && r.move != Move::Coffin; ++i) Frame(Airborne() ? kChord : 0);
        assert(r.move == Move::Coffin && r.clip == kCoffin && !Airborne());
        assert(Abs(r.spin) == (spin ? kPi : 0.0f));
        pad.stickX = 0;
        for (int i = 0; i < 400; ++i) {
            Frame(i < 100 ? kChord : i < 200 ? kLR : u16(kLR | PAD_BUTTON_B)); // A let go, then the brake held
            assert(r.move == Move::Coffin && (moved & 0x87) == 1);
            assert(i < 120 || (r.frame >= 80 && r.frame < 140));
        }
        assert(r.score.points > 100);
        for (int i = 0; i < 4; ++i) Frame(PAD_TRIGGER_L);
        assert(r.move == Move::Coffin); // a slip of the finger
        for (int i = 0; i < 2; ++i) Frame();
        assert(r.move == Move::Rise && r.spin == 0 && r.mirrored == (spin != 0));
        for (int i = 0; i < 60; ++i) Frame();
        assert(r.move == Move::Ride);
        Frame(PAD_BUTTON_B);
        assert(moved == 2); // the brake works again
    }
    Reset(); // on the ground
    for (int i = 0; i < 10; ++i) Frame(PAD_BUTTON_A);
    for (int i = 0; i < 60; ++i) Frame(kChord);
    assert(r.move == Move::Coffin);
    y = 3, ground = 0; // a bump
    for (int i = 0; i < 20; ++i) Frame(kLR), assert(r.move == Move::Coffin);
    // An ollie out of it with the triggers still held: no grab, no new Coffin.
    for (int i = 0; i < 12; ++i) Frame(kLR,0,-95), assert(r.move == Move::Coffin);
    for (int i = 0; i < 4; ++i) Frame(kLR,0,95);
    assert(r.move == Move::Trick && r.lined);
    for (int i = 0; i < 90; ++i) Frame(kLR), assert(r.grab == kRide && r.move != Move::Coffin);
    for (int i = 0; i < 60; ++i) Frame(); // into a manual when it ends
    for (int i = 0; i < 40; ++i) Frame(kChord);
    for (int i = 0; i < 12; ++i) Frame(0,0,-47);
    assert(r.move == Move::Manual);
    for (int i = 0; i < 5; ++i) Frame(kChord,0,-47);
    assert(r.move == Move::Coffin);
    r.damaged = true;
    At<s32>(damage,0x1c) = 0;
    Frame(kChord);
    assert(r.move != Move::Coffin && (moved & 2));
    At<s32>(damage,0x1c) = -1;
}

// The landing throws the kart up and the springs push: it stays down. Ramps still throw it.
static void NoBounce() {
    for (int thrown = 0; thrown < 2; ++thrown) {
        Reset();
        Ollie();
        while (!Airborne()) Frame();
        while (Airborne()) Frame();
        f32 top = 0;
        for (int i = 0; i < 40; ++i) {
            if (i == 1) vy = 15;
            At<f32>(physics,0x114) = i < 8 ? 6 : 1.3f;
            pad = {};
            At<f32>(physics,0x148) = -1.3f;
            At<f32>(physics,0x78) = vy;
            At(state,4) = thrown ? 1u << 31 : 0;
            MovementUpdate(linkData);
            vy = At<f32>(physics,0x78) + At<f32>(physics,0x148) + At<f32>(physics,0x114);
            assert(thrown || vy <= 1.51f);
            top = Max(top, vy);
        }
        assert(!thrown || top > 20);
        At<f32>(physics,0x114) = 0;
    }
}

// Trick, manual, trick, manual: the counter only ever goes up, and runs all through the manuals.
static void Counter() {
    Reset();
    Ollie();
    s32 last = 0;
    int still = 0, longest = 0;
    for (int link = 0; link < 8; ++link) {
        for (int i = 0; i < 90 && r.move != Move::Manual; ++i) {
            Frame(0,0,i < 25 ? 0 : -47);
            assert(r.score.points >= last || !last);
            last = Max(r.score.points, 0);
        }
        assert(r.move == Move::Manual);
        for (int i = 0; i < 60; ++i) {
            const s32 before = r.score.points;
            Frame(0,0,i < 50 ? -47 : -95);
            assert(r.score.points >= before);
            still = r.score.points > before ? 0 : still + 1;
            longest = still > longest ? still : longest;
        }
        last = r.score.points;
        for (int i = 0; i < 6 && r.move != Move::Trick; ++i) Frame(0,0,95);
        assert(r.move == Move::Trick);
    }
    assert(longest <= 2 && last > 8 * 40);
    for (int i = 0; i < 200; ++i) Frame(); // rolls on: the next trick starts a new count
    assert(!r.score.Chained());
    Ollie();
    while (!Airborne()) Frame();
    assert(r.score.points < 40);
}

// Christ Air lasts until just before the landing, wherever that is, and is back on the board then.
static void ChristAir() {
    constexpr u16 kChrist = PAD_TRIGGER_R | PAD_BUTTON_B;
    const struct { const char* name; f32 ground, slope; } roads[] = {{"flat",0,0}, {"downhill",0,-0.15f},
        {"steep downhill",0,-0.4f}, {"uphill",0,0.1f}, {"ledge",-1500,0}, {"deep",-4000,0}};
    for (const auto& road : roads)
        for (int slip = 0; slip < 3; ++slip) { // held, B or the trigger up for some frames, the other trigger too
            Reset();
            speed = 80;
            slope = road.slope;
            Ollie();
            while (!Airborne()) Frame();
            ground = road.ground;
            int air = 0, held = 0, ended = -1, late = 0;
            while (Airborne()) {
                ++air;
                u16 b = kChrist;
                if (slip == 1 && air % 7 < 3) b = air & 8 ? PAD_TRIGGER_R : PAD_BUTTON_B;
                if (slip == 2 && air > 15) b |= PAD_TRIGGER_L;
                Frame(b);
                const bool on = r.grab == kChristAir && r.grabHeld && !r.grabEnding;
                held += on;
                if (ended < 0 && held && !on) ended = air;
                late += ended >= 0 && on;
                assert(air < 400);
            }
            if (!slip) printf("Christ Air, %s: in the air for %d frames, held for %d, over %d before the landing\n",
                              road.name, air, held, air - ended);
            assert(held && !late && ended > 0 && air - ended <= int(kChristOut) + 5 && air - ended >= 6);
            assert(!r.slipPending);
        }
    // Let go of high up and taken again.
    Reset();
    Ollie();
    while (!Airborne()) Frame();
    ground = -4000;
    for (int i = 0; i < 25; ++i) Frame(kChrist);
    assert(r.grabHeld);
    for (int i = 0; i < 10; ++i) Frame();
    assert(r.grabEnding);
    Frame(kChrist);
    assert(r.grabHeld && !r.grabEnding && r.grab == kChristAir);
}

// Everything works on the grid as well, without damage; the ground is measured when the kart stands still.
static void BeforeTheStart() {
    for (int stage = 0; stage < 2; ++stage) {
        At(race,0x28) = stage;
        const Hop plain = Jump(0,0,0,0);
        assert(plain.top > 180 && plain.top < 220 && plain.frames > 38);
        alignas(4) static u8 camera[0x100];
        Reset();
        Ollie();
        for (int i = 0; i < 60; ++i) { // the camera stays where it is
            Frame();
            At<V3>(physics,0x68).y = y;
            KartPass1(linkData);
            CameraUpdate(camera, 0);
            assert(Abs(seen) < 6 && At<f32>(physics,0x6C) == y);
        }
        assert(Jump(PAD_TRIGGER_R,0,95,3).grabbed && Jump(kChord,0,0,3).grabbed && Jump(PAD_TRIGGER_R | PAD_BUTTON_B,0,0,3).grabbed);
        KartPass1(linkData);
        assert(!r.standing);
        for (int i = 0; i < 100; ++i) Frame();
        KartPass1(linkData);
        assert(r.standing && r.move == Move::Ride);
        for (int i = 0; i < 40; ++i) Frame(0,0,-47);
        assert(r.move == Move::Manual);
        At(state,4) = 0;
        VehicleSpeed(linkData);
        assert(!(observed & 1)); // no driving off
        for (int i = 0; i < 40; ++i) Frame();
        for (int i = 0; i < 40; ++i) Frame(kChord);
        assert(r.move == Move::Coffin && (moved & 0x87) == 7); // the input as the game made it
        At(race,0x28) = 2; // GO
        Frame(kChord);
        assert(r.move == Move::Coffin && (moved & 0x87) == 1);
        Reset();
        At(race,0x28) = stage;
    }
    At(race,0x28) = 2;
}

// The left trigger alone is no grab.
static void NoLeftGrabs() {
    const int sticks[4][2] = {{0,95}, {95,0}, {0,-95}, {-95,0}};
    for (const auto& c : sticks) {
        const Hop h = Jump(PAD_TRIGGER_L, c[0], c[1], 3);
        assert(!h.grabbed);
    }
}

// A Bullet Bill ends what is going on, and nothing starts until it is over.
static void Bullet() {
    for (int doing = 0; doing < 4; ++doing) { // an ollie, a grab, a manual, a Coffin
        Reset();
        if (doing < 2) {
            Ollie();
            for (int i = 0; i < 30; ++i) Frame(doing ? PAD_TRIGGER_R : 0,0,doing ? 95 : 0);
        } else {
            for (int i = 0; i < 40; ++i) Frame(doing == 3 ? kChord : 0,0,doing == 2 ? -47 : 0);
        }
        assert(r.move == (doing < 2 ? Move::Trick : doing == 2 ? Move::Manual : Move::Coffin));
        At(state,0xC) = 1u << 27;
        for (int i = 0; i < 20; ++i) Frame(kChord,0,-95), assert(r.move == Move::Ride);
        for (int i = 0; i < 5; ++i) Frame(kChord,0,95), assert(r.move == Move::Ride);
        for (int i = 0; i < 20; ++i) Frame(0,0,-47), assert(r.move == Move::Ride && !r.hopping);
        for (int i = 0; i < 5; ++i) Frame(kChord);
        assert(At<f32>(physics,0x148) == -1.3f);
        At(state,0xC) = 0;
        for (int i = 0; i < 20; ++i) Frame(kChord), assert(r.move != Move::Coffin && r.move != Move::Trick);
        for (int i = 0; i < 60; ++i) Frame();
        Ollie(); // as before
    }
}

static void Lines() {
    for (int dir = -1; dir <= 1; dir += 2)
        for (int windUp = 1; windUp <= 25; ++windUp) {
            Reset();
            for (int i = 0; i < 30; ++i) Frame(0,0,dir * 47);
            assert(r.move == Move::Manual);
            for (int link = 0; link < 4; ++link) {
                // Out of the manual: never a frame of anything between it and the trick.
                for (int i = 0; i < windUp; ++i) Frame(0,0,dir * 95), assert(r.move == Move::Manual);
                Frame(0,0,dir * 30);
                Frame(0,0,-dir * 40);
                for (int i = 0; i < 5 && r.move != Move::Trick; ++i) {
                    Frame(0,0,-dir * 95);
                    assert(r.move == Move::Manual || r.move == Move::Trick);
                }
                assert(r.move == Move::Trick && r.lined);
                // Into the next one: on two wheels already when it lands.
                bool flew = false;
                f32 before = 0;
                int gap = 0;
                for (int i = 0; i < 90 && r.move != Move::Manual; ++i) {
                    before = r.caught;
                    Frame(0,0,i < 25 ? 0 : dir * 47);
                    flew |= Airborne();
                    gap += flew && !Airborne() && r.move != Move::Manual;
                }
                assert(flew && r.move == Move::Manual && r.frame >= kLoop && gap <= 1);
                assert(link == 0 || r.score.points > 0);
                for (int i = 0; i < 10; ++i) Frame(0,0,dir * 47);
                vy = link % 2 ? 15 : 0; // a bump, or thrown up by a slope
                y = 2;
                for (int i = 0; i < 30; ++i) Frame(0,0,dir * 47), assert(r.move == Move::Manual);
            }
            for (int i = 0; i < 6; ++i) Frame(0,0,-dir * 30); // gently to the other manual; a swing is an ollie
            assert(r.move == Move::Manual && r.clip == (dir < 0 ? kNoseManual : kManual));
            for (int i = 0; i < 12; ++i) Frame();
            assert(r.move == Move::Ride);
        }
    // A grab held to the landing, then a manual.
    Reset();
    Ollie();
    for (int i = 0; i < 90 && !(r.grab != kRide && !Airborne()); ++i) Frame(Airborne() ? PAD_TRIGGER_R : 0,0,Airborne() ? -60 : 0);
    for (int i = 0; i < 6; ++i) Frame(0,0,-60);
    assert(r.move == Move::Manual && r.frame >= kLoop);
    // Off a ledge: the trick waits for the ground, then the manual.
    Reset();
    Ollie();
    ground = -3000;
    int air = 0;
    while (!Airborne()) Frame();
    while (Airborne()) {
        Frame(0,0,++air < 30 ? 0 : -47);
        assert(!Airborne() || r.move == Move::Trick);
        assert(air < 400);
    }
    for (int i = 0; i < 2; ++i) Frame(0,0,-47);
    assert(air > 60 && r.move == Move::Manual && r.frame >= kLoop);
    // A new flick just before the landing comes right after it.
    Reset();
    Ollie();
    while (!Airborne()) Frame();
    while (r.HopLeft() > 14) Frame();
    for (int i = 0; i < 6; ++i) Frame(0,0,-95);
    for (int i = 0; i < 3; ++i) Frame(0,0,95);
    assert(r.queuedFor && Airborne());
    while (Airborne()) Frame();
    Frame();
    Frame();
    assert(r.move == Move::Trick && r.frame < 6);
}

int main() {
    SetUp();
    Falling();
    CoffinRide();
    Lines();
    NoBounce();
    Counter();
    NoLeftGrabs();
    Bullet();
    ChristAir();
    BeforeTheStart();
    puts("Falling with grabs, Christ Air, the grid, Coffin rides, lines, landings, the counter and Bullet Bills passed");
}
