//! Stand-in for skate-game's crash_context: the desktop game records recent state
//! requests for its crash dialog. Nothing to record here.
use skate_core::player::state::PhysicalStateId;

pub(crate) fn requested(_tick: u64, _from: PhysicalStateId, _to: PhysicalStateId) {}
