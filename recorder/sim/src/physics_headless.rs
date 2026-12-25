//! The headless skater: skate-game's fixed tick without Bevy.
//!
//! build.rs attaches this file to the generated `physics` module as `physics::headless`,
//! so it reaches the same private items the game's own Bevy systems use.
//!
//! One `Skater::step` runs what one `FixedUpdate` of skate-game runs for the player:
//! `input::publish_actions` (SimulationSet::Input), `physics::controls::sample`
//! (SimulationSet::Controls) and `physics::advance` (SimulationSet::Physics). Systems
//! after physics (audio, replay, trigger volumes, multiplayer) only observe the result.
//! Differences from the game: the step is always 1/60 s of game time (skate-game
//! stretches its fixed timestep for camera slow-motion requests), and no mods run.
//!
//! Tracks (`World::Track`) add two things skate-game does not do: the rolling-surface
//! mode is chosen from the surface under the board each tick (see `Surface`), and
//! out-of-bounds triggers are watched.
use super::{GamePhysics, PlayerControls, SkaterRuntime, frame, ground};
use crate::{camera::CameraRuntime, difficulty::Difficulty, graph_runtime::StockGraphs};
use skate_core::{
    input::{gameplay_map::GameplayActions, tick::TickInput, xbox::XboxState},
    math::{Basis3, Vector3},
    physics::{
        board::BodyId,
        board_world::{
            BoardWorld, WorldTriangle,
            query_metadata::{Bounds, QueryMesh, QueryMetadata, QueryPool},
        },
        collision::TriangleFeature,
        contact::RetailContactMaterial,
        drive_frames::RetailAffineTransform,
        world_contact::triangle_from_volume,
    },
    player::state::PhysicalStateId,
};
use std::{path::Path, sync::Arc};

/// Physics difficulty: the stock `physics_mode` collections. `Motorized` holds RB to
/// drive toward a target speed.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Mode {
    Easy,
    Normal,
    Hardcore,
    Motorized,
}

impl Mode {
    fn difficulty(self) -> Difficulty {
        match self {
            Mode::Easy => Difficulty::Easy,
            Mode::Normal => Difficulty::Normal,
            Mode::Hardcore => Difficulty::Hardcore,
            Mode::Motorized => Difficulty::Motorized,
        }
    }
}

/// The world the skater rides on. Units are metres, Y up.
pub enum World {
    /// A 100 m x 100 m flat floor at the stock spawn height.
    Flat,
    /// A flat floor of 3 km x 3 km (50 m tiles), for a skater that rides on the spot while the
    /// host moves something else (kart physics with Skate tricks). Heading +Z from the middle.
    Plain,
    /// skate-game's authored test course (start box, ramp, half-pipe, rails, ledge).
    TestCourse,
    /// Static collision triangles, counter-clockwise seen from the collision side.
    Triangles(Vec<[Vector3; 3]>),
    /// A race track with surface kinds, triggers and a start point.
    Track(Track),
}

/// Tiles rather than two huge triangles: Skate's queries lose precision on those (the skater
/// was reset after a few hundred metres).
fn plain() -> Vec<TrackTriangle> {
    const TILE: f32 = 50.0;
    const TILES: i32 = 30; // each way from the middle
    let at = |i: i32, k: i32| Vector3::new(i as f32 * TILE, 0.0, k as f32 * TILE);
    let road = |vertices| TrackTriangle { vertices, surface: Surface::Road };
    (-TILES..TILES)
        .flat_map(|i| (-TILES..TILES).map(move |k| (i, k)))
        .flat_map(|(i, k)| {
            let (a, b, c, d) = (at(i, k), at(i, k + 1), at(i + 1, k + 1), at(i + 1, k));
            [road([a, b, c]), road([a, c, d])]
        })
        .collect()
}

/// What a track triangle is to the skater. Chosen by the host (for Mario Kart Wii,
/// from KCL types); the rolling ones select one of Skate's five stock surface tables.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
#[repr(u8)]
pub enum Surface {
    /// Skate "smooth".
    Road = 0,
    /// Skate "slippery".
    Slippery = 1,
    /// Skate "rough" (MKW weak off-road).
    Rough = 2,
    /// Skate "slow" (MKW off-road).
    Offroad = 3,
    /// Skate "veryslow" (MKW heavy off-road).
    HeavyOffroad = 4,
    /// Rolls as road; reported so the host can apply its effect.
    Boost = 5,
    TrickRamp = 6,
    JumpPad = 7,
    /// Solid; rolls as road if the board ends up on it.
    Wall = 8,
    /// Solid ground that counts as out of bounds (MKW water/lava floors).
    OutOfBounds = 9,
}

impl Surface {
    const ALL: [Surface; 10] = [
        Surface::Road,
        Surface::Slippery,
        Surface::Rough,
        Surface::Offroad,
        Surface::HeavyOffroad,
        Surface::Boost,
        Surface::TrickRamp,
        Surface::JumpPad,
        Surface::Wall,
        Surface::OutOfBounds,
    ];
    /// Skate's processed surface mode (`ground_runtime::surface_key`): 1 smooth,
    /// 2 rough, 3 slow, 4 slippery, 5 veryslow.
    fn skate_mode(self) -> u32 {
        match self {
            Surface::Slippery => 4,
            Surface::Rough => 2,
            Surface::Offroad => 3,
            Surface::HeavyOffroad => 5,
            _ => 1,
        }
    }
    /// Stored above Skate's own tag bits (its water test reads 0xF80 only).
    fn tag(self) -> u32 {
        (self as u32 + 1) << 16
    }
    fn from_tag(tag: u32) -> Option<Self> {
        (tag >> 16).checked_sub(1).and_then(|i| Self::ALL.get(i as usize).copied())
    }
}

