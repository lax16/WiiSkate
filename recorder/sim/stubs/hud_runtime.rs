//! Stand-in for skate-game's hud_runtime: the record scoring publishes for the HUD
//! (scores, multiplier, current trick name). Same fields as upstream.
use crate::apt_vm::Value;

#[derive(Clone, Debug, Default)]
pub struct Input {
    pub sequence_score: i32,
    pub line_score: i32,
    pub sequence_timer: i32,
    pub line_time: f32,
    pub line_capacity: f32,
    pub multiplier: f32,
    pub clean: bool,
    pub sketchy: bool,
    pub stance: [bool; 4],
    pub trick_name: String,
    pub trick_metrics: [Value; 5],
    pub context_tricks: Vec<Value>,
}
