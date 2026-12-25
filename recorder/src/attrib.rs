//! Skate's settings database (AttribSys, 64-bit, big-endian) as JSON; follows
//! skate-3-rust-engine's tools/asset_pipeline/vlt.py, whose layout reference is NFSTools/VaultLib (MIT).
//! Names are stored as hashes: they are looked up in the engine's list and in the files' own texts.
use crate::{Result, disc::{take, text, u16be, u32be, u64be}};
use serde_json::{Map, Value, json};
use std::collections::HashMap;

const NAMES: &str = include_str!("../../skate-3-rust-engine/tools/asset_pipeline/names.txt");
const TEXT: &str = "EA::Reflection::Text";

fn hash(text: &str) -> u64 {
    if text.is_empty() {
        return 0;
    }
    fn mix(v: &mut [u64; 3]) {
        for (i, shift) in [43i32, -9, 8, 38, -23, 5, 35, -49, 11, 12, -18, 22].into_iter().enumerate() {
            let (who, next, last) = (i % 3, v[(i + 1) % 3], v[(i + 2) % 3]);
            let mixed = if shift < 0 { last << -shift } else { last >> shift };
            v[who] = v[who].wrapping_sub(next).wrapping_sub(last) ^ mixed;
        }
    }
    let word = |b: &[u8]| b.iter().rev().fold(0u64, |w, &b| w << 8 | b as u64);
    let mut v = [0xABCD_EF00_1122_3344, 0xABCD_EF00_1122_3344, 0x9E37_79B9_7F4A_7C13u64];
    let blocks = text.as_bytes().chunks_exact(24);
    let tail = blocks.remainder();
    for block in blocks {
        for i in 0..3 {
            v[i] = v[i].wrapping_add(word(&block[i * 8..i * 8 + 8]));
        }
        mix(&mut v);
    }
    let part = |from: usize, to: usize| word(&tail[from.min(tail.len())..to.min(tail.len())]);
    v[0] = v[0].wrapping_add(part(0, 8));
    v[1] = v[1].wrapping_add(part(8, 16));
    v[2] = v[2].wrapping_add(text.len() as u64).wrapping_add(part(16, 24) << 8);
    mix(&mut v);
    v[2]
}

struct Vault {
    vlt: Vec<u8>,
    bin: Vec<u8>,
    exports: Vec<(u64, usize)>, // kind, offset
}

impl Vault {
    fn new([vlt, bin]: [Vec<u8>; 2]) -> Result<Self> {
        let mut v = Vault { vlt, bin, exports: Vec::new() };
        let mut at = 0;
        while at < v.vlt.len() {
            let (tag, size) = (u32be(&v.vlt, at)?, u32be(&v.vlt, at + 4)?);
            if size < 8 {
                return Err("invalid settings database".into());
            }
            take(&v.vlt, at, size)?;
            match tag {
                0x5074_724E => { // PtrN: pointers to fill in
                    let mut in_vlt = false;
                    for p in (at + 8..at + size).step_by(16) {
                        let (offset, kind, index) = (u32be(&v.vlt, p)?, u16be(&v.vlt, p + 4)?, u16be(&v.vlt, p + 6)?);
                        let to = u64be(&v.vlt, p + 8)? as u32;
                        match kind {
                            0 => break,
                            2 => in_vlt = index == 0,
                            1 | 3 => {
                                let target = if in_vlt { &mut v.vlt } else { &mut v.bin };
                                take(target, offset, 4)?;
                                target[offset..offset + 4].copy_from_slice(&if kind == 1 { 0 } else { to }.to_be_bytes());
                            }
                            4 => {}
                            n => return Err(format!("unknown pointer kind {n} in the settings database")),
                        }
                    }
                }
                0x4578_704E => { // ExpN
                    let count = u64be(&v.vlt, at + 8)? as usize;
                    if count > (size - 16) / 24 {
                        return Err("invalid settings database".into());
                    }
                    v.exports = (0..count).map(|i| at + 16 + i * 24).map(|e| Ok((u64be(&v.vlt, e + 8)?, u32be(&v.vlt, e + 20)?))).collect::<Result<_>>()?;
                }
                0x456E_6443 => break, // EndC
                _ => {}
            }
            at += size;
        }
        Ok(v)
    }
}

/// Names in a file: a letter or _, then 1 to 180 more characters, then a zero.
fn names_in(data: &[u8], add: &mut impl FnMut(&str)) {
    let allowed = |b: u8| b.is_ascii_alphanumeric() || b"_:./ -".contains(&b);
    for run in data.split(|&b| b == 0) {
        let start = run.iter().rposition(|&b| !allowed(b)).map_or(0, |p| p + 1).max(run.len().saturating_sub(181));
        if let Some(first) = run[start..].iter().position(|&b| b.is_ascii_alphabetic() || b == b'_') {
            if run.len() - start - first >= 2 {
                add(std::str::from_utf8(&run[start + first..]).unwrap());
            }
        }
    }
}

struct Field {
    kind: u64,
    offset: usize,
    size: usize,
    flags: u8, // 1 = array, 2 = in the collection's fixed part
    alignment: u8,
}