#[derive(Clone, Copy)]
pub struct TrackTriangle {
    /// Counter-clockwise seen from the collision side, metres.
    pub vertices: [Vector3; 3],
    pub surface: Surface,
}

/// Where the board starts: a point on the ground and a heading (radians about +Y;
/// 0 faces +Z).
#[derive(Clone, Copy, Debug)]
pub struct Spawn {
    pub ground: Vector3,
    pub heading: f32,
}

pub struct Track {
    pub solid: Vec<TrackTriangle>,
    /// Non-solid surfaces that count as out of bounds when the board crosses them.
    pub fall_boundaries: Vec<[Vector3; 3]>,
    pub spawn: Spawn,
    /// Ground that changes shape or place during the race.
    pub moving: Vec<Box<dyn MovingGround>>,
}

/// Drivable ground that is a function of the race time.
pub trait MovingGround: Send + Sync {
    /// Box (min, max) holding the ground at any time, metres.
    fn bounds(&self) -> (Vector3, Vector3);
    /// The ground at race timer `frame` (1/60 s). Neighbouring triangles must share
    /// vertices: that is what makes the wheels roll smoothly over their edges.
    fn triangles(&self, frame: u32) -> Vec<TrackTriangle>;
    /// Its height at (x, z), or None beside it.
    fn height(&self, x: f32, z: f32, frame: u32) -> Option<f32>;
}

/// A moving ground and the static track around it. While the skater is near, the collision
/// world is rebuilt every tick from just these triangles: every Skate query (wheels, body,
/// air trajectory, feet, camera) then sees ordinary track triangles.
struct MovingRegion {
    ground: Box<dyn MovingGround>,
    bounds: (Vector3, Vector3),
    nearby: Vec<TrackTriangle>,
}

/// The local world is used within this distance of a moving ground ...
const MOVING_NEAR: f32 = 30.0;
/// ... and holds the static triangles this much further out, so nothing in reach is missing.
const MOVING_REACH: f32 = 40.0;
/// The skater moves up and down with a moving ground while the deck is this close above it.
const CARRY_HEIGHT: f32 = 0.4;
/// A deck at most this far below the ground is put back on top (deeper: it fell past the side).
const CATCH_DEPTH: f32 = 2.5;
/// How fast `lift` returns to 0 away from the ground, m/s.
const LIFT_RETURN: f32 = 1.5;

impl MovingRegion {
    fn new(ground: Box<dyn MovingGround>, solid: &[TrackTriangle]) -> Self {
        let bounds = ground.bounds();
        let nearby = solid.iter().filter(|t| overlaps(t, bounds, MOVING_NEAR + MOVING_REACH)).copied().collect();
        Self { ground, bounds, nearby }
    }
    fn contains(&self, p: Vector3) -> bool {
        overlaps(&TrackTriangle { vertices: [p; 3], surface: Surface::Road }, self.bounds, MOVING_NEAR)
    }
    /// The collision world, lowered by `lift` (see `Skater::lift`).
    fn world(&self, frame: u32, lift: f32, material: RetailContactMaterial) -> Result<BoardWorld, String> {
        let mut triangles = self.nearby.clone();
        triangles.extend(self.ground.triangles(frame));
        for v in triangles.iter_mut().flat_map(|t| &mut t.vertices) {
            v.y -= lift;
        }
        track_world(&triangles, material)
    }
}

/// Whether the triangle's box comes within `margin` of the box `(min, max)`.
fn overlaps(t: &TrackTriangle, (min, max): (Vector3, Vector3), margin: f32) -> bool {
    let axis = |f: fn(&Vector3) -> f32| {
        let v = t.vertices.each_ref().map(f);
        v[0].min(v[1]).min(v[2]) <= f(&max) + margin && v[0].max(v[1]).max(v[2]) >= f(&min) - margin
    };
    axis(|v| v.x) && axis(|v| v.y) && axis(|v| v.z)
}

/// Board state after a tick, in the simulation's frame (metres, Y up).
#[derive(Clone, Copy, Debug)]
pub struct BoardPose {
    /// Deck centre of mass.
    pub position: Vector3,
    /// Deck basis columns: right, up, forward (the retail `Ri`, `Up`, `At`).
    pub basis: [[f32; 3]; 3],
    /// Deck linear velocity in m/s.
    pub velocity: Vector3,
}

/// The skater's animation skeleton after a tick.
#[derive(Clone, Copy)]
pub struct SkeletonPose<'a> {
    /// Skate 3's animation bone names (e.g. `Hips`, `LeftUpLeg`).
    pub names: &'a [String],
    /// Parent index per bone, -1 for roots.
    pub parents: &'a [i32],
    /// Global matrices per bone: `[x axis, y axis, z axis, translation]`, each `[_, _, _, w]`.
    /// Same space as the board (metres, Y up).
    pub globals: &'a [[[f32; 4]; 4]],
    /// Animation space -> board space (world, metres), same layout. Animation space
    /// follows the skater; `SKATEBOARD_ROOT` sits at its origin while riding.
    pub animation_to_world: [[f32; 4]; 4],
}

