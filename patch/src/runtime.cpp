// What clang may call on its own.
#include "types.h"

extern "C" {
__attribute__((no_builtin("memcpy"))) void* memcpy(void* to, const void* from, size_t n) {
    u8* d = static_cast<u8*>(to);
    const u8* s = static_cast<const u8*>(from);
    while (n >= 4) {
        *reinterpret_cast<u32*>(d) = *reinterpret_cast<const u32*>(s);
        d += 4, s += 4, n -= 4;
    }
    while (n--) *d++ = *s++;
    return to;
}
__attribute__((no_builtin("memset"))) void* memset(void* to, int value, size_t n) {
    u8* d = static_cast<u8*>(to);
    while (n--) *d++ = static_cast<u8>(value);
    return to;
}
}
