#pragma once
// Functions of the game used by the patch. Addresses (PAL) are in game.ld.
#include "types.h"

struct Heap {
    struct Table {
        void* unused[5];
        void* (*alloc)(Heap*, u32 size, s32 align); // +0x14
        void (*free)(Heap*, void*);                 // +0x18
    }* table;
};
struct DVDFileInfo {
    u8 block[0x30];
    u32 start;  // +0x30
    u32 length; // +0x34
    void* callback;
};
static_assert(sizeof(DVDFileInfo) == 0x3C);

extern "C" {
void OSReport(const char* format, ...) __attribute__((format(printf, 1, 2)));
s32 DVDConvertPathToEntrynum(const char* path);
s32 DVDFastOpen(s32 entry, DVDFileInfo* file);
s32 DVDReadPrio(DVDFileInfo* file, void* to, s32 size, s32 offset, s32 priority);
s32 DVDClose(DVDFileInfo* file);
void DCFlushRange(const void* start, u32 size);
void ICInvalidateRange(const void* start, u32 size);
}

struct PADStatus {
    u16 button;
    s8 stickX, stickY;
    s8 substickX, substickY;
    u8 triggerL, triggerR, analogA, analogB;
    s8 err;
};
static_assert(sizeof(PADStatus) == 12);
enum : u16 { PAD_BUTTON_LEFT = 1, PAD_BUTTON_RIGHT = 2, PAD_BUTTON_DOWN = 4, PAD_BUTTON_UP = 8, PAD_TRIGGER_Z = 0x10,
             PAD_TRIGGER_R = 0x20, PAD_TRIGGER_L = 0x40, PAD_BUTTON_A = 0x100, PAD_BUTTON_B = 0x200,
             PAD_BUTTON_X = 0x400, PAD_BUTTON_Y = 0x800, PAD_BUTTON_START = 0x1000 };

// What the Wii Remote driver reports with a Classic Controller plugged in; sticks have y up.
struct WPADCLStatus {
    u8 remote[0x28];
    u8 dev;          // +0x28: 2 = Classic Controller
    s8 err;          // +0x29: 0 = fine
    u16 buttons;     // +0x2A
    s16 leftX, leftY, rightX, rightY; // +0x2C, 10 bits
    u8 triggerL, triggerR;            // +0x34
    u8 format;       // +0x36: 6 to 8 have the Classic Controller's part
    u8 pad;
};
static_assert(sizeof(WPADCLStatus) == 0x38);
enum : u16 { CLASSIC_BUTTON_X = 0x0008, CLASSIC_BUTTON_A = 0x10, CLASSIC_BUTTON_Y = 0x20, CLASSIC_BUTTON_B = 0x40,
             CLASSIC_TRIGGER_R = 0x200, CLASSIC_TRIGGER_L = 0x2000, CLASSIC_TRIGGER_ZL = 0x0080 };
extern "C" void KPADGetUnifiedWpadStatus(s32 channel, WPADCLStatus* to, u32 count); // the latest first

extern "C" {
// Every object of a kart (Kart::Link and what derives from it) starts with the pointer to its parts.
void KartLink_SetDamageType(void* link, s32 type); // 0 = as a banana does
void* KartLink_GetTrick(void* link);
// nw4r::g3d::ResShp::Init: writes the addresses of its vertex arrays into an object's setup display list.
void ResShp_Init(void* const* object);
extern u8* g_racedata;    // Racedata*
extern u8* g_raceManager; // RaceManager*
extern u8* g_input;       // Input::Manager*
extern u8* g_sectionManager;
extern f32 g_coastFactor; // speed kept per frame without A or B (0.98)
}
