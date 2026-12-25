//! Reads the files Skate's physics and animations need from an Xbox 360 disc image and converts them
//! into the layout `skate_data` and `skate_sim` load (`<root>/private/...`).
//!
//! The image is XDVDFS (plain, or a full disc with the game partition at a fixed offset). The .big
//! archives are "EB" version 3 with RefPack and chunked compression; this part follows
//! skate-3-rust-engine's tools/owned_game (MIT, Copyright (c) 2026 Skate 3 Custom Engine Layer
//! contributors) and tools/asset_pipeline.
use crate::{Result, attrib};
use serde_json::{Map, Value, json};
use sha2::Digest;
use std::{
    fs::{self, File},
    io::{Read, Seek, SeekFrom},
    path::{Component, Path},
};

const SECTOR: u64 = 2048;

pub fn take(data: &[u8], at: usize, size: usize) -> Result<&[u8]> {
    at.checked_add(size).and_then(|end| data.get(at..end)).ok_or_else(|| format!("a file ends early (at {at:#x})"))
}
fn array<const N: usize>(data: &[u8], at: usize) -> Result<[u8; N]> {
    Ok(take(data, at, N)?.try_into().unwrap())
}
pub fn u16be(data: &[u8], at: usize) -> Result<usize> {
    Ok(u16::from_be_bytes(array(data, at)?) as usize)
}
pub fn u32be(data: &[u8], at: usize) -> Result<usize> {
    Ok(u32::from_be_bytes(array(data, at)?) as usize)
}
pub fn u64be(data: &[u8], at: usize) -> Result<u64> {
    Ok(u64::from_be_bytes(array(data, at)?))
}
fn u32le(data: &[u8], at: usize) -> Result<usize> {
    Ok(u32::from_le_bytes(array(data, at)?) as usize)
}
pub fn text(data: &[u8], at: usize) -> Result<&[u8]> {
    let rest = data.get(at..).unwrap_or_default();
    Ok(&rest[..rest.iter().position(|&b| b == 0).ok_or("a text has no end")?])
}
fn align(value: usize, to: usize) -> usize {
    value.next_multiple_of(to)
}

struct Entry {
    path: String,
    start: u64,
    size: usize,
}
struct Disc {
    file: File,
    entries: Vec<Entry>, // files only
}

impl Disc {
    fn open(path: &Path) -> Result<Self> {
        let mut file = File::open(path).map_err(|e| format!("{}: {e}", path.display()))?;
        // Plain image, then the game partitions of the three disc generations.
        for base in [0, 0x1830_0000, 0xFD9_0000, 0x208_0000] {
            let Ok(volume) = read_at(&mut file, base + 32 * SECTOR, 28) else { continue };
            if volume.starts_with(b"MICROSOFT*XBOX*MEDIA") {
                let mut disc = Disc { file, entries: Vec::new() };
                disc.walk(base, u32le(&volume, 20)?, u32le(&volume, 24)?, "", 0)?;
                return Ok(disc);
            }
        }
        Err(format!("{} is not an Xbox 360 disc image", path.display()))
    }

    fn walk(&mut self, base: u64, sector: usize, size: usize, prefix: &str, depth: u32) -> Result<()> {
        if size == 0 {
            return Ok(());
        }
        if depth > 32 || size > 16 << 20 {
            return Err("the disc's directories are damaged".into());
        }
        let table = read_at(&mut self.file, base + sector as u64 * SECTOR, size)?;
        let (mut open, mut seen) = (vec![0], std::collections::HashSet::new());
        while let Some(at) = open.pop() {
            if at + 14 > table.len() || !seen.insert(at) {
                continue;
            }
            let link = |at| u16::from_le_bytes([table[at], table[at + 1]]) as usize;
            let (left, right, start, length) = (link(at), link(at + 2), u32le(&table, at + 4)?, u32le(&table, at + 8)?);
            if left == 0xFFFF && right == 0xFFFF && start == 0xFFFF_FFFF {
                continue; // padding
            }
            let name: String = take(&table, at + 14, table[at + 13] as usize)?.iter().map(|&b| b as char).collect();
            let path = format!("{prefix}{name}");
            if table[at + 12] & 0x10 != 0 {
                self.walk(base, start, length, &format!("{path}/"), depth + 1)?;
            } else {
                self.entries.push(Entry { path, start: base + start as u64 * SECTOR, size: length });
            }
            open.extend([left, right].iter().filter(|&&l| l != 0 && l != 0xFFFF).map(|l| l * 4));
        }
        Ok(())
    }

