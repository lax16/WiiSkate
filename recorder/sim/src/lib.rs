//! Headless Skate 3 simulation for WiiSkate.
//!
//! The simulation itself is skate-game's code: build.rs mirrors the modules it needs
//! (physics, animation graphs, camera, gesture input, scoring) and removes their Bevy
//! plugin glue; `stubs/` stands in for desktop-only modules they name. See build.rs.
#![allow(dead_code, unused_imports, unused_variables, unused_mut, unused_macros, unexpected_cfgs)]
#![allow(clippy::all)]

include!(concat!(env!("OUT_DIR"), "/src/root.rs"));

pub use physics::headless::{BoardPose, Mode, MovingGround, Score, Skater, SkeletonPose, Spawn, Surface, Track, TrackTriangle, World, gameplay_values, trick_text, trick_text_with, TrickNames};
pub use skate_core::{input::xbox::XboxState, math::Vector3, player::state::PhysicalStateId};
