#pragma once
typedef unsigned char u8;
typedef signed char s8;
typedef unsigned short u16;
typedef signed short s16;
typedef unsigned int u32;
typedef signed int s32;
typedef float f32;
typedef decltype(sizeof(0)) size_t;
static_assert(sizeof(u32) == 4 && sizeof(void*) == 4);