/// Skate 3's trick scoring after a tick (skate-game's `scoring_runtime`, which
/// `frame::advance` runs every tick; the same numbers its HUD shows).
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Score {
    /// Trick being performed or last performed, as Skate composes it: label ids and
    /// numbers (e.g. `ID_TRICK_FLIP_KICKFLIP`, `ID_TRICK_AIR_BS_SPIN 360`). See `trick_text`.
    pub trick: String,
    /// Bumped for every new or changed trick.
    pub trick_seq: u32,
    /// A trick sequence is running (not yet banked or bailed).
    pub sequence_active: bool,
    /// Points of the running sequence, multiplier included; after a landing the banked
    /// points, until the line runs out or a bail resets them to 0.
    pub sequence_score: f32,
    /// Points banked in the current line.
    pub line_score: f32,
    /// Combo multiplier for the next banked sequence.
    pub multiplier: f32,
    /// Seconds left before the line expires.
    pub line_time: f32,
    /// The running trick is clean / sketchy (landing quality).
    pub clean: bool,
    pub sketchy: bool,
    /// Bumped when a trick sequence lands (banked on the ground, no bail, no teleport).
    pub landing_seq: u32,
    /// The last landed trick (label, like `trick`) and its sequence's banked points.
    pub landed_trick: String,
    pub landed_score: f32,
    pub landed_clean: bool,
    pub landed_sketchy: bool,
    /// Bumped on every bail.
    pub bail_seq: u32,
}

/// Skate 3's display text per trick label (`ID_TRICK_FLIP_KICKFLIP` -> "Kickflip"), from
/// `private/trick_names.json` (written by scripts/skate_trick_names.py from the disc's
/// language table: `{"language": .., "names": {label: text}}`).
#[derive(Clone, Debug, Default)]
pub struct TrickNames(std::collections::BTreeMap<String, String>);

impl TrickNames {
    pub fn load(asset_root: &Path) -> Result<Self, String> {
        let path = asset_root.join("private/trick_names.json");
        let text = std::fs::read_to_string(&path).map_err(|e| format!("{}: {e}", path.display()))?;
        let json: serde_json::Value = serde_json::from_str(&text).map_err(|e| format!("{}: {e}", path.display()))?;
        let names = serde_json::from_value(json["names"].clone()).map_err(|e| format!("{}: {e}", path.display()))?;
        Ok(Self(names))
    }
    pub fn len(&self) -> usize {
        self.0.len()
    }
    pub fn is_empty(&self) -> bool {
        self.0.is_empty()
    }
    /// Display text of one label id, if the table has it.
    pub fn get(&self, label: &str) -> Option<&str> {
        self.0.get(label).map(String::as_str)
    }
}

/// Readable text for a trick label without a language table (see `trick_text_with`).
pub fn trick_text(label: &str) -> String {
    trick_text_with(label, None)
}

/// Readable text for a trick label, as skate-game's `apt_text::localize_trick`: `#literal`
/// as is; each space-separated part looked up in the language table (`ID_TRICK_AIR_BS_SPIN
/// 360` -> "BS 360"); parts still `ID_*` afterwards are title-cased (`ID_TRICK_FLIP_KICKFLIP`
/// -> "Flip Kickflip", skate-game's fallback); other parts unchanged.
pub fn trick_text_with(label: &str, names: Option<&TrickNames>) -> String {
    if let Some(literal) = label.strip_prefix('#') {
        return literal.to_owned();
    }
    label
        .split_whitespace()
        .map(|part| {
            if let Some(text) = names.and_then(|n| n.get(part)) {
                return text.to_owned();
            }
            if !part.starts_with("ID_") {
                return part.to_owned();
            }
            let rest = part.strip_prefix("ID_TRICK_").or_else(|| part.strip_prefix("ID_")).unwrap_or(part);
            rest.split('_')
                .filter(|word| !word.is_empty())
                .map(|word| {
                    let lower = word.to_ascii_lowercase();
                    let mut chars = lower.chars();
                    match chars.next() {
                        None => String::new(),
                        Some(first) => first.to_ascii_uppercase().to_string() + chars.as_str(),
                    }
                })
                .collect::<Vec<_>>()
                .join(" ")
        })
        .collect::<Vec<_>>()
        .join(" ")
}

pub struct Skater {
    physics: GamePhysics,
    skater: SkaterRuntime,
    controls: PlayerControls,
    graphs: StockGraphs,
    camera: CameraRuntime,
    input_tick: u64,
    fall_boundaries: Vec<[Vector3; 3]>,
    moving: Vec<MovingRegion>,
    /// The whole static track, while `physics.world` is a moving region's local world.
    static_world: Option<BoardWorld>,
    /// Index of that region, and the race frame its ground was last built for.
    active: Option<usize>,
    ground_frame: u32,
    /// The host's race timer in frames, for the moving grounds.
    race_frame: u32,
    /// Skate's world geometry has no velocity, so ground that rises quickly would pass through
    /// the wheels. Near a moving ground the simulation therefore runs in a frame that moves
    /// up and down with the ground under the board: real height = simulated height + lift.
    /// Everything this type returns is in real heights. 0 away from moving grounds.
    lift: f32,
    /// m/s, over the last tick.
    lift_velocity: f32,
    /// Surface under the board after the last tick (None in the air / off a track).
    surface: Option<Surface>,
    out_of_bounds: bool,
    /// Stock ground-jump heights, so `set_jump_height_scale` always scales from them.
    stock_jump: StockJumpHeights,
    asset_root: std::path::PathBuf,
    /// Banked points of the last landed sequence (taken when `landing_seq` moves).
    landed_score: f32,
    /// Skate's trick display names, if the asset root has them.
    trick_names: Option<TrickNames>,
    /// Stock Skate lets the skater step off and walk (`set_on_foot`).
    on_foot: bool,
    /// Ticks spent in `BipedAir` in a row.
    biped_air_ticks: u32,
    /// Times the skater was put back on the board (`remount`).
    remounts: u32,
}

