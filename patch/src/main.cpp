// WiiSkate for the real game: entry point of skate.bin, called by the loader (loader.cpp).
#include "game.h"
#include "hook.h"
#include "skater.h"

// `heap` holds the image itself; it is closed later in the boot, so everything is loaded here.
extern "C" __attribute__((section(".entry"))) void Init(Heap* heap) {
    if (!LoadClips(heap)) {
        OSReport("[skate] clips.bin is missing or from another version: normal karts only\n");
        return;
    }
    ForgetModels();
    InstallHooks();
    InstallTutorial();
    InstallSettings();
    OSReport("[skate] ready\n");
}
