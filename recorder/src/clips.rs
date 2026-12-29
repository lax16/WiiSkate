//! Records the skater for the patch (../../patch), which has no Skate engine. The result comes from
//! Skate 3's data, so it is made by every user and never distributed.
//!
//! Every frame is relative to the deck root in the frame of travel (x right, y up, z forward, as the
//! kart's axes; right x up = forward): the game's kart carries it. Only every second frame is kept.
//! Only the regular stance is recorded: after a 180 Skate's rider stands exactly mirrored, and does
//! the mirrored trick (Kickflip -> Heelflip) for the same stick movement.
//! The file also holds Skate's stick patterns (skater.pat), its point rules and the trick names.
//! Big-endian, all offsets from the start of the file (patch/src/clips.h has the same):
//!   u32 "CLP3", clip count, pattern count, pattern offset, ticks off the pattern that end it; f32 leg length (m), wheels[4][3] (deck
//!   frame, m); rules: f32 combo capacity, combo drain, combo levels[3][2], combo refresh, line
//!   capacity, line drain, repetition graph x[8], y[8]
//!   per clip: u32 frames (60 a second), pop, landing (frame numbers, 0 = none), offset of the
//!     frames, split (from here a held stick makes it a double flip, 0 = no), loop start, loop end,
//!     out start (grabs: repeat the loop while held, then play from the out), f32 points, u32 offset
//!     of the name (UTF-16, zero-terminated)
//!   per pattern: u32 trick (0-29, order of TRICKS), points, f32 tolerance squared, points[4][2]
//!   frame: s16 joints[18][3] (1/8192 m), head's left axis [3], deck up [3], deck forward [3] (1/16384)
use skate_sim::{Mode, PhysicalStateId, Skater, World, XboxState};

type V3 = [f32; 3];

/// Same order as `Joint` in patch/src/clips.h.
const JOINTS: [&str; 18] = [
    "HIPS", "SPINE1", "NECK", "HEAD", "LEFTARM", "LEFTFOREARM", "LEFTHAND", "RIGHTARM", "RIGHTFOREARM", "RIGHTHAND",
    "LEFTUPLEG", "LEFTLEG", "LEFTFOOT", "LEFTTOEBASE", "RIGHTUPLEG", "RIGHTLEG", "RIGHTFOOT", "RIGHTTOEBASE",
];
const WHEELS: [&str; 4] = ["LEFT_WHEELFRONT", "RIGHT_WHEELFRONT", "LEFT_WHEELBACK", "RIGHT_WHEELBACK"];
/// skater.pat's names; the clips follow in this order.
const TRICKS: [&str; 30] = [
    "Ollie", "Kickflip", "Heelflip", "PopShuvit", "VarialKickflip", "InwardHeelflip", "FSPopShuvit", "VarialHeelflip",
    "Hardflip", "360PopShuvit", "360Flip", "360InwardHeelflip", "FS360PopShuvit", "Laserflip", "360Hardflip",
    "Nollie", "N_Kickflip", "N_Heelflip", "N_PopShuvit", "N_VarialKickflip", "N_InwardHeelflip", "N_FSPopShuvit",
    "N_VarialHeelflip", "N_Hardflip", "N_360PopShuvit", "N_360Flip", "N_360InwardHeelflip", "N_FS360PopShuvit",
    "N_Laserflip", "N_360Hardflip",
];
const RB: u16 = 0x0200;
const A: u16 = 0x1000;
const B: u16 = 0x2000;
const X: u16 = 0x4000;
const RT: [u8; 2] = [0, 255];
const LT: [u8; 2] = [255, 0];
const BOTH: [u8; 2] = [255, 255];

