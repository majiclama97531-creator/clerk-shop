// Clerk Shop: reads a store's own list of racks from its data file in memory.
//
// Every store has a data file with one entry per rack: root > ... > points >
// item, each with a position and the key of the section the rack sells. The
// shop's scripts read it when the store loads, long before the player is near
// the racks. In memory (build 1.0.2.1):
//   manager +0x08 Holder** files, +0x10 u16 count;  Holder +0x88 File*
//   File    +0x08 Data*, +0x10 u32 id, +0x2D bit 0 = loaded
//   Data    +0x04 u32 value count, +0x08 values (0x10 each), +0x28 vectors (12 bytes each),
//           +0x44 u32 entry count, +0x48 entries (0x10 each)
//   value   +0x00 u32 name, +0x04 u32 hash, +0x08 u32 vector index, +0x0C u8 kind (1 = vector)
//   entry   +0x00 u32 name, +0x04 u16 parent, +0x06 u16 first child, +0x08 u16 next,
//           +0x0C u16 first value, +0x0E u8 value count
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace clerk {

constexpr uint32_t rack_section_field = 0x15906666u;
constexpr uint32_t for_women = 0xB7272037u, for_men = 0x294A7B74u; // a rack for one character only
constexpr uint16_t no_entry = 0xFFFFu;

// The file has a section's key as text, a signed decimal number ("155551730"), and
// keeps the hash of that text. This is the hash for a key.
inline uint32_t section_code(uint32_t key)
{
    char text[12]{};
    int n = std::snprintf(text, sizeof(text), "%d", static_cast<int32_t>(key));
    uint32_t h = 0u;
    for (int i = 0; i < n; ++i) {
        h += static_cast<uint8_t>(text[i]);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

struct RackPoint {
    uint32_t code = 0u, gender = 0u; // the section's code; gender 0 = for both
    float x = 0.f, y = 0.f, z = 0.f;
    bool placed = false;
};

struct StoreFile {
    uint32_t id = 0u, kind = 0u; // kind: the name of the entry below the root
    std::vector<RackPoint> racks;
};

// Copies n bytes out of the game's memory; false if they cannot be read.
using ReadFn = bool (*)(const void* from, void* to, std::size_t n);

enum class ReadResult { not_ready, no_racks, ok };

inline ReadResult read_store_file(const uint8_t* manager, uint32_t id, ReadFn read, StoreFile& out)
{
    const auto get = [read](const uint8_t* at, auto& v) { return at != nullptr && read(at, &v, sizeof(v)); };
    out = StoreFile{};
    const uint8_t *files = nullptr, *file = nullptr, *data = nullptr;
    uint16_t file_count = 0u;
    if (!manager || !get(manager + 0x08, files) || !get(manager + 0x10, file_count))
        return ReadResult::not_ready;
    for (uint16_t i = 0u; i < file_count && !file; ++i) {
        const uint8_t *holder = nullptr, *f = nullptr;
        uint32_t its_id = 0u;
        if (get(files + std::size_t{i} * 8u, holder) && holder && get(holder + 0x88, f) && f && get(f + 0x10, its_id) && its_id == id)
            file = f;
    }
    uint8_t flags = 0u;
    if (!file || !get(file + 0x2D, flags) || (flags & 1u) == 0u || !get(file + 0x08, data) || !data)
        return ReadResult::not_ready;

    struct Value { uint32_t name, hash, index; uint8_t kind, is_hash; uint16_t pad; };
    struct Entry { uint32_t name; uint16_t parent, child, next, prev, first; uint8_t count, pad; };
    static_assert(sizeof(Value) == 0x10 && sizeof(Entry) == 0x10);
    uint32_t value_count = 0u, entry_count = 0u;
    const uint8_t *values_at = nullptr, *vectors_at = nullptr, *entries_at = nullptr;
    if (!get(data + 0x04, value_count) || !get(data + 0x08, values_at) || !get(data + 0x28, vectors_at) ||
        !get(data + 0x44, entry_count) || !get(data + 0x48, entries_at))
        return ReadResult::not_ready;
    if (value_count == 0u || entry_count == 0u || value_count > 200000u || entry_count >= no_entry)
        return ReadResult::no_racks;
    std::vector<Value> values(value_count);
    if (!values_at || !read(values_at, values.data(), values.size() * sizeof(Value)))
        return ReadResult::not_ready;
    bool any = false;
    for (const Value& v : values)
        any = any || v.name == rack_section_field;
    if (!any)
        return ReadResult::no_racks;
    std::vector<Entry> entries(entry_count);
    if (!entries_at || !read(entries_at, entries.data(), entries.size() * sizeof(Entry)))
        return ReadResult::not_ready;

    const auto position = [&](uint32_t e, RackPoint& p) {
        for (uint32_t v = entries[e].first; !p.placed && v < uint32_t{entries[e].first} + entries[e].count && v < value_count; ++v) {
            float at[3]{};
            if (values[v].kind != 1u || !vectors_at || !read(vectors_at + std::size_t{values[v].index} * 12u, at, sizeof(at)) ||
                !std::isfinite(at[0]) || !std::isfinite(at[1]) || !std::isfinite(at[2]))
                continue;
            p.x = at[0];
            p.y = at[1];
            p.z = at[2];
            p.placed = true;
        }
    };
    out.id = id;
    if (entries[0].child < entry_count)
        out.kind = entries[entries[0].child].name;
    for (uint32_t e = 0u; e < entry_count; ++e) {
        RackPoint p{};
        for (uint32_t v = entries[e].first; v < uint32_t{entries[e].first} + entries[e].count && v < value_count; ++v) {
            if (values[v].name == rack_section_field)
                p.code = values[v].hash;
            else if (values[v].hash == for_women || values[v].hash == for_men)
                p.gender = values[v].hash;
        }
        if (p.code == 0u)
            continue;
        position(e, p);
        uint32_t steps = 0u; // the position may be in an entry of its own, below or above
        for (uint32_t c = entries[e].child; !p.placed && c < entry_count && steps < 64u; c = entries[c].next, ++steps)
            position(c, p);
        if (!p.placed && entries[e].parent < entry_count)
            position(entries[e].parent, p);
        out.racks.push_back(p);
    }
    return out.racks.empty() ? ReadResult::no_racks : ReadResult::ok;
}

// A rack the player has been near: what it sells and where it stands.
struct KnownRack { uint32_t section; float x, y; };

inline bool is_at(const RackPoint& p, const KnownRack& k)
{
    return p.placed && p.code == section_code(k.section) && std::fabs(p.x - k.x) < 2.f && std::fabs(p.y - k.y) < 2.f;
}

// Which file belongs to the store with this rack? By the rack's own place; if the
// file has other coordinates, by the sections of all racks known there.
inline const StoreFile* find_store(const std::vector<StoreFile>& files, const KnownRack& here, const std::vector<KnownRack>& known)
{
    const StoreFile* best = nullptr;
    std::size_t best_hits = 0u;
    for (const auto& f : files) {
        std::size_t hits = 0u;
        for (const auto& p : f.racks)
            hits += is_at(p, here) ? 1000u : 0u;
        if (hits == 0u)
            continue;
        for (const auto& k : known)
            for (const auto& p : f.racks)
                if (is_at(p, k)) { ++hits; break; }
        if (hits > best_hits) { best_hits = hits; best = &f; }
    }
    if (best)
        return best;
    std::vector<uint32_t> sections;
    for (const auto& k : known) {
        bool have = false;
        for (uint32_t s : sections)
            have = have || s == k.section;
        if (!have)
            sections.push_back(k.section);
    }
    if (sections.size() < 3u)
        return nullptr;
    for (const auto& f : files) {
        std::size_t found = 0u;
        for (uint32_t s : sections)
            for (const auto& p : f.racks)
                if (p.code == section_code(s)) { ++found; break; }
        if (found != sections.size())
            continue;
        if (best)
            return nullptr; // two stores fit: no guessing
        best = &f;
    }
    return best;
}

} // namespace clerk