    fn read(&mut self, path: &str) -> Result<Vec<u8>> {
        let entry = self.entries.iter().find(|e| e.path.eq_ignore_ascii_case(path))
            .ok_or_else(|| format!("the disc has no {path}: is it Skate 3?"))?;
        read_at(&mut self.file, entry.start, entry.size)
    }
}

fn read_at(file: &mut File, at: u64, size: usize) -> Result<Vec<u8>> {
    let end = file.metadata().map_err(|e| e.to_string())?.len();
    if at + size as u64 > end {
        return Err("the disc image is incomplete".into());
    }
    let mut data = vec![0; size];
    file.seek(SeekFrom::Start(at)).and_then(|_| file.read_exact(&mut data)).map_err(|e| format!("reading the disc image: {e}"))?;
    Ok(data)
}

struct Big {
    data: Vec<u8>,
    entries: Vec<BigEntry>,
}
struct BigEntry {
    path: String,
    offset: usize,
    stored: usize,
    size: usize,
    compression: u8,
}

impl Big {
    fn new(data: Vec<u8>) -> Result<Self> {
        if u32be(&data, 0)? != 0x4542_0003 {
            return Err("an archive on the disc is not in the known format".into());
        }
        let count = u32be(&data, 4)?;
        let head = take(&data, 0, 48)?;
        let (wide, shift) = (head[9] & 1 != 0, head[10]);
        let (index_size, names_size) = (u32be(&data, 12)?, u32be(&data, 16)?);
        let (name_size, folder_size) = (head[20] as usize, head[21] as usize);
        if name_size < 3 || folder_size < 2 || shift > 31 || count > 1_000_000 {
            return Err("an archive on the disc is damaged".into());
        }
        let entry_size = if wide { 20 } else { 16 };
        let compression = 48 + align(entry_size * count, 16);
        let folders = index_size + align(name_size * count, 16);
        let short = |at, size| -> Result<String> {
            let raw = take(&data, at, size)?;
            Ok(String::from_utf8_lossy(raw.split(|&b| b == 0).next().unwrap()).into_owned())
        };
        let entries = (0..count).map(|i| {
            let at = 48 + i * entry_size;
            let declared = u32be(&data, at + 4)?;
            let size = match u32be(&data, at + 8)? { 0 => declared, n => n };
            let name = index_size + i * name_size;
            let folder_at = folders + u16be(&data, name)? * folder_size;
            let folder = if folder_at + folder_size <= index_size + names_size { short(folder_at, folder_size)? } else { String::new() };
            let file = short(name + 2, name_size - 2)?;
            let path = if folder.is_empty() || folder == "." { file } else { format!("{folder}/{file}") };
            Ok(BigEntry {
                path: path.replace('\\', "/"),
                offset: u32be(&data, at)? << shift,
                stored: if declared == 0 { size } else { declared },
                size,
                compression: take(&data, compression + i, 1)?[0],
            })
        }).collect::<Result<_>>()?;
        Ok(Big { data, entries })
    }

    fn read(&self, entry: &BigEntry) -> Result<Vec<u8>> {
        let packed = take(&self.data, entry.offset, entry.stored)?;
        let data = match entry.compression {
            0 => packed.to_vec(),
            1 => refpack(packed, entry.size)?,
            2..=4 => chunks(packed, entry.size)?,
            n => return Err(format!("{}: unknown compression {n}", entry.path)),
        };
        if data.len() != entry.size {
            return Err(format!("{}: unpacked to {} bytes instead of {}", entry.path, data.len(), entry.size));
        }
        Ok(data)
    }

    fn find(&self, wanted: impl Fn(&str) -> bool) -> Result<Vec<u8>> {
        let entry = self.entries.iter().find(|e| wanted(&e.path.to_lowercase())).ok_or("a file is missing in an archive on the disc")?;
        self.read(entry)
    }
}