/// Xbox Y: step off / back on the board. It has no other use on the board.
const XBOX_Y: u16 = 0x8000;
/// Longest jump off the board before the skater is put back without waiting to land.
const MAX_BIPED_AIR_TICKS: u32 = 90;

/// Stock ollie rise / extra rise per unit of target-height scale (1.16 m / 1.75 m).
const OLLIE_RISE_PER_TARGET_SCALE: f32 = 1.16 / 1.75;

/// The heights Skate's ground jump (ollie, nollie, flip tricks) aims for, in metres
/// (`physics_mode` JumpMinHeight / JumpMaxHeight per mode, `physics_jump` absolute and
/// hippy-jump heights). `air::ground_jump::calculate` launches with sqrt(2 g h) for a
/// height between these, so scaling all of them scales the jump height.
#[derive(Clone, Copy)]
struct StockJumpHeights {
    modes: [[f32; 3]; 5],
    absolute_minimum: f32,
    hippy: [f32; 2],
}

impl Skater {
    /// Loads the stock skater from a converted asset root (the directory holding
    /// `private/stock/...`, as skate-game's `--assets`).
    pub fn load(asset_root: &Path, world: World, mode: Mode) -> Result<Self, String> {
        // Same order as skate-game's main: manifest, graphs, physics, skater, controls, camera.
        let manifest = skate_data::GameAssets::load(asset_root).map_err(|e| e.to_string())?;
        let graphs = StockGraphs::load(asset_root, &manifest)?;
        let difficulty = mode.difficulty();
        let mut physics =
            GamePhysics::load_world_difficulty(asset_root, ground::Terrain::Course, None, difficulty)?;
        let mut fall_boundaries = Vec::new();
        let mut moving = Vec::new();
        match world {
            World::TestCourse => {}
            World::Flat => physics.replace_world(flat_floor(physics.settings.floor_material))?,
            World::Plain => {
                physics.replace_world(track_world(&plain(), physics.settings.floor_material)?)?;
                physics.place_board(Spawn { ground: Vector3::new(0.0, 0.0, 0.0), heading: 0.0 });
            }
            World::Triangles(triangles) => {
                physics.replace_world(static_world(&triangles, physics.settings.floor_material)?)?
            }
            World::Track(track) => {
                physics.replace_world(track_world(&track.solid, physics.settings.floor_material)?)?;
                physics.place_board(track.spawn);
                fall_boundaries = track.fall_boundaries;
                moving = track.moving.into_iter().map(|g| MovingRegion::new(g, &track.solid)).collect();
            }
        }
        let skater = SkaterRuntime::load(asset_root, &graphs, &physics, difficulty.profile_key())?;
        let controls = PlayerControls::load(asset_root)?;
        let camera = CameraRuntime::load(asset_root)?;
        let jumps = &skater.ground_animation_settings;
        let stock_jump = StockJumpHeights {
            modes: jumps.modes.map(|m| [m.minimum_height_64, m.minimum_height_68, m.maximum_height]),
            absolute_minimum: jumps.jump.absolute_minimum_height,
            hippy: [jumps.jump.hippy_minimum_height, jumps.jump.hippy_maximum_height],
        };
        let mut skater = Self {
            asset_root: asset_root.to_path_buf(),
            stock_jump,
            physics,
            skater,
            controls,
            graphs,
            camera,
            input_tick: 0,
            fall_boundaries,
            moving,
            static_world: None,
            active: None,
            ground_frame: 0,
            race_frame: 0,
            lift: 0.0,
            lift_velocity: 0.0,
            surface: None,
            out_of_bounds: false,
            landed_score: 0.0,
            trick_names: TrickNames::load(asset_root).ok(),
            on_foot: true,
            biped_air_ticks: 0,
            remounts: 0,
        };
        skater.surface = skater.probe_surface();
        Ok(skater)
    }

