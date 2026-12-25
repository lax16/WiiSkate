//! Makes clips.bin for the WiiSkate Riivolution patch from the user's own Skate 3 disc image: reads
//! the game's data (disc.rs), lets the Skate engine ride and do every trick, and records it (clips.rs).
mod attrib;
mod clips;
mod disc;

use std::path::{Path, PathBuf};

pub type Result<T> = std::result::Result<T, String>;

const USAGE: &str = "usage: wiiskate-recorder <Skate 3 disc image> [clips.bin]

Writes the animations for the WiiSkate Riivolution patch. Without a second argument the file goes to
sd/wiiskate/clips.bin next to this program if that folder exists, otherwise into the current folder.";

pub const STACK: usize = 16 << 20;

/// Deleted again when the program ends, also after an error.
struct Temporary(PathBuf);
impl Drop for Temporary {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.0);
    }
}

fn target() -> PathBuf {
    let card = std::env::current_exe().ok().and_then(|p| Some(p.parent()?.join("sd/wiiskate")));
    card.filter(|p| p.is_dir()).unwrap_or_default().join("clips.bin")
}

fn run(image: &Path, out: &Path) -> Result<()> {
    let work = Temporary(std::env::temp_dir().join(format!("wiiskate-recorder-{}", std::process::id())));
    println!("Reading {} ...", image.display());
    disc::convert(image, &work.0)?;
    println!("Recording the animations (messages about SKATE_PHYSICS_MODE are normal) ...");
    let root = work.0.clone();
    // The engine needs more stack than a Windows program's main thread has.
    let recording = std::thread::Builder::new().stack_size(STACK).spawn(move || clips::record(&root)).map_err(|e| e.to_string())?;
    let file = recording.join().map_err(|_| "the recording failed (see above)")?;
    std::fs::write(out, &file).map_err(|e| format!("{}: {e}", out.display()))?;
    println!("Wrote {} ({} bytes). It contains Skate 3 animations: do not share it.", out.display(), file.len());
    Ok(())
}

fn main() {
    let arguments: Vec<_> = std::env::args_os().skip(1).collect();
    let help = arguments.first().is_none_or(|a| a == "-h" || a == "--help") || arguments.len() > 2;
    let result = if help {
        Err(USAGE.to_string())
    } else {
        run(Path::new(&arguments[0]), &arguments.get(1).map_or_else(target, PathBuf::from))
    };
    if let Err(e) = &result {
        eprintln!("{}{e}", if help { "" } else { "Error: " });
    }
    // An image dropped onto the program on Windows: its window would close at once.
    if cfg!(windows) && arguments.len() < 2 {
        println!("Press Enter to close.");
        let _ = std::io::stdin().read_line(&mut String::new());
    }
    std::process::exit(result.is_err() as i32);
}
