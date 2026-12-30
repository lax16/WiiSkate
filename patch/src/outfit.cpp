// Peach, Daisy and Rosalina ride in their biker suits: their dress has no legs under it. The suit's
// model is in the archive of the same driver on a Standard Bike, with the same bones, so the kart
// archive's animations (which the game looks up by itself) fit. Without that file, or the memory
// for it, they keep the dress. The vehicle menu has both outfits in one model: see Rig.
#include "game.h"
#include "hook.h"
#include "mdl.h"
#include "skater.h"

extern "C" {
void* HeapAlloc(u32 size, s32 align, Heap* heap); // EGG::Heap::Alloc; no heap: the current one
void HeapFree(void* p, Heap* heap);               // EGG::Heap::Free
bool ModelDirector_Bind(void** file, const char* name, void** textures, u32 flags); // links it up for drawing
}

namespace {

constexpr u32 kDriverModels = 0x62726573; // "bres"

const char* SuitOf(u32 character) {
    switch (character) {
    case 15: return "ma_bike-ds";
    case 16: return "ma_bike-pc";
    case 23: return "la_bike-rs";
    default: return nullptr;
    }
}

u32 Word(const u8* p) { return static_cast<u32>(p[0]) << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// Unpacks a file (Yaz0) from its start on, reading it piece by piece.
class Unpacker {
public:
    bool Open(const char* path) {
        const s32 entry = DVDConvertPathToEntrynum(path);
        m_open = entry >= 0 && DVDFastOpen(entry, &m_file);
        m_at = 0;
        m_left = 0;
        m_ok = m_open;
        u8 header[16];
        for (u8& b : header) {
            b = Next();
        }
        m_ok = m_ok && Word(header) == 0x59617A30; // "Yaz0"
        m_size = Word(header + 4);
        return m_ok;
    }
    ~Unpacker() {
        if (m_open) {
            DVDClose(&m_file);
        }
    }
    u32 Size() const { return m_size; }
    // Up to `end` bytes of the unpacked file; what is there already is continued.
    bool Unpack(u8* to, u32& have, u32 end) {
        while (have < end && m_ok) {
            if (m_copy) {
                to[have] = to[have - m_distance];
                ++have, --m_copy;
                continue;
            }
            if (!m_bits) {
                m_code = Next();
                m_bits = 8;
            }
            const bool plain = m_code & 0x80;
            m_code = static_cast<u8>(m_code << 1);
            --m_bits;
            if (plain) {
                to[have++] = Next();
                continue;
            }
            const u32 a = Next(), b = Next();
            m_distance = ((a & 15) << 8 | b) + 1;
            m_copy = a >> 4 ? (a >> 4) + 2 : Next() + 0x12u;
            m_ok = m_ok && m_distance <= have;
        }
        return m_ok;
    }

private:
    u8 Next() {
        if (!m_left) {
            const u32 rest = m_at < m_file.length ? m_file.length - m_at : 0;
            const u32 size = rest < sizeof(s_piece) ? (rest + 31) & ~31u : sizeof(s_piece);
            if (!m_ok || !rest || DVDReadPrio(&m_file, s_piece, static_cast<s32>(size), static_cast<s32>(m_at), 2) <= 0) {
                m_ok = false;
                return 0;
            }
            m_at += size;
            m_next = s_piece;
            m_left = size;
        }
        --m_left;
        return *m_next++;
    }
    alignas(32) static u8 s_piece[0x2000];
    DVDFileInfo m_file;
    bool m_open, m_ok;
    u32 m_at, m_left, m_size;
    const u8* m_next;
    u32 m_copy = 0, m_distance = 0, m_bits = 0;
    u8 m_code = 0;
};
alignas(32) u8 Unpacker::s_piece[0x2000];

// The driver's models in the biker suit, in memory of the race scene; null if that is impossible.
void* LoadSuit(const char* name) {
    char path[40];
    u32 n = 0;
    const auto add = [&](const char* text) {
        while (*text) {
            path[n++] = *text++;
        }
    };
    add("/Race/Kart/");
    add(name);
    add(".szs"); // in splitscreen too: the simple models (_2, _4) are for the CPUs and the distance
    path[n] = 0;

    Unpacker file;
    if (!file.Open(path)) {
        return nullptr;
    }
    // The archive (U8): header with the nodes' offset +0x04, nodes of 12 bytes: name (24 bits), start,
    // size; the root's size is their number. The names follow. The driver is the first file.
    alignas(4) u8 head[0x400];
    u32 have = 0;
    if (!file.Unpack(head, have, 0x20) || At(head, 0) != 0x55AA382D) {
        return nullptr;
    }
    const u32 nodes = At(head, 4), all = At(head, 8), data = At(head, 12);
    if (nodes != 0x20 || all > sizeof(head) - nodes || data < nodes + all || data > sizeof(head) || !file.Unpack(head, have, data)) {
        return nullptr;
    }
    const u32 count = At(head, nodes + 8);
    if (count > all / 12) {
        return nullptr;
    }
    u32 start = 0, size = 0;
    for (u32 i = 1; i < count; ++i) {
        const u32 node = nodes + 12 * i, text = nodes + 12 * count + (At(head, node) & 0xFFFFFF);
        if (text < data && Same(reinterpret_cast<const char*>(head + text), "driver_model.brres")) {
            start = At(head, node + 4);
            size = At(head, node + 8);
        }
    }
    if (start != data || size < 0x40 || start + size > file.Size()) {
        return nullptr;
    }
    // Unpacking looks back up to 4096 bytes, at the head too: it goes before the models.
    const u32 room = (data + 31) & ~31u;
    u8* memory = static_cast<u8*>(HeapAlloc(room + ((size + 31) & ~31u), 32, nullptr));
    if (!memory) {
        LOG("no memory for %s\n", path);
        return nullptr;
    }
    u8* archive = memory + room - data;
    for (u32 i = 0; i < data; ++i) {
        archive[i] = head[i];
    }
    if (!file.Unpack(archive, have, start + size) || At(archive, start) != kDriverModels) {
        HeapFree(memory, nullptr);
        return nullptr;
    }
    DCFlushRange(archive + start, size);
    LOG("biker suit: %s, %u bytes\n", path, size);
    return archive + start;
}

} // namespace

// Kart::BRRESHandle::LoadDriverBRRES: +0x00 the file with the driver's models, used right afterwards.
HOOK(0x80576E90, void, LoadDriverBrres, (void** self, u32 player, void* light)) {
    LoadDriverBrres_original(self, player, light); // also links up the animations' textures
    const char* suit = player < kMaxPlayers && WantsSkateboard(player) ? SuitOf(At(g_racedata, 0x20 + 0x8 + player * 0xF0 + 0xC)) : nullptr;
    if (!suit) {
        return;
    }
    if (void* models = LoadSuit(suit)) {
        self[0] = models;
        ModelDirector_Bind(self, "driver_model.brres", nullptr, 0);
    }
}