    /// Advances one fixed tick (1/60 s) with this tick's controller state.
    pub fn step(&mut self, pad: &XboxState) -> Result<(), String> {
        if self.physics.failed {
            return Err("the simulation already failed".into());
        }
        self.update_moving_ground(self.board().position)?;
        // Rolling surface for this tick, from the ground under the board. skate-game
        // never sets this (every level rides "smooth"); the tables are Skate's own.
        if let Some(surface) = self.surface {
            self.skater.player_input.physical.surface_default_mode = surface.skate_mode();
        }
        let mut pad = *pad;
        if !self.on_foot {
            pad.buttons &= !XBOX_Y;
        }
        let pad = &pad;
        let before = self.board().position;
        let landings = self.skater.scoring.landing_seq;
        // SimulationSet::Input: input::publish_actions.
        let tick = TickInput::new(self.input_tick, GameplayActions::from_values(gameplay_values(pad)), true);
        self.input_tick += 1;
        // SimulationSet::Controls: physics::controls::sample.
        let mut map = tick.actions();
        self.controls.update_for_physics(&mut map, &self.physics, &self.skater, &self.camera)?;
        self.controls.publish_gestures(
            self.physics.animation_profile.physics_mode,
            self.skater.player_input.physical.state.state_16,
        );
        // SimulationSet::Physics: physics::advance.
        let mut actions = tick.actions();
        let result = frame::advance(
            &mut self.physics,
            &mut self.skater,
            &mut self.controls,
            &self.graphs,
            &mut actions,
            tick.controller_available(),
            &mut self.camera,
        );
        if result.is_err() {
            self.physics.failed = true;
            return result;
        }
        if self.skater.scoring.landing_seq != landings {
            self.landed_score = self.skater.scoring.sequence_score();
        }
        self.surface = self.probe_surface();
        let after = self.board().position;
        // A teleport is not a path through what lies between.
        let teleported = (after.x - before.x).hypot(after.z - before.z).hypot(after.y - before.y) > 5.0;
        if self.surface == Some(Surface::OutOfBounds)
            || !teleported && self.fall_boundaries.iter().any(|t| segment_hits_triangle(before, after, t))
        {
            self.out_of_bounds = true;
        }
        if !self.on_foot {
            self.stay_on_board();
        }
        Ok(())
    }

    /// The race timer in frames; moving grounds take their shape from it on the next step.
    pub fn set_race_frame(&mut self, frame: u32) {
        self.race_frame = frame;
    }

    /// Whether the skater is near a moving ground (its local collision world is in use).
    pub fn on_moving_ground(&self) -> bool {
        self.static_world.is_some()
    }

    /// Collision world for a skater at `at`: the local one near a moving ground, else the track.
    fn update_moving_ground(&mut self, at: Vector3) -> Result<(), String> {
        let near = self.moving.iter().position(|r| r.contains(at));
        self.lift_velocity = 0.0;
        if let Some(index) = near.or(self.active.filter(|_| self.lift != 0.0)) {
            let region = &self.moving[index];
            let was = self.active.map_or(self.race_frame, |_| self.ground_frame);
            let ground = &region.ground;
            let lift = match (ground.height(at.x, at.z, was), ground.height(at.x, at.z, self.race_frame)) {
                (Some(before), Some(now)) if at.y - before > -CATCH_DEPTH && at.y - before < CARRY_HEIGHT => {
                    let carried = self.lift + now - before;
                    // Never leave the deck under the ground.
                    carried + (before - at.y).max(0.0)
                }
                (Some(_), _) => self.lift,
                (None, _) => {
                    let step = LIFT_RETURN / 60.0;
                    self.lift - self.lift.clamp(-step, step)
                }
            };
            self.lift_velocity = (lift - self.lift) * 60.0;
            self.lift = lift;
            self.active = Some(index);
            self.ground_frame = self.race_frame;
            let local = region.world(self.race_frame, lift, self.physics.settings.floor_material)?;
            let previous = std::mem::replace(&mut self.physics.world, local);
            self.static_world.get_or_insert(previous);
        } else if let Some(track) = self.static_world.take() {
            self.physics.world = track;
            self.active = None;
        }
        Ok(())
    }

    /// Whether the skater may leave the board and walk (stock Skate: yes). When not allowed,
    /// Y is ignored, and a skater that Skate puts on foot by itself (a failed hippy jump, a
    /// stumble) is put back on the board where they stand.
    pub fn set_on_foot(&mut self, allowed: bool) {
        self.on_foot = allowed;
    }

    /// How often the skater was put back on the board (`set_on_foot(false)`).
    pub fn remounts(&self) -> u32 {
        self.remounts
    }

    /// `BipedAir` alone is left to land: a hippy jump may pass through it and still come
    /// down on the deck.
    fn stay_on_board(&mut self) {
        let state = self.state();
        self.biped_air_ticks = if state == PhysicalStateId::BipedAir { self.biped_air_ticks + 1 } else { 0 };
        let walking = matches!(state, PhysicalStateId::BipedGround | PhysicalStateId::OffBoardPushing);
        if (!walking && self.biped_air_ticks <= MAX_BIPED_AIR_TICKS) || self.skater.player_input.pending_teleport().is_some() {
            return;
        }
        // Where the character is: the loose board may be metres away.
        let at = self.pose().animation_to_world[3];
        let board = self.board();
        let v = board.velocity;
        let facing = if v.x.hypot(v.z) > 1.0 { [v.x, v.z] } else { [board.basis[2][0], board.basis[2][2]] };
        // No ground below (falling off the track): try again next tick.
        if self.teleport(Vector3::new(at[0], at[1], at[2]), facing[0].atan2(facing[1])).is_ok() {
            self.remounts += 1;
        }
    }

    /// Display text for a trick label (`Score::trick`, `Score::landed_trick`) with Skate's
    /// language table when the assets have it (else the readable fallback).
    pub fn trick_display(&self, label: &str) -> String {
        trick_text_with(label, self.trick_names.as_ref())
    }

    /// Number of trick display names loaded (0 without `private/trick_names.json`).
    pub fn trick_name_count(&self) -> usize {
        self.trick_names.as_ref().map_or(0, TrickNames::len)
    }

