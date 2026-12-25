//! Stand-in for skate-game's apt_vm (the Flash-like HUD movie VM): just the value type
//! the scoring code fills in for the HUD.
#[derive(Clone, Debug, Default, PartialEq)]
pub enum Value {
    #[default]
    Undefined,
    Number(f64),
    Bool(bool),
    Text(String),
    Object(usize),
}