/// A grab as Skate's action graph reads it: the two analog triggers, any face buttons, and where the
/// right stick points. A phase changes them some frames into the grab; that is how a special grab
/// needs a button (Christ Air) or a second trigger (Rocket Air).
#[derive(Clone)]
struct Grab {
    phases: Vec<(usize, [u8; 2], u16, [i16; 2])>, // from this frame into the grab: triggers, buttons, stick
    hold: bool,  // keep the grab until landing, for the grabs that end off the board
    frames: usize, // frames the grab is held after the pop, before the release
}
impl Grab {
    fn held(triggers: [u8; 2], dir: [i16; 2]) -> Self {
        Self { phases: vec![(0, triggers, 0, dir)], hold: false, frames: 25 }
    }
    fn with(triggers: [u8; 2], buttons: u16, dir: [i16; 2]) -> Self {
        Self { phases: vec![(0, triggers, buttons, dir)], hold: false, frames: 25 }
    }
    fn for_frames(mut self, frames: usize) -> Self {
        self.frames = frames;
        self
    }
    fn until_landing(mut self) -> Self {
        self.hold = true;
        self
    }
    fn then(mut self, delay: usize, triggers: [u8; 2], buttons: u16, dir: [i16; 2]) -> Self {
        self.phases.push((delay, triggers, buttons, dir));
        self.phases.sort_by_key(|p| p.0);
        self
    }
    fn at(&self, elapsed: usize) -> ([u8; 2], u16, [i16; 2]) {
        let p = self.phases.iter().rev().find(|p| elapsed >= p.0).unwrap();
        (p.1, p.2, p.3)
    }
}
const DOWN: [i16; 2] = [0, -32767];
const UP: [i16; 2] = [0, 32767];
const REST: [i16; 2] = [0, 0];

fn dot(a: V3, b: V3) -> f32 {
    a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
}
fn sub(a: V3, b: V3) -> V3 {
    std::array::from_fn(|i| a[i] - b[i])
}
fn unit(a: V3) -> V3 {
    let n = dot(a, a).sqrt();
    a.map(|x| x / n)
}

#[derive(Clone)]
struct Frame {
    joints: [V3; 18],
    head: V3,
    up: V3,
    forward: V3,
}

struct Recorder {
    s: Skater,
    /// HEAD's local axis and sign that points to the skater's left.
    head_left: Option<(usize, f32)>,
    leg: f32,
    wheels: [V3; 4],
}

impl Recorder {
    fn step(&mut self, buttons: u16, right: [i16; 2]) {
        self.s.step(&XboxState { buttons, right, ..Default::default() }).unwrap();
    }

    fn grab(&mut self, right: [i16; 2], triggers: [u8; 2], buttons: u16) {
        self.s.step(&XboxState { right, triggers, buttons, ..Default::default() }).unwrap();
    }

    fn frame(&mut self) -> Frame {
        let v = self.s.board().velocity;
        assert!(v.x.hypot(v.z) > 1.0, "the skater stopped");
        self.frame_along(v.x, v.z)
    }

    /// Relative to where the board points: standing or in a tight turn.
    fn frame_of_deck(&mut self) -> Frame {
        let p = self.s.pose();
        let deck = p.names.iter().position(|n| n.eq_ignore_ascii_case("SKATEBOARD_ROOT")).unwrap();
        let [x, _, z] = std::array::from_fn(|k| (0..3).map(|r| p.globals[deck][2][r] * p.animation_to_world[r][k]).sum());
        self.frame_along(x, z)
    }