fn hex(data: &[u8]) -> String {
    data.iter().map(|b| format!("{b:02X}")).collect()
}
fn pointed(bin: &[u8], at: usize) -> Result<String> {
    if at == 0 {
        return Ok(String::new());
    }
    String::from_utf8(text(bin, at)?.to_vec()).map_err(|e| e.to_string())
}

pub fn convert(schema: [Vec<u8>; 2], collections: [Vec<u8>; 2]) -> Result<Value> {
    let (s, c) = (Vault::new(schema)?, Vault::new(collections)?);
    let mut lookup: HashMap<u64, String> = HashMap::new();
    let mut add = |name: &str| { lookup.insert(hash(name), name.to_string()); };
    NAMES.lines().for_each(&mut add);
    names_in(&s.bin, &mut add);
    names_in(&c.bin, &mut add);
    let name = |lookup: &HashMap<u64, String>, key: u64| match key {
        0 => String::new(),
        _ => lookup.get(&key).cloned().unwrap_or_else(|| format!("Hash_{key:016X}")),
    };

    let mut classes: HashMap<u64, Vec<(u64, Field)>> = HashMap::new();
    for &(_, at) in s.exports.iter().filter(|e| e.0 == 0x2A78_95AC_4A87_6152) {
        let (count, fields) = (u32be(&s.vlt, at + 12)?, u32be(&s.vlt, at + 16)?);
        let fields = (0..count).map(|i| fields + i * 24).map(|f| {
            let bytes = take(&s.bin, f, 24)?;
            Ok((u64be(&s.bin, f)?, Field { kind: u64be(&s.bin, f + 8)?, offset: u16be(&s.bin, f + 16)?, size: u16be(&s.bin, f + 18)?, flags: bytes[22], alignment: bytes[23] }))
        }).collect::<Result<_>>()?;
        classes.insert(u64be(&s.vlt, at)?, fields);
    }

    let mut rows = Vec::new();
    for &(_, at) in c.exports.iter().filter(|e| e.0 == 0xAD30_3B8F_42B3_307E) {
        let (key, class, parent) = (u64be(&c.vlt, at)?, u64be(&c.vlt, at + 8)?, u64be(&c.vlt, at + 16)?);
        let (count, types, fixed) = (u32be(&c.vlt, at + 32)?, u16be(&c.vlt, at + 38)?, u32be(&c.vlt, at + 40)?);
        let fields = classes.get(&class).ok_or("a collection of an unknown class")?;
        let mut out = Map::new();
        let mut value = |key: u64, f: &Field, data: &[u8], at: usize, inline: bool| -> Result<()> {
            let kind = name(&lookup, f.kind);
            let is_array = f.flags & 1 != 0;
            let mut entry;
            if kind == TEXT && !is_array {
                let raw = pointed(&c.bin, u32be(data, at)?)?;
                if raw.is_ascii() && !raw.is_empty() {
                    lookup.insert(hash(&raw), raw.clone());
                }
                entry = json!({"type": kind, "data": raw});
            } else {
                entry = json!({"type": kind, "data": hex(take(data, at, if inline { 4 } else { f.size })?)});
                if is_array {
                    let (capacity, used, stride) = (u16be(data, at)?, u16be(data, at + 2)?, u16be(data, at + 4)?);
                    if used > capacity || stride != f.size || stride == 0 || f.alignment > 16 {
                        return Err("invalid array in the settings database".into());
                    }
                    let (mut cursor, mut items, mut texts) = (at + 8, Vec::new(), Vec::new());
                    for i in 0..capacity {
                        cursor = cursor.next_multiple_of(1 << f.alignment);
                        let raw = take(data, cursor, stride)?;
                        if i < used {
                            items.push(hex(raw));
                            if kind == TEXT {
                                texts.push(pointed(&c.bin, u32be(raw, 0)?)?);
                            }
                        }
                        cursor += stride;
                    }
                    entry["array"] = json!({"capacity": capacity, "element_size": stride, "alignment": 1 << f.alignment, "items": items});
                    if kind == TEXT {
                        entry["array"]["text_items"] = json!(texts);
                    }
                }
            }
            out.insert(name(&lookup, key), entry);
            Ok(())
        };
        if fixed != 0 {
            for (key, f) in fields.iter().filter(|(_, f)| f.flags & 2 != 0) {
                value(*key, f, &c.bin, fixed + f.offset, false)?;
            }
        }
        for i in 0..count {
            let node = at + 48 + types * 8 + i * 16;
            let key = u64be(&c.vlt, node)?;
            let (_, f) = fields.iter().find(|(k, _)| *k == key).ok_or("an unknown field in the settings database")?;
            if f.size <= 4 && f.flags & 1 == 0 {
                value(key, f, &c.vlt, node + 8, true)?;
            } else {
                value(key, f, &c.bin, u32be(&c.vlt, node + 8)?, false)?;
            }
        }
        rows.push((name(&lookup, class), key, parent, out));
    }
    let rows: Vec<Value> = rows.into_iter().map(|(class, key, parent, fields)| json!({
        "class": class, "key": name(&lookup, key), "parent": name(&lookup, parent), "fields": fields,
        "source": "skatercollections.vlt", "sha256": ""})).collect();
    Ok(json!({"version": 1, "collections": rows}))
}
