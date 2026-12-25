//! skate-game's simulation sources name a few plain data types from skate-mods.
//! These four upstream files hold them and need neither Lua nor the asset loaders.
#![allow(dead_code)]
#[path = "../../../skate-3-rust-engine/crates/skate-mods/src/extensions.rs"]
pub mod extensions;
#[path = "../../../skate-3-rust-engine/crates/skate-mods/src/lua_list.rs"]
pub mod lua_list;
#[path = "../../../skate-3-rust-engine/crates/skate-mods/src/presentation.rs"]
pub mod presentation;
#[path = "../../../skate-3-rust-engine/crates/skate-mods/src/schema.rs"]
pub mod schema;
