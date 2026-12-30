#include "hook.h"

#include "game.h"

// f14-f31, both halves: 18 x (stfd, psq_st) at r11. psq uses GQR0 (floats, as the game sets it).
asm(R"(
.section .text
.global SavePairs
SavePairs:
.set i, 14
.rept 18
  .long 0xD8000000 | (i << 21) | (11 << 16) | ((i-14)*16)
  .long 0xF0000000 | (i << 21) | (11 << 16) | ((i-14)*16+8)
.set i, i+1
.endr
  blr
.global RestorePairs
RestorePairs:
.set i, 14
.rept 18
  .long 0xE0000000 | (i << 21) | (11 << 16) | ((i-14)*16+8)
  .long 0xC8000000 | (i << 21) | (11 << 16) | ((i-14)*16)
.set i, i+1
.endr
  blr
)");

extern "C" const Hook __hooks_start[], __hooks_end[];

static void Write(u32 address, u32 instruction) {
    *reinterpret_cast<u32*>(address) = instruction;
    DCFlushRange(reinterpret_cast<void*>(address), 4);
    ICInvalidateRange(reinterpret_cast<void*>(address), 4);
}

static u32 Branch(u32 from, u32 to) {
    return 0x48000000 | ((to - from) & 0x03FFFFFC);
}

bool Patch(u32 address, u32 expected, u32 instruction) {
    if (*reinterpret_cast<u32*>(address) != expected) {
        return false;
    }
    Write(address, instruction);
    return true;
}

void InstallHooks() {
    for (const Hook* h = __hooks_start; h != __hooks_end; ++h) {
        const u32 first = *reinterpret_cast<u32*>(h->address);
        // stwu r1, or the first ones of BMGHolder::GetMsgId and UpDownControl::SelectInitial (lwz r5,
        // 0x10(r3); stw r4, 0x208(r3)): they can move. Anything else: another
        // mod was here first, or not this game version.
        if (first >> 16 != 0x9421 && first != 0x80A30010 && first != 0x90830208) {
            OSReport("[skate] %08x starts with %08x: not hooked\n", h->address, first);
            continue;
        }
        const u32 t = reinterpret_cast<u32>(h->trampoline);
        Write(t, first);
        Write(t + 4, Branch(t + 4, h->address + 4));
        Write(h->address, Branch(h->address, reinterpret_cast<u32>(h->stub)));
    }
}