fn chunks(data: &[u8], size: usize) -> Result<Vec<u8>> {
    let (chunk, count, step) = (u32be(data, 16)?, u32be(data, 20)?, u32be(data, 24)?);
    if !data.starts_with(b"chunkref") || u32be(data, 8)? != 2 || u32be(data, 12)? != size || chunk == 0 || !step.is_power_of_two() || step > 4096 {
        return Err("invalid chunk header".into());
    }
    let (mut out, mut at) = (Vec::with_capacity(size), 28);
    for _ in 0..count {
        let start = align(at + 8, step);
        let (packed_size, method) = (u32be(data, start - 8)?, u32be(data, start - 4)?);
        let packed = take(data, start, packed_size)?;
        let expected = chunk.min(size - out.len());
        let before = out.len();
        match method {
            0 | 4 => out.extend(packed),
            2 => out.extend(refpack(packed, expected)?),
            3 => {
                flate2::read::ZlibDecoder::new(packed).take(expected as u64 + 1).read_to_end(&mut out).map_err(|e| format!("invalid zlib data: {e}"))?;
            }
            n => return Err(format!("unknown chunk compression {n}")),
        }
        if out.len() - before != expected {
            return Err("a chunk has the wrong size".into());
        }
        at = start + packed_size;
    }
    Ok(out)
}

/// EA's RefPack, with or without its 0x10FB / 0x90FB header.
fn refpack(data: &[u8], size: usize) -> Result<Vec<u8>> {
    let mut at = match take(data, 0, 2)? {
        [0x10, 0xFB] => 5,
        [0x90, 0xFB] => 6,
        _ => 0,
    };
    let mut out: Vec<u8> = Vec::with_capacity(size);
    while at < data.len() {
        let code = data[at] as usize;
        let more = |n: usize| -> Result<usize> { Ok(take(data, at + n, 1)?[0] as usize) };
        let (length, literal, distance, count) = match code {
            0..0x80 => (2, code & 3, ((code & 0x60) << 3) + more(1)? + 1, ((code >> 2) & 7) + 3),
            0x80..0xC0 => (3, more(1)? >> 6, ((more(1)? & 0x3F) << 8) + more(2)? + 1, (code & 0x3F) + 4),
            0xC0..0xE0 => (4, code & 3, ((code & 0x10) << 12) + (more(1)? << 8) + more(2)? + 1, ((code & 0x0C) << 6) + more(3)? + 5),
            0xE0..0xFC => (1, ((code & 0x1F) << 2) + 4, 0, 0),
            _ => (1, code & 3, 0, 0),
        };
        out.extend(take(data, at + length, literal)?);
        at += length + literal;
        if count > 0 && distance > out.len() || out.len() + count > size {
            return Err("invalid RefPack data".into());
        }
        for _ in 0..count {
            out.push(out[out.len() - distance]);
        }
        if code >= 0xFC {
            break;
        }
    }
    if out.len() == size { Ok(out) } else { Err(format!("RefPack data unpacked to {} bytes instead of {size}", out.len())) }
}

fn write(folder: &Path, path: &str, data: &[u8]) -> Result<()> {
    let relative = Path::new(path);
    if path.contains(':') || !relative.components().all(|c| matches!(c, Component::Normal(_))) {
        return Err(format!("unsafe path {path:?} in an archive"));
    }
    let target = folder.join(relative);
    fs::create_dir_all(target.parent().unwrap()).and_then(|_| fs::write(&target, data)).map_err(|e| format!("{}: {e}", target.display()))
}

/// Skate's display names for the trick labels, from two tables with the same keys.
fn trick_names(miscboot: &Big) -> Result<Value> {
    let table = |folder: &str| -> Result<Vec<(usize, String)>> {
        let raw = miscboot.find(|p| p.contains(&format!("/{folder}/")) && p.contains("_global_"))?;
        if u32le(&raw, 0)? != 0x39000 {
            return Err("unknown language table".into());
        }
        let (count, index, strings) = (u32le(&raw, 8)?, u32le(&raw, 12)? + 8, u32le(&raw, 16)? + 8);
        (0..count).map(|i| {
            let value = text(&raw, strings + u32le(&raw, index + i * 8 + 4)?)?;
            Ok((u32le(&raw, index + i * 8)?, value.iter().map(|&b| b as char).collect())) // Latin-1
        }).collect()
    };
    let english: std::collections::HashMap<_, _> = table("english")?.into_iter().collect();
    let names: Map<String, Value> = table("labels")?.into_iter()
        .filter_map(|(key, label)| Some((label.trim().to_string(), english.get(&key)?.clone().into())))
        .filter(|(label, _)| label.starts_with("ID_TRICK")).collect();
    Ok(json!({"language": "english", "names": names}))
}