    /// Trick scoring after the last tick.
    pub fn score(&self) -> Score {
        let s = &self.skater.scoring;
        Score {
            trick: s.trick_name().to_owned(),
            trick_seq: s.trick_seq(),
            sequence_active: s.sequence_active(),
            sequence_score: s.sequence_score(),
            line_score: s.line_score(),
            multiplier: s.multiplier(),
            line_time: s.line_time(),
            clean: s.clean(),
            sketchy: s.sketchy(),
            landing_seq: s.landing_seq,
            landed_trick: s.landed_trick.clone(),
            landed_score: self.landed_score,
            landed_clean: s.landed_clean,
            landed_sketchy: s.landed_sketchy,
            bail_seq: s.bail_seq,
        }
    }

    /// Completed physics ticks.
    pub fn ticks(&self) -> u64 {
        self.physics.ticks
    }

    pub fn state(&self) -> PhysicalStateId {
        self.skater.player_state.current()
    }

    pub fn board(&self) -> BoardPose {
        let deck = BodyId::Deck.index();
        let transform = self.physics.board.part_transforms()[deck];
        let (p, v) = (transform.translation, self.physics.board.bodies()[deck].rates.linear_velocity);
        BoardPose {
            position: Vector3::new(p.x, p.y + self.lift, p.z),
            basis: transform.basis.columns,
            velocity: Vector3::new(v.x, v.y + self.lift_velocity, v.z),
        }
    }

    /// The skater's final pose after the last tick: what skate-game skins its character
    /// with (`SkaterRuntime::render_pose`, physical output included, ragdoll too).
    pub fn pose(&self) -> SkeletonPose<'_> {
        let frames = &self.skater.animation.evaluator.frames;
        let mut animation_to_world = self.skater.animated_skeleton.roots.animation_to_world;
        animation_to_world[3][1] += self.lift;
        SkeletonPose {
            names: &frames.bone_names,
            parents: &frames.parents,
            globals: &self.skater.render_pose,
            animation_to_world,
        }
    }

    /// Track surface under the board (None in the air or on untagged worlds).
    pub fn surface(&self) -> Option<Surface> {
        self.surface
    }

    /// Set once the board touched out-of-bounds ground or crossed a fall boundary.
    pub fn out_of_bounds(&self) -> bool {
        self.out_of_bounds
    }

    /// Scales the height of ground jumps (ollies, nollies, flip tricks: everything popped
    /// from the ground) relative to stock Skate 3; 1.0 is stock. Air time grows with the
    /// square root. Gravity, grinds and landings are unchanged. Values <= 0 are ignored.
    pub fn set_jump_height_scale(&mut self, scale: f32) {
        if !(scale > 0.0) || !scale.is_finite() {
            return;
        }
        let stock = self.stock_jump;
        let jumps = &mut self.skater.ground_animation_settings;
        for (mode, [min64, min68, max]) in jumps.modes.iter_mut().zip(stock.modes) {
            mode.minimum_height_64 = min64 * scale;
            mode.minimum_height_68 = min68 * scale;
            mode.maximum_height = max * scale;
        }
        jumps.jump.absolute_minimum_height = stock.absolute_minimum * scale;
        jumps.jump.hippy_minimum_height = stock.hippy[0] * scale;
        jumps.jump.hippy_maximum_height = stock.hippy[1] * scale;
    }

    /// Sets how high ground jumps go as a multiple of the stock ollie: 2.0 doubles the
    /// board's rise (stock: 1.16 m on flat ground). Converted to a target-height scale for
    /// `set_jump_height_scale`: Skate aims the centre of mass at the target height, and it
    /// already sits part of the way up when it pops, so the rise grows faster than the
    /// target. Measured on flat ground in Normal mode, standing and rolling alike:
    /// rise = 1.16 m + 1.75 m x (scale - 1), i.e. scale = 1 + (multiplier - 1) x 0.663.
    pub fn set_ollie_height(&mut self, multiplier: f32) {
        if multiplier > 0.0 && multiplier.is_finite() {
            self.set_jump_height_scale((1.0 + (multiplier - 1.0) * OLLIE_RISE_PER_TARGET_SCALE).max(0.05));
        }
    }

    /// Scales the motor's target speed (`physics_mode` `MotorTopSpeed`, km/h; stock Motorized
    /// is 90 km/h = 25 m/s) for every mode; only modes with the motor enabled (Motorized)
    /// use it: hold RB to drive toward it. 1.0 is stock. The motor accelerates by at most
    /// 0.4 m/s per tick and only with two or more wheels on ground flatter than ~49 degrees.
    /// Rebuilds the per-mode/per-surface ground settings, which the physics frame
    /// re-selects every tick.
    pub fn set_motor_speed_scale(&mut self, scale: f32) -> Result<(), String> {
        use skate_data::{attrib_hash::numeric_name, collections::Field};
        if !(scale > 0.0) || !scale.is_finite() {
            return Err(format!("invalid motor speed scale {scale}"));
        }
        let mut data = crate::custom_difficulty::load_collections(&self.asset_root)?;
        for key in crate::difficulty::NATIVE_MODES {
            let speed = data.float("physics_mode", key, "MotorTopSpeed")? * scale;
            // Re-create the stock profile in place: same parent and fields, new speed.
            let (class, name) = (numeric_name("physics_mode"), numeric_name(key));
            let stock = data
                .entries()
                .iter()
                .find(|c| numeric_name(&c.class_name) == class && numeric_name(&c.key) == name)
                .cloned()
                .ok_or_else(|| format!("physics_mode {key} missing"))?;
            let mut fields = stock.fields;
            fields.insert(
                "MotorTopSpeed".into(),
                Field { type_name: "EA::Reflection::Float".into(), data: format!("{:08X}", speed.to_bits()), array: None },
            );
            data.override_profile("physics_mode", key, &stock.parent, fields)?;
        }
        self.skater.ground_profiles = super::ground_runtime::GroundProfiles::load(&data)?;
        Ok(())
    }

    /// Moves the skater onto the ground below (or just above) `point`, facing `heading`
    /// (radians about +Y, 0 = +Z), standing still on the board: Skate's own teleport, the one
    /// its session markers and bail checkpoints use. Takes effect over the next ticks
    /// (state `Teleporting`). Errors when there is no ground within 50 m below `point` + 2 m,
    /// or a teleport is still pending.
    pub fn teleport(&mut self, point: Vector3, heading: f32) -> Result<Vector3, String> {
        self.lift = 0.0;
        self.active = None;
        self.update_moving_ground(point)?;
        let start = Vector3::new(point.x, point.y + 2.0, point.z);
        let end = Vector3::new(point.x, point.y - 50.0, point.z);
        let hit = self
            .physics
            .world
            .query_thin_line(start, end)
            .map_err(|e| e.to_string())?
            .ok_or_else(|| format!("no ground below ({:.1}, {:.1}, {:.1}) m", point.x, point.y, point.z))?;
        let ground = hit.geometry.position;
        let (sin, cos) = heading.sin_cos();
        // Rows: the deck basis columns (right, up, forward), then the position, as skate-game
        // builds its spawn checkpoint (physics/skater.rs).
        let transform = [
            [cos, 0.0, -sin, 0.0],
            [0.0, 1.0, 0.0, 0.0],
            [sin, 0.0, cos, 0.0],
            [ground.x, ground.y, ground.z, 1.0],
        ];
        self.skater.travel(transform, Some([0.0; 3]))?;
        self.out_of_bounds = false;
        Ok(ground)
    }

    /// Places the board (and with it the skater's balance target) at `transform`.
    pub fn set_board_transform(&mut self, transform: RetailAffineTransform) {
        self.physics.board.set_transform(transform);
    }

    /// Track surface within 1.5 m below the deck.
    fn probe_surface(&self) -> Option<Surface> {
        let mut p = self.board().position;
        p.y -= self.lift; // the collision world's frame
        let start = Vector3::new(p.x, p.y + 0.5, p.z);
        let end = Vector3::new(p.x, p.y - 1.5, p.z);
        let hit = self.physics.world.query_thin_line(start, end).ok().flatten()?;
        Surface::from_tag(hit.tag)
    }
}

