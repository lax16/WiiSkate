//! Stand-in for the slice of Bevy that skate-game's simulation sources touch.
//! Logging goes to stderr, math is glam (as in Bevy), and `Transform` copies Bevy's
//! definition. ECS names (`Res`, `ResMut`) are thin wrappers so the few helper
//! signatures that mention them still type-check. Nothing here schedules or renders.
pub mod math {
    pub use glam::*;
}

mod transform;
pub use transform::Transform;

pub mod log {
    pub use crate::{debug, error, info, info_span, trace, warn};

    /// `info_span!(..).in_scope(f)` just runs `f`.
    pub struct Span;
    impl Span {
        pub fn in_scope<T>(&self, f: impl FnOnce() -> T) -> T {
            f()
        }
        pub fn entered(&self) -> Span {
            Span
        }
    }
    pub mod tracing {
        pub use crate::info_span;
    }
}

/// `SKATE_SIM_VERBOSE=1` turns on info-level logs from the simulation sources.
pub fn verbose() -> bool {
    use std::sync::OnceLock;
    static ON: OnceLock<bool> = OnceLock::new();
    *ON.get_or_init(|| std::env::var_os("SKATE_SIM_VERBOSE").is_some_and(|v| v == "1"))
}

/// Log macros. Plain format strings are formatted; tracing's structured form
/// (`?value`, `field = x`, `%err`, `target: ..`) is printed as source text.
#[doc(hidden)]
#[macro_export]
macro_rules! __skate_log {
    ($level:literal, $fmt:literal $(, $arg:expr)* $(,)?) => {
        eprintln!("[skate-sim] {}{}", $level, format_args!($fmt $(, $arg)*))
    };
    ($level:literal, $($t:tt)*) => {
        eprintln!("[skate-sim] {}{}", $level, stringify!($($t)*))
    };
}
#[macro_export]
macro_rules! info { ($($t:tt)*) => { if $crate::verbose() { $crate::__skate_log!("", $($t)*); } }; }
#[macro_export]
macro_rules! debug { ($($t:tt)*) => {}; }
#[macro_export]
macro_rules! trace { ($($t:tt)*) => {}; }
#[macro_export]
macro_rules! warn { ($($t:tt)*) => { $crate::__skate_log!("warning: ", $($t)*) }; }
#[macro_export]
macro_rules! error { ($($t:tt)*) => { $crate::__skate_log!("error: ", $($t)*) }; }
#[macro_export]
macro_rules! info_span { ($($t:tt)*) => { $crate::log::Span }; }

pub mod ecs {
    /// Read-only resource access, as in Bevy.
    pub struct Res<'w, T> { value: &'w T }
    impl<'w, T> Res<'w, T> { pub fn new(value: &'w T) -> Self { Self { value } } }
    impl<T> std::ops::Deref for Res<'_, T> {
        type Target = T;
        fn deref(&self) -> &T {
            self.value
        }
    }
    /// Mutable resource access, as in Bevy.
    pub struct ResMut<'w, T> { value: &'w mut T }
    impl<'w, T> ResMut<'w, T> { pub fn new(value: &'w mut T) -> Self { Self { value } } }
    impl<T> std::ops::Deref for ResMut<'_, T> {
        type Target = T;
        fn deref(&self) -> &T {
            self.value
        }
    }
    impl<T> std::ops::DerefMut for ResMut<'_, T> {
        fn deref_mut(&mut self) -> &mut T {
            self.value
        }
    }
}

pub mod prelude {
    pub use crate::ecs::{Res, ResMut};
    pub use crate::Transform;
    pub use crate::{debug, error, info, info_span, trace, warn};
    pub use bevy_shim_derive::{Component, Event, Message, Resource};
    pub use glam::{EulerRot, Mat3, Mat4, Quat, Vec2, Vec3, Vec3A, Vec4};

    /// Bevy's `default()` shorthand.
    pub fn default<T: Default>() -> T {
        T::default()
    }
}
