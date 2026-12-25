#pragma once
#include "types.h"

// skate.bin, written by ../build.py. Linked at kImageBase; the loader applies the relocations.
constexpr u32 kImageMagic = 0x534B4154; // "SKAT"
constexpr u32 kImageBase = 0x81000000;

struct Image {
    u32 magic;
    u32 init;       // offset of the entry function
    u32 relocs;     // offset of the relocations
    u32 relocCount;
};
enum : u32 { kRelocWord = 0, kRelocLow = 1, kRelocHighAdjusted = 2, kRelocBranchOut = 3 };
struct Reloc {
    u32 where; // type << 24 | offset in the image
    u32 value; // target as linked (the game's address for kRelocBranchOut)
};
