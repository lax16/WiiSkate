//! `#[derive(Resource)]` and friends: marker derives that generate nothing.
use proc_macro::TokenStream;

#[proc_macro_derive(Resource)]
pub fn derive_resource(_: TokenStream) -> TokenStream { TokenStream::new() }

#[proc_macro_derive(Component)]
pub fn derive_component(_: TokenStream) -> TokenStream { TokenStream::new() }

#[proc_macro_derive(Message)]
pub fn derive_message(_: TokenStream) -> TokenStream { TokenStream::new() }

#[proc_macro_derive(Event)]
pub fn derive_event(_: TokenStream) -> TokenStream { TokenStream::new() }