    fn frame_along(&mut self, x: f32, z: f32) -> Frame {
        let n = x.hypot(z);
        let (x, z) = (x / n, z / n);
        let axes: [V3; 3] = [[z, 0.0, -x], [0.0, 1.0, 0.0], [x, 0.0, z]];
        let p = self.s.pose();
        let to = p.animation_to_world;
        let turn = |v: V3| -> V3 {
            let world: V3 = std::array::from_fn(|k| (0..3).map(|r| v[r] * to[r][k]).sum());
            axes.map(|a| dot(a, world))
        };
        let bone = |name: &str| p.names.iter().position(|n| n.eq_ignore_ascii_case(name)).unwrap_or_else(|| panic!("no bone {name}"));
        let at = |i: usize| -> V3 { [p.globals[i][3][0], p.globals[i][3][1], p.globals[i][3][2]] };
        let axis = |i: usize, a: usize| -> V3 { unit([p.globals[i][a][0], p.globals[i][a][1], p.globals[i][a][2]]) };
        let deck = bone("SKATEBOARD_ROOT");
        let joints = JOINTS.map(|n| turn(sub(at(bone(n)), at(deck))));
        let head = bone("HEAD");
        let (a, sign) = *self.head_left.get_or_insert_with(|| {
            let left = unit(sub(at(bone("LEFTARM")), at(bone("RIGHTARM"))));
            (0..3).flat_map(|a| [(a, 1.0f32), (a, -1.0)])
                .max_by(|x, y| (x.1 * dot(axis(head, x.0), left)).total_cmp(&(y.1 * dot(axis(head, y.0), left)))).unwrap()
        });
        if self.leg == 0.0 {
            let len = |a: V3, b: V3| dot(sub(a, b), sub(a, b)).sqrt();
            self.leg = len(joints[11], joints[10]) + len(joints[12], joints[11]);
            self.wheels = WHEELS.map(|n| {
                let d = sub(at(bone(n)), at(deck));
                std::array::from_fn(|k| dot(d, axis(deck, k)))
            });
        }
        Frame { joints, head: turn(axis(head, a).map(|c| c * sign)), up: turn(axis(deck, 1)), forward: turn(axis(deck, 2)) }
    }

    fn cruise(&mut self, ticks: u32) {
        (0..ticks).for_each(|_| self.step(RB, REST));
    }
}

struct Clip {
    name: String,
    frames: Vec<Frame>,
    pop: usize,
    landing: usize,
    split: usize,
    // Grabs: the part of the clip that repeats while the grab is held, and where the out starts.
    loop_start: usize,
    loop_end: usize,
    out_start: usize,
    points: f32,
}
impl Clip {
    fn plain(name: &str, frames: Vec<Frame>) -> Self {
        Self { name: name.into(), frames, pop: 0, landing: 0, split: 0, loop_start: 0, loop_end: 0, out_start: 0, points: 0.0 }
    }
    // A long grab: loop one second of the held pose, then play the recorded out.
    fn looping(mut self) -> Self {
        self.loop_start = self.pop + 67;
        self.loop_end = self.loop_start + 60;
        self.out_start = self.pop + 3 + 170;
        self
    }
}

fn blend(a: &Frame, b: &Frame, w: f32) -> Frame {
    let mix = |a: V3, b: V3| -> V3 { std::array::from_fn(|i| a[i] + (b[i] - a[i]) * w) };
    Frame {
        joints: std::array::from_fn(|i| mix(a.joints[i], b.joints[i])),
        head: unit(mix(a.head, b.head)),
        up: unit(mix(a.up, b.up)),
        forward: unit(mix(a.forward, b.forward)),
    }
}

/// A take that ends as it begins.
fn looped(take: &[Frame], len: usize) -> Vec<Frame> {
    let fade = take.len() - len;
    (0..len).map(|i| if i < fade { blend(&take[len + i], &take[i], i as f32 / fade as f32) } else { take[i].clone() }).collect()
}

/// The stick waits at the pattern's first point, then follows it; recorded from the last point (when
/// Skate recognises the trick) until the rider stands again. `hold`: ticks the stick stays there.
/// `grab`: the triggers, buttons and right stick while they are held in the air.
fn trick(r: &mut Recorder, points: &[[f32; 2]], hold: usize, grab: Option<Grab>) -> Clip {
    let stick = |p: &[f32; 2]| [(p[0] * 32767.0) as i16, (-p[1] * 32767.0) as i16];
    r.cruise(150);
    let before = r.s.score();
    let (last, first) = points.split_last().unwrap();
    (0..19).for_each(|_| r.step(0, stick(&first[0])));
    first.iter().for_each(|p| r.step(0, stick(p)));
    let (mut frames, mut pop, mut landing, mut down) = (Vec::new(), 0, 0, 0);
    while landing == 0 || frames.len() < landing + 16 {
        let t = frames.len();
        assert!(t < 500, "{points:?} never landed");
        match &grab {
            Some(grab) if pop != 0 && (grab.hold && (landing == 0 || t <= landing)
                || t >= pop + 3 && t < pop + 3 + grab.frames) => {
                let (triggers, buttons, dir) = grab.at(t - (pop + 3));
                r.grab(dir, triggers, buttons);
            }
            _ => r.step(0, if t < hold { stick(last) } else { REST }),
        }
        let air = r.s.state() == PhysicalStateId::KnownAir;
        if air && pop == 0 {
            pop = t;
        }
        down = if air || pop == 0 { 0 } else { down + 1 };
        if down == 5 && landing == 0 {
            landing = t - 4;
        }
        frames.push(r.frame());
    }
    (0..40).for_each(|_| r.step(0, REST)); // until the points are banked
    let score = r.s.score();
    assert_eq!((score.bail_seq, score.landing_seq), (0, before.landing_seq + 1), "{points:?} was not landed");
    // Points without the line's multiplier: it is over by the time the next trick starts.
    assert_eq!(before.multiplier, 1.0);
    Clip {
        name: r.s.trick_display(&score.landed_trick), frames, pop, landing, split: 0,
        loop_start: 0, loop_end: 0, out_start: 0, points: score.landed_score,
    }
}

