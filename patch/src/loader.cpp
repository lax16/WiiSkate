// WiiSkate for the real game: the loader, the only code patched into main.dol (PAL).
//
// Riivolution writes it over the unused debugger vectors at 0x80004000 and redirects the call in
// StrapScene::LinkModule (0x800074C4) that loads and links StaticR.rel. Afterwards the payload
// (/skate/skate.bin) is loaded behind it into the same heap (which the game closes later), relocated
// and started; its init then patches both modules. If anything is missing the game starts normally.
#include "game.h"
#include "image.h"

struct ModuleLinker;

extern "C" s32 ModuleLinker_Link(ModuleLinker* self, Heap* heap, u32 module); // 0 = done

extern "C" __attribute__((section(".entry"))) s32 LinkAndLoad(ModuleLinker* self, Heap* heap, u32 module) {
    const s32 result = ModuleLinker_Link(self, heap, module);
    alignas(32) DVDFileInfo file;
    const s32 entry = result == 0 && module == 1 ? DVDConvertPathToEntrynum("/skate/skate.bin") : -1;
    if (entry >= 0 && DVDFastOpen(entry, &file)) {
        const u32 size = (file.length + 31) & ~31u;
        Image* image = static_cast<Image*>(heap->table->alloc(heap, size, 32));
        const bool read = image && DVDReadPrio(&file, image, size, 0, 2) > 0;
        DVDClose(&file);
        if (read && image->magic == kImageMagic) {
            u8* base = reinterpret_cast<u8*>(image);
            const u32 delta = reinterpret_cast<u32>(base) - kImageBase;
            const Reloc* r = reinterpret_cast<const Reloc*>(base + image->relocs);
            for (u32 i = 0; i < image->relocCount; ++i, ++r) {
                u8* at = base + (r->where & 0x00FFFFFF);
                const u32 value = r->value + delta;
                switch (r->where >> 24) {
                case kRelocWord: *reinterpret_cast<u32*>(at) = value; break;
                case kRelocLow: *reinterpret_cast<u16*>(at) = static_cast<u16>(value); break;
                case kRelocHighAdjusted: *reinterpret_cast<u16*>(at) = static_cast<u16>((value + 0x8000) >> 16); break;
                case kRelocBranchOut: { // to the game: the target stays, the caller moved
                    u32& code = *reinterpret_cast<u32*>(at);
                    code = (code & 0xFC000003) | ((r->value - reinterpret_cast<u32>(at)) & 0x03FFFFFC);
                    break;
                }
                }
            }
            DCFlushRange(base, size);
            ICInvalidateRange(base, size);
            OSReport("[skate] loaded at %p, %u bytes\n", base, size);
            reinterpret_cast<void (*)(Heap*)>(base + image->init)(heap);
        } else {
            OSReport("[skate] skate.bin could not be loaded (memory %p)\n", image);
        }
    }
    return result;
}