impl GamePhysics {
    /// Swaps the collision world after loading. Grind rails and grab surfaces belong
    /// to the authored course, so they are cleared with it.
    fn replace_world(&mut self, world: BoardWorld) -> Result<(), String> {
        self.world = world;
        self.grind_world = Arc::new(crate::grind_world::StaticProvider::new(None)?);
        self.offboard_grab_scene = super::offboard::grab_scene::Registry::new(&self.world, Vec::new(), Vec::new())?;
        Ok(())
    }

    /// Puts the board on `spawn` the way skate-game places it on a map's spawn point
    /// (wheels on the ground). Must run before the skater is built from the board.
    fn place_board(&mut self, spawn: Spawn) {
        let lift = self.settings.wheel_radius - self.settings.authored[0].translation.y;
        let (sin, cos) = spawn.heading.sin_cos();
        self.board.set_transform(RetailAffineTransform {
            translation: Vector3::new(spawn.ground.x, spawn.ground.y + lift, spawn.ground.z),
            // Mat3::from_rotation_y columns, as skate-game's map spawn.
            basis: Basis3 { columns: [[cos, 0.0, -sin], [0.0, 1.0, 0.0], [sin, 0.0, cos]] },
        });
    }
}

/// Xbox pad -> the 18 gameplay actions, exactly as skate-game builds them: the retail
/// pad conversion (dead zones, trigger scaling) and `GameplayActions::from_pad`'s slots.
pub fn gameplay_values(pad: &XboxState) -> [f32; 18] {
    let s = skate_core::input::xbox::convert(pad, 0);
    [
        s[16] - s[17], s[18] - s[19], s[6],
        s[20] - s[21], s[22] - s[23], s[7],
        s[10], s[11], s[8], s[9],
        s[0], s[1], s[2], s[3],
        s[14], s[15], s[12], s[13],
    ]
}

fn flat_floor(material: RetailContactMaterial) -> BoardWorld {
    let v = Vector3::new;
    let h = ground::HEIGHT;
    let corners = [v(-50.0, h, -50.0), v(50.0, h, -50.0), v(50.0, h, 50.0), v(-50.0, h, 50.0)];
    // Same winding as skate-game's floor quads (0,2,1 and 0,3,2).
    let triangles = [[0, 2, 1], [0, 3, 2]].map(|t| t.map(|i| corners[i])).to_vec();
    static_world(&triangles, material).expect("flat floor")
}

