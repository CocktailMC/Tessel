//! Main-thread API for Cocktail Tessel.
pub mod graph;
#[cfg(feature = "native")]
mod immediate;
#[cfg(feature = "native")]
pub use immediate::*;
