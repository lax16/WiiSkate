#pragma once
#include "types.h"

// Replaces a function of the game. `Name_original` calls the original.
//
//   HOOK(0x805788DC, void, KartUpdate, (void* self)) { KartUpdate_original(self); ... }
//
// The function's first instruction (`stwu r1, -n(r1)`, with two exceptions: InstallHooks) moves into a trampoline and a
// branch takes its place. The stub around the replacement keeps the second half of the game's
// callee-saved paired-single registers, which clang knows nothing about.
struct Hook {
    u32 address;
    void* stub;
    u32* trampoline; // 2 words
};

#define HOOK(ADDRESS, RESULT, NAME, PARAMETERS)                                                        \
    extern "C" u32 NAME##_trampoline[2];                                                               \
    extern "C" void NAME##_stub();                                                                     \
    extern "C" RESULT NAME##_body PARAMETERS;                                                          \
    asm(".section .text\n.global " #NAME "_stub\n" #NAME "_stub:\n"                                    \
        "  mflr 0\n  stw 0, 4(1)\n  stwu 1, -304(1)\n  addi 11, 1, 8\n  bl SavePairs\n"                 \
        "  bl " #NAME "_body\n  addi 11, 1, 8\n  bl RestorePairs\n"                                    \
        "  addi 1, 1, 304\n  lwz 0, 4(1)\n  mtlr 0\n  blr\n"                                           \
        ".section .data\n.balign 4\n.global " #NAME "_trampoline\n" #NAME "_trampoline:\n  .long 0, 0\n"); \
    __attribute__((section(".hooks"), used)) static const Hook NAME##_hook = {ADDRESS,                 \
        reinterpret_cast<void*>(NAME##_stub), NAME##_trampoline};                                      \
    static RESULT(*const NAME##_original) PARAMETERS = reinterpret_cast<RESULT(*) PARAMETERS>(NAME##_trampoline); \
    extern "C" RESULT NAME##_body PARAMETERS

void InstallHooks();
// One instruction, if the game has the expected one there.
bool Patch(u32 address, u32 expected, u32 instruction);
