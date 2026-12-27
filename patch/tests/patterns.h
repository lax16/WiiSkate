#pragma once
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "../src/flick.h"

static Pattern patterns[96];
static u32 total, misses;
const Pattern* Patterns(u32& count, u32& maximumMisses) {
    count = total;
    maximumMisses = misses;
    return patterns;
}

static u32 readWord(FILE* file) {
    unsigned char b[4];
    if (fread(b, 1, 4, file) != 4) std::abort();
    return (u32(b[0]) << 24) | (b[1] << 16) | (b[2] << 8) | b[3];
}

static void loadPatterns() {
    FILE* file = fopen("prebuilt/sd/wiiskate/clips.bin", "rb");
    if (!file) std::abort();
    fseek(file, 8, SEEK_SET);
    total = readWord(file);
    const u32 offset = readWord(file);
    misses = readWord(file);
    assert(total <= 96);
    fseek(file, offset, SEEK_SET);
    for (u32 i = 0; i < total; ++i) {
        Pattern& pattern = patterns[i];
        for (size_t j = 0; j < sizeof(Pattern); j += 4) {
            u32 word = readWord(file);
            __builtin_memcpy(reinterpret_cast<u8*>(&pattern) + j, &word, 4);
        }
        assert(pattern.trick < kTricks && pattern.count >= 2 && pattern.count <= 4);
    }
    fclose(file);
    assert(total > 0);
}