/// A skater that can be given a fixed ollie height; the grab clips use a high one to stay in the air
/// long enough to record a held pose.
fn load_recorder(root: &std::path::Path, height: f32) -> Recorder {
    let mut s = Skater::load(root, World::Plain, Mode::Motorized).unwrap();
    s.set_motor_speed_scale(0.24).unwrap();
    s.set_on_foot(false);
    s.set_ollie_height(height);
    let mut r = Recorder { s, head_left: None, leg: 0.0, wheels: [[0.0; 3]; 4] };
    r.cruise(150);
    r.frame();
    r
}

/// A grab held for nearly three seconds, plus the points of the same grab held briefly. The pose
/// repeats every second, so the patch can loop it while the player keeps holding.
fn long_grab(root: &std::path::Path, points: &[[f32; 2]], grab: Grab) -> Clip {
    let short = trick(&mut load_recorder(root, 1.0), points, 3, Some(grab.clone().for_frames(25)));
    let mut clip = trick(&mut load_recorder(root, 12.0), points, 3, Some(grab.for_frames(170)));
    clip.points = short.points;
    clip.looping()
}

/// The whole file, from the converted data in `root`.
pub fn record(root: &std::path::Path) -> Vec<u8> {
    let patterns = skate_data::gesture_patterns::load(&root.join("private/stock/data/joystick/skater.pat")).unwrap();
    let rules = skate_data::scoring::ScoringData::load(&skate_data::collections::Collections::load(root).unwrap()).unwrap();
    let field = skate_data::collections::Collections::load(root).unwrap().field("recognizer", "right_stick", "NumTicksPatternNotInRangeBeforeCulling").unwrap().data.clone();
    let misses = u32::from_str_radix(&field, 16).unwrap();
    let load = || load_recorder(root, 1.0);
    // Of several patterns for a trick, the one from the full crouch: the pop comes later (tick 13, not 5).
    let points_of = |name: &str| &patterns.iter().filter(|p| p.name == name)
        .max_by(|a, b| a.points[0][0].hypot(a.points[0][1]).total_cmp(&b.points[0][0].hypot(b.points[0][1])))
        .unwrap_or_else(|| panic!("no pattern {name}")).points[..];

    let mut r = load();
    let ride = |r: &mut Recorder| { let t: Vec<Frame> = (0..120).map(|_| { r.step(RB, REST); r.frame() }).collect(); looped(&t, 90) };
    let push = |r: &mut Recorder, ticks: usize| -> Vec<Frame> {
        let f = (0..ticks).map(|t| { r.step(if t < 10 { A } else { 0 }, REST); r.frame() }).collect();
        r.cruise(150);
        f
    };
    let crouch = |r: &mut Recorder, stick| -> Vec<Frame> {
        let f = (0..60).map(|_| { r.step(0, stick); r.frame() }).collect();
        (0..60).for_each(|_| r.step(0, REST));
        r.cruise(150);
        f
    };
    // Stick halfway: into the manual, then balancing (a loop of 60 from frame 40).
    let manual = |r: &mut Recorder, y: i16| -> Vec<Frame> {
        let take: Vec<Frame> = (0..120).map(|_| { r.step(0, [0, y]); r.frame() }).collect();
        assert_eq!(r.s.score().bail_seq, 0);
        (0..60).for_each(|_| r.step(0, REST));
        r.cruise(150);
        take[..40].iter().cloned().chain(looped(&take[40..], 60)).collect()
    };
    let mut clips = vec![
        Clip::plain("ride", ride(&mut r)),
        Clip::plain("push", push(&mut r, 94)),
        Clip::plain("crouch", crouch(&mut r, DOWN)),
        Clip::plain("crouch forward", crouch(&mut r, UP)),
        Clip::plain("Manual", manual(&mut r, -16000)),
        Clip::plain("Nose Manual", manual(&mut r, 16000)),
    ];
    let ollie = points_of("Ollie");
    // Right trigger: Melon, Method, Cross Bone, BS Tweak. Left trigger: Nosebone, Tuck Knee, Stiffy,
    // Tailbone. Both triggers: Double Grab and Coffin (with A+X). Christ Air is the right trigger and B
    // (the left one would be a No-Foot Air); mirrored it is the left trigger.
    let directions = [[32767, 0], UP, [-32767, 0], DOWN];
    let jobs: Vec<Box<dyn Fn() -> Clip + Sync + Send>> = directions.into_iter()
        .map(|dir| Box::new(move || long_grab(root, ollie, Grab::held(RT, dir))) as _)
        .chain(directions.into_iter().map(|dir| Box::new(move || long_grab(root, ollie, Grab::held(LT, dir))) as _))
        .chain([
            Box::new(move || long_grab(root, ollie, Grab::with(BOTH, 0, REST))) as Box<dyn Fn() -> Clip + Sync + Send>,
            Box::new(move || long_grab(root, ollie, Grab::with(BOTH, A | X, REST))),
            Box::new(move || {
                // B has to stay down: without it the rider goes back to an ordinary grab. In a normal
                // ollie there is only time to begin it; that gives the points, as for the other grabs.
                const HELD: usize = 150;
                let christ = Grab::with(RT, B, REST);
                let short = trick(&mut load_recorder(root, 1.0), ollie, 3, Some(christ.clone().then(16, RT, 0, REST).until_landing()));
                let mut clip = trick(&mut load_recorder(root, 12.0), ollie, 3, Some(christ.for_frames(HELD)));
                assert_eq!((&short.name[..], &clip.name[..]), ("Christ Air", "Christ Air"));
                clip.points = short.points;
                clip.loop_start = 76; // stretched out, the board in the hand
                clip.loop_end = 154;
                clip.out_start = clip.pop + 3 + HELD;
                assert!(clip.loop_end < clip.out_start && clip.out_start + 40 < clip.landing, "Christ Air lands at {}", clip.landing);
                clip
            }),
        ])
        .chain(TRICKS.iter().map(|n| Box::new(move || trick(&mut load(), points_of(n), 3, None)) as _))
        .chain(["Kickflip", "Heelflip", "N_Kickflip", "N_Heelflip"].iter().map(|n| Box::new(move || trick(&mut load(), points_of(n), 40, None)) as _))
        .collect();
    let mut tricks: Vec<Clip> = std::thread::scope(|scope| {
        let handles: Vec<_> = jobs.iter()
            .map(|j| std::thread::Builder::new().stack_size(crate::STACK).spawn_scoped(scope, j).unwrap()).collect();
        handles.into_iter().map(|h| h.join().unwrap()).collect()
    });
    for (single, double) in [(1, 0), (2, 1), (16, 2), (17, 3)].map(|(s, d)| (11 + s, 41 + d)) {
        assert!(tricks[double].name.contains("Double"), "{}", tricks[double].name);
        let far = |a: &Frame, b: &Frame| dot(a.up, b.up) < 0.995 || a.joints.iter().zip(&b.joints).any(|(a, b)| dot(sub(*a, *b), sub(*a, *b)) > 0.0004);
        let split = (0..tricks[single].frames.len()).find(|&i| far(&tricks[single].frames[i], &tricks[double].frames[i])).unwrap();
        assert!(split > tricks[single].pop, "{} splits at {split}", tricks[double].name);
        tricks[single].split = split;
    }
    clips.append(&mut tricks);
    // For the kart's drifts: crouched, one hand on the rail, leaning into the turn. In the regular
    // stance the right hand holds the right rail, the left hand the left one. In 40 frames onto the
    // board, then a loop of 60.
    for (name, triggers, steer) in [("drift right", RT, 32767), ("drift left", LT, -32767)] {
        let mut r = load();
        let take: Vec<Frame> = (0..120).map(|_| {
            r.s.step(&XboxState { left: [steer, 0], triggers, ..Default::default() }).unwrap();
            r.frame_of_deck()
        }).collect();
        clips.push(Clip::plain(name, take[..40].iter().cloned().chain(looped(&take[40..], 60)).collect()));
    }
    // For the vehicle menu: standing on the board, a loop.
    let mut still = Recorder { s: Skater::load(root, World::Flat, Mode::Normal).unwrap(), head_left: None, leg: 0.0, wheels: [[0.0; 3]; 4] };
    (0..90).for_each(|_| still.step(0, REST));
    let take: Vec<Frame> = (0..300).map(|_| { still.step(0, REST); still.frame_of_deck() }).collect();
    clips.push(Clip::plain("stand", looped(&take, 240)));

    let mut file: Vec<u8> = Vec::new();
    let word = |f: &mut Vec<u8>, w: u32| f.extend(w.to_be_bytes());
    let names: Vec<Vec<u16>> = clips.iter().map(|c| c.name.encode_utf16().chain([0]).collect()).collect();
    let head = 4 * (5 + 1 + 12 + 11 + 16) + clips.len() * 40;
    let text = head + patterns.len() * 44;
    let mut offset = (text + names.iter().map(|n| n.len() * 2).sum::<usize>()).next_multiple_of(4);
    let mut name_at = text;
    [u32::from_be_bytes(*b"CLP4"), clips.len() as u32, patterns.len() as u32, head as u32, misses].iter().for_each(|&w| word(&mut file, w));
    let levels = rules.combo_levels.map(|l| [l.0, l.1]);
    [r.leg].iter().chain(r.wheels.iter().flatten()).chain(&[rules.combo_capacity, rules.combo_drain]).chain(levels.iter().flatten())
        .chain(&[rules.combo_refresh_threshold, rules.line_capacity, rules.line_drain]).chain(&rules.repetition.x).chain(&rules.repetition.y)
        .for_each(|v| word(&mut file, v.to_bits()));
    for (c, name) in clips.iter().zip(&names) {
        [c.frames.len(), c.pop, c.landing, offset, c.split, c.loop_start, c.loop_end, c.out_start]
            .iter().for_each(|&w| word(&mut file, w as u32));
        word(&mut file, c.points.to_bits());
        word(&mut file, name_at as u32);
        offset += c.frames.len().div_ceil(2) * 126;
        name_at += name.len() * 2;
    }
    assert_eq!(file.len(), head);
    for p in &patterns {
        let id = TRICKS.iter().position(|t| *t == p.name).unwrap_or_else(|| panic!("unknown pattern {}", p.name));
        assert!(p.points.len() <= 4);
        [id as u32, p.points.len() as u32, p.tolerance_squared.to_bits()].iter().for_each(|&w| word(&mut file, w));
        (0..4).flat_map(|i| p.points.get(i).copied().unwrap_or_default()).for_each(|v| word(&mut file, v.to_bits()));
    }
    names.iter().flatten().for_each(|c| file.extend(c.to_be_bytes()));
    file.resize(file.len().next_multiple_of(4), 0);
    for f in clips.iter().flat_map(|c| c.frames.iter().step_by(2)) {
        let short = |v: f32, one: f32| -> [u8; 2] {
            let q = (v * one).round();
            assert!(q.abs() <= 32767.0, "{v} does not fit");
            (q as i16).to_be_bytes()
        };
        f.joints.iter().flatten().for_each(|&v| file.extend(short(v, 8192.0)));
        [f.head, f.up, f.forward].iter().flatten().for_each(|&v| file.extend(short(v, 16384.0)));
    }
    file
}
