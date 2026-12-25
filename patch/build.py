#!/usr/bin/env python3
"""Compiles the Riivolution patch: loader.bin (main.dol) and skate.bin (loaded at run time).

usage: build.py OUT_DIR [--define NAME[=VALUE]]...
"""
import argparse
import pathlib
import shutil
import struct
import subprocess

SRC = pathlib.Path(__file__).resolve().parent / "src"
FLAGS = ["--target=powerpc-unknown-eabi", "-mcpu=750", "-std=c++20", "-O2", "-ffreestanding", "-nostdlib",
         "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-fno-asynchronous-unwind-tables",
         "-fno-stack-protector", "-fno-pic", "-ffp-contract=fast", "-mno-altivec",
         "-Wall", "-Wextra", "-Werror", "-Wno-unused-parameter", "-fno-strict-aliasing", "-fno-math-errno"]
LOADER_AT, LOADER_ROOM = 0x80004000, 0x80005F34 - 0x80004000  # unused debugger vectors
CALL_SITE, ENTRY_WORD = 0x800074C4, 0x48000001
KINDS = {1: 0, 4: 1, 6: 2, 10: 3}  # R_PPC_ADDR32, ADDR16_LO, ADDR16_HA, REL24 -> image.h


def tool(name):
    for candidate in (name, f"/usr/lib/llvm-19/bin/{name}", f"{name}-19"):
        if path := shutil.which(candidate):
            return path
    raise SystemExit(f"{name} not found (LLVM with the PowerPC target is needed)")


def run(*args):
    subprocess.run([str(a) for a in args], check=True)


def link(out, name, objects, script):
    elf = out / f"{name}.elf"
    run(tool("ld.lld"), "--emit-relocs", "--no-relax", "-e", "0", "-T", SRC / script, SRC / "game.ld", "-o", elf, *objects)
    data = elf.read_bytes()
    shoff, = struct.unpack_from(">I", data, 0x20)
    shnum, _ = struct.unpack_from(">HH", data, 0x30)
    sections = [struct.unpack_from(">10I", data, shoff + 40 * i) for i in range(shnum)]
    images = [s for s in sections if s[1] == 1 and s[2] & 2 and s[5]]
    if len(images) != 1:
        raise SystemExit(f"{name}: expected one loaded section, got {len(images)}")
    image = images[0]
    base, body = image[3], bytearray(data[image[4]:image[4] + image[5]])
    symbols = {}
    symtab = next(s for s in sections if s[1] == 2)
    names = sections[symtab[6]][4]
    relocs = []
    for i in range(symtab[5] // 16):
        st_name, value, _, _, _, shndx = struct.unpack_from(">IIIBBH", data, symtab[4] + 16 * i)
        end = data.index(b"\0", names + st_name)
        symbols[i] = (data[names + st_name:end].decode(), value, shndx)
    for s in sections:
        if s[1] != 4 or sections[s[7]] is not image:
            continue
        for k in range(s[5] // 12):
            where, info, addend = struct.unpack_from(">IIi", data, s[4] + 12 * k)
            symbol, value, shndx = symbols[info >> 8]
            kind, target = info & 0xFF, (value + addend) & 0xFFFFFFFF
            outside = shndx == 0xFFF1 and not base <= target < base + len(body)
            if kind == 10 and not outside or kind == 11 or kind == 26 or kind != 10 and outside:
                continue  # moves along with the image, or a fixed address of the game
            if kind not in KINDS:
                raise SystemExit(f"{name}: relocation type {kind} against {symbol} is not supported")
            relocs.append((KINDS[kind] << 24 | where - base, target))
    entry = next(v for n, v, _ in symbols.values() if n in ("Init", "LinkAndLoad"))
    return base, body, relocs, entry


def main():
    p = argparse.ArgumentParser()
    p.add_argument("out", type=pathlib.Path)
    p.add_argument("--define", action="append", default=[])
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    objects = []
    for source in sorted(SRC.glob("*.cpp")):
        obj = a.out / f"{source.stem}.o"
        run(tool("clang++"), *FLAGS, *(f"-D{d}" for d in a.define), "-c", source, "-o", obj)
        objects.append(obj)
    loader = a.out / "loader.o"
    objects.remove(loader)
    header = a.out / "header.s"
    header.write_text('.section .header, "a"\n.space 16\n')
    run(tool("clang"), *FLAGS[:2], "-c", header, "-o", a.out / "header.o")

    base, body, relocs, entry = link(a.out, "loader", [loader], "loader.ld")
    if base != LOADER_AT or len(body) > LOADER_ROOM or entry != base:
        raise SystemExit(f"loader: {len(body)} bytes at {base:#x}, entry {entry:#x}")
    (a.out / "loader.bin").write_bytes(body)
    call = ENTRY_WORD | (LOADER_AT - CALL_SITE) & 0x03FFFFFC
    print(f"loader.bin: {len(body)} bytes; call at {CALL_SITE:#x} becomes {call:08X}")
    (a.out / "call.txt").write_text(f"{call:08X}\n")

    base, body, relocs, entry = link(a.out, "skate", [a.out / "header.o", *objects], "image.ld")
    struct.pack_into(">4I", body, 0, 0x534B4154, entry - base, len(body), len(relocs))
    for r in relocs:
        body += struct.pack(">II", *r)
    (a.out / "skate.bin").write_bytes(body)
    print(f"skate.bin: {len(body)} bytes, {len(relocs)} relocations")


if __name__ == "__main__":
    main()