/// The physics skeletons in the animation bank.
fn skeletons(bank: &[u8]) -> Result<Value> {
    let name = |at: usize, words: usize| -> Result<String> {
        let mut out = String::new();
        for i in 0..words {
            let (mut word, mut divisor) = (u32be(bank, at + 4 * i)?, 38usize.pow(5));
            while divisor > 0 && word / divisor > 0 {
                out.push(*b"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ_".get(word / divisor - 1).ok_or("invalid bone name")? as char);
                word %= divisor;
                divisor /= 38;
            }
        }
        Ok(out)
    };
    // The engine checks that the skeletons belong to the bank.
    let hex: String = sha2::Sha256::digest(bank).iter().map(|b| format!("{b:02x}")).collect();
    let end = u32be(bank, 0)?;
    if u32be(bank, 4)? != 1 {
        return Err("unknown animation bank version".into());
    }
    let (mut at, mut out) = (48, Vec::new());
    while at < end {
        let size = u32be(bank, at)?;
        if size < 48 || size % 16 != 0 {
            return Err("invalid animation bank".into());
        }
        if u32be(bank, at + 4)? == 5 {
            let payload = (at + 55) & !15;
            let bones = (0..u32be(bank, payload)?).map(|i| {
                let bone = payload + 16 + i * 112;
                let words = (0..28).map(|w| u32be(bank, bone + 4 * w)).collect::<Result<Vec<_>>>()?;
                Ok(json!({"name": name(bone + 92, 5)?, "source_offset": bone, "words": words}))
            }).collect::<Result<Vec<_>>>()?;
            out.push(json!({"name": name(at + 16, 6)?, "source_offset": at, "bones": bones}));
        }
        at += size;
    }
    Ok(json!({"version": 1, "source_sha256": hex, "skeletons": out}))
}

/// Fills `root` from the disc image.
pub fn convert(image: &Path, root: &Path) -> Result<()> {
    let mut disc = Disc::open(image)?;
    let private = root.join("private");
    let stock = private.join("stock");
    let miscload = Big::new(disc.read("data/big/miscload.big")?)?;
    for entry in &miscload.entries {
        write(&stock, &entry.path, &miscload.read(entry)?)?;
    }
    let miscboot = Big::new(disc.read("data/big/miscboot.big")?)?;
    write(&stock, "data/config/input.cfg", &miscboot.find(|p| p == "data/config/input.cfg")?)?;
    // Some animation banks are loose files on the disc.
    let loose: Vec<String> = disc.entries.iter().map(|e| e.path.clone()).filter(|p| p.to_lowercase().starts_with("data/anim/")).collect();
    for path in loose {
        write(&stock, &path, &disc.read(&path)?)?;
    }
    let db = Big::new(disc.read("data/big/db.big")?)?;
    let part = |name: &str| db.find(|p| p.rsplit('/').next() == Some(name));
    let collections = attrib::convert([part("skaterschema.vlt")?, part("skaterschema.bin")?], [part("skatercollections.vlt")?, part("skatercollections.bin")?])?;
    let json = |value: &Value| value.to_string().into_bytes();
    write(&stock, "skater-collections.json", &json(&collections))?;
    let bank = fs::read(stock.join("data/anim/OnBoard.abin")).map_err(|e| format!("OnBoard.abin: {e}"))?;
    write(&stock, "physics-skeletons.json", &json(&skeletons(&bank)?))?;
    write(&private, "trick_names.json", &json(&trick_names(&miscboot)?))?;
    // The character model is never opened, but has to exist.
    write(&private, "skater.glb", b"")?;
    write(&private, "game.json", &json(&json!({
        "version": 1, "character_scene": "private/skater.glb", "initial_animation": "R_IDLE_HCOM_000",
        "action_graph": "private/stock/data/state/ActionGraph_OnBoard.stategraph",
        "motion_graph": "private/stock/data/state/MotionGraph_OnBoard.stategraph"})))
}