/// Static triangles -> a world with one authored ground mesh, as skate-game's
/// `ground::build_world` builds its levels (material 0, category 0, no ledges).
pub(crate) fn static_world(triangles: &[[Vector3; 3]], material: RetailContactMaterial) -> Result<BoardWorld, String> {
    let triangles: Vec<WorldTriangle> = triangles
        .iter()
        .map(|vertices| WorldTriangle {
            triangle: triangle_from_volume(*vertices, 0.0, [1.0; 3], TriangleFeature::ONE_SIDED),
            material,
            tag: 0,
        })
        .collect();
    let local_bounds = Bounds::from_points(triangles.iter().flat_map(|t| t.triangle.vertices))
        .ok_or("the world has no collision triangles")?;
    let metadata = QueryMetadata {
        packed_surfaces: vec![0u16; triangles.len()],
        meshes: vec![QueryMesh {
            triangle_range: 0..triangles.len(),
            local_to_world: RetailAffineTransform::IDENTITY,
            world_to_local: RetailAffineTransform::IDENTITY,
            local_bounds,
            matching_group: -1,
            rejection_flags: 0,
            geometry: 1,
            pool: QueryPool::Ground,
        }],
        static_edges: Vec::new(),
        island_flags: 0,
    };
    BoardWorld::with_query_metadata(triangles, metadata).map_err(str::to_string)
}

/// Track triangles -> a world built exactly like a Skate 3 map: they become a
/// portable `.skate` collision mesh and go through skate-game's own
/// `skate_world::collision_world` (1 mm vertex welding, edge convexity and cosines
/// from adjacency so wheels do not catch on internal seams, 64-triangle query meshes).
/// Triangles are first sorted along a Morton curve so those query meshes are compact.
fn track_world(triangles: &[TrackTriangle], material: RetailContactMaterial) -> Result<BoardWorld, String> {
    use skate_data::skate_map::{Collision, Geometry, Material, SkateMap};
    if triangles.is_empty() {
        return Err("the track has no solid triangles".into());
    }
    let centroid = |t: &TrackTriangle| {
        let [a, b, c] = t.vertices;
        [(a.x + b.x + c.x) / 3.0, (a.y + b.y + c.y) / 3.0, (a.z + b.z + c.z) / 3.0]
    };
    let (mut lo, mut hi) = ([f32::MAX; 3], [f32::MIN; 3]);
    for t in triangles {
        let c = centroid(t);
        for i in 0..3 {
            lo[i] = lo[i].min(c[i]);
            hi[i] = hi[i].max(c[i]);
        }
    }
    let morton = |t: &TrackTriangle| {
        let c = centroid(t);
        let cell = |i: usize| (((c[i] - lo[i]) / (hi[i] - lo[i]).max(1e-3)) * 1023.0) as u64;
        let spread = |mut v: u64| {
            let mut out = 0;
            for bit in 0..10 {
                out |= (v & 1) << (3 * bit);
                v >>= 1;
            }
            out
        };
        spread(cell(0)) | spread(cell(1)) << 1 | spread(cell(2)) << 2
    };
    let mut order: Vec<usize> = (0..triangles.len()).collect();
    order.sort_by_key(|&i| morton(&triangles[i]));
    let collision = order
        .iter()
        .map(|&i| {
            let t = &triangles[i];
            Collision {
                points: t.vertices.map(|v| [v.x, v.y, v.z]),
                surface: t.surface.tag(),
                material: 1,
                native_edges: None,
            }
        })
        .collect();
    let map = SkateMap {
        version: 0,
        name: "track".into(),
        spawn: [0.0; 3],
        heading: 0.0,
        environment: Vec::new(),
        // One material, packed surface 0 (Skate audio/physics/pattern 0) everywhere.
        materials: vec![Material {
            name: "track".into(),
            flags: 0,
            friction: 1.0,
            restitution: 0.0,
            color: [1.0; 3],
            roughness: 1.0,
            emissive: 0.0,
            textures: [0; 5],
            indirect_strength: 0.0,
            alpha_mode: 0,
            alpha_cutoff: 0.0,
            audio: 0,
            physics: 0,
            pattern: 0,
            depth_layer: None,
            retail_definition: None,
        }],
        textures: Vec::new(),
        geometry: Geometry { vertices: Vec::new(), indices: Vec::new(), collision },
        rails: Vec::new(),
        doors: Vec::new(),
        lights: Vec::new(),
        routes: Vec::new(),
        extensions: Vec::new(),
    };
    crate::skate_world::collision_world(&map, material)
}

/// Whether the segment `a`..`b` crosses triangle `t` (either side).
fn segment_hits_triangle(a: Vector3, b: Vector3, t: &[Vector3; 3]) -> bool {
    let sub = |p: Vector3, q: Vector3| [p.x - q.x, p.y - q.y, p.z - q.z];
    let cross = |u: [f32; 3], v: [f32; 3]| [u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]];
    let dot = |u: [f32; 3], v: [f32; 3]| u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
    // Möller–Trumbore.
    let dir = sub(b, a);
    let e1 = sub(t[1], t[0]);
    let e2 = sub(t[2], t[0]);
    let p = cross(dir, e2);
    let det = dot(e1, p);
    if det.abs() < 1e-9 {
        return false;
    }
    let s = sub(a, t[0]);
    let u = dot(s, p) / det;
    if !(0.0..=1.0).contains(&u) {
        return false;
    }
    let q = cross(s, e1);
    let v = dot(dir, q) / det;
    if v < 0.0 || u + v > 1.0 {
        return false;
    }
    let along = dot(e2, q) / det;
    (0.0..=1.0).contains(&along)
}
