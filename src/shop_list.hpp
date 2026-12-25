// Clerk Shop: turns one shop section into a list of everything the shop sells.
//
// The game's shop menu is built when it opens, from a tree in memory:
//   database +0x10 set records (0x28 each), +0x18 u16 count
//   record   +0x00 u32 set, +0x08 Node** roots, +0x10 u16 count
//   Node     +0x00 u32 key, +0x18 Node** children, +0x20 u16 count,
//            +0x28 items (0x18 each, u32 item first), +0x30 u16 count (0x38 bytes)
// A rack opens the section with its own key. For the clerk, that section is
// replaced by a stand-in that is a plain list like any other, only with the
// items of every section that are sold here. The game then draws each item with
// its own picture, name and price. (Sections as entries have no picture.)
// No game node is edited: only the pointer to the section is swapped, and it is
// put back afterwards.
//
// With a mod that fills the racks itself (ExtendedShops), a merged list would show
// only part of it, and the whole store at once is more than the game can load.
// Then the stand-in is a copy of one other section under the rack's own key
// (open_as), and the menu's questions about the rack's section are passed on with
// the wanted one (real_section): the game and the other mod answer as they do at
// that section's own rack. The player picks the section from a list at the clerk.
#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace clerk {

constexpr uint32_t wardrobe_root = 0x8B4AFEEFu; // the home wardrobe, never touched
constexpr std::size_t node_size = 0x38u, record_stride = 0x28u, entry_size = 0x18u, max_items = 4000u;
// The game loads the clothes of a whole list together, into a table of fixed size,
// and stops itself when that is full: seen with 493 items. Real stores sell up to
// about 90 in all, but mods can add thousands. Above many_items the list is cut to
// few_items, shared out fairly: small sections stay whole, big ones give their
// first ones, which are the store's own. The rest is at the racks.
constexpr std::size_t many_items = 150u, few_items = 90u;
constexpr uint16_t max_count = 4096u;
constexpr std::size_t max_sections = 128u;

template <typename T>
T rd(const uint8_t* p)
{
    T v{};
    std::memcpy(&v, p, sizeof(T));
    return v;
}

inline bool sane(const void* p)
{
    const auto v = reinterpret_cast<uintptr_t>(p);
    return v >= 0x10000u && v < 0x00007FFFFFFF0000ull && (v & 7u) == 0u;
}

enum class SwapResult { ok, no_database, no_menu, no_section, has_tabs, nothing_else };

struct SwapReport {
    SwapResult result = SwapResult::no_database;
    uint32_t items = 0u;    // items in the clerk's menu
    uint32_t own = 0u;      // of them from the rack's own section
    uint32_t sections = 0u; // sections they come from
    uint32_t leaves = 0u;   // sections the whole tree has
    uint32_t cut = 0u;      // sections that did not fit whole
};

#pragma warning(push)
#pragma warning(disable : 4324) // padded for the alignment of the nodes: meant
class ShopList {
public:
    // Does the shop sell this item from this section?
    using Sells = bool (*)(void* user, uint32_t item, uint32_t section);

    [[nodiscard]] bool active() const { return slot_ != nullptr; }

    // Is this an item the stand-in lists? The shop asks "is item I sold from
    // section S", and an item from another section would get a no.
    [[nodiscard]] bool lists(uint32_t set, uint32_t section, uint32_t item) const
    {
        const std::size_t n = listed_.load(std::memory_order_acquire);
        return n != 0u && set == set_ && section == section_ && std::binary_search(sorted_.begin(), sorted_.begin() + n, item);
    }

    // Call on the game's script thread, inside a fault guard.
    SwapReport open(uint8_t* db, uint32_t set, uint32_t section, Sells sells, void* user)
    {
        SwapReport rep{};
        uint8_t* root = nullptr;
        if (uint8_t** slot = locate(db, set, section, root, rep))
            swap_in(root, slot, set, section, sells, user, rep);
        return rep;
    }

    using Sections = std::array<uint32_t, max_sections>;

    // The sections of this menu that sell something, in the game's own order.
    std::size_t sections(uint8_t* db, uint32_t set, uint32_t section, Sells sells, void* user, Sections& out)
    {
        SwapReport rep{};
        uint8_t* root = nullptr;
        std::size_t n = 0u;
        if (locate(db, set, section, root, rep))
            collect(root, sells, user, out, n, 0);
        return n;
    }

    // How many items the game's own list of `want` has now.
    std::size_t count(uint8_t* db, uint32_t set, uint32_t section, uint32_t want)
    {
        SwapReport rep{};
        uint8_t* root = nullptr;
        uint8_t** at = locate(db, set, section, root, rep) ? find(root, want, 0) : nullptr;
        return at ? rd<uint16_t>(*at + 0x30u) : 0u;
    }

    // The rack of `section` shows another section, whole, as that one's own rack would.
    // One section at a time: the game prepares every item of a menu at once, and all
    // sections of a big store together (as tabs) are more than it can take.
    SwapReport open_as(uint8_t* db, uint32_t set, uint32_t section, uint32_t want)
    {
        SwapReport rep{};
        uint8_t* root = nullptr;
        uint8_t** slot = locate(db, set, section, root, rep);
        if (!slot)
            return rep;
        uint8_t** from = want == section ? nullptr : find(root, want, 0);
        uint8_t** below = nullptr;
        if (!from || children(*from, below) != 0u) {
            rep.result = SwapResult::nothing_else;
            return rep;
        }
        node_.fill(0u);
        std::memcpy(node_.data(), *from, node_size);
        std::memcpy(node_.data(), &section, 4u);
        original_ = *slot;
        slot_ = slot;
        set_ = set;
        section_ = section;
        want_ = want;
        alias_.store(section, std::memory_order_release);
        publish(slot, node_.data());
        rep.result = SwapResult::ok;
        return rep;
    }

    // The section the menu means when it asks for the rack's own.
    [[nodiscard]] uint32_t real_section(uint32_t set, uint32_t section) const
    {
        const uint32_t as = alias_.load(std::memory_order_acquire);
        return as != 0u && section == as && set == set_ ? want_ : section;
    }

    // Puts the section back, unless the game has replaced it since.
    bool close(uint8_t* db)
    {
        uint8_t** slot = slot_;
        slot_ = nullptr; // first, so a fault below cannot repeat for ever
        listed_.store(0u, std::memory_order_release);
        alias_.store(0u, std::memory_order_release);
        if (!slot || !db || db != db_ || rd<uint8_t*>(db + 0x10u) != recs_ || rd<uint16_t>(db + 0x18u) != rec_count_ ||
            *slot != node_.data())
            return false;
        publish(slot, original_);
        return true;
    }

private:
    // Where the tree points to the section; nullptr with the reason in `rep`.
    uint8_t** locate(uint8_t* db, uint32_t set, uint32_t section, uint8_t*& root, SwapReport& rep)
    {
        if (active() || section == 0u || !sane(db))
            return nullptr;
        auto* recs = rd<uint8_t*>(db + 0x10u);
        const auto n = rd<uint16_t>(db + 0x18u);
        if (!sane(recs) || n == 0u || n >= max_count)
            return nullptr;
        rep.result = SwapResult::no_menu;
        for (uint16_t i = 0u; i < n; ++i) {
            const uint8_t* rec = recs + std::size_t{i} * record_stride;
            if (rd<uint32_t>(rec) != set)
                continue;
            auto** roots = rd<uint8_t**>(rec + 0x08u);
            const auto nr = rd<uint16_t>(rec + 0x10u);
            if (!sane(roots) || nr == 0u || nr >= max_count)
                return nullptr;
            rep.result = SwapResult::no_section;
            for (uint16_t j = 0u; j < nr; ++j) {
                if (!sane(roots[j]) || rd<uint32_t>(roots[j]) == wardrobe_root)
                    continue;
                uint8_t** slot = find(roots[j], section, 0);
                if (!slot)
                    continue;
                db_ = db;
                recs_ = recs;
                rec_count_ = n;
                root = roots[j];
                return slot;
            }
            return nullptr;
        }
        return nullptr;
    }

    static constexpr int max_depth = 8;

    static void publish(uint8_t** slot, uint8_t* value)
    {
        std::atomic_ref<uint8_t*>(*slot).store(value, std::memory_order_release);
    }

    static uint16_t children(const uint8_t* node, uint8_t**& kids)
    {
        kids = rd<uint8_t**>(node + 0x18u);
        const auto nk = rd<uint16_t>(node + 0x20u);
        return sane(kids) && nk < max_count ? nk : uint16_t{0};
    }

    static uint8_t** find(uint8_t* node, uint32_t key, int depth)
    {
        uint8_t** kids = nullptr;
        const uint16_t nk = depth < max_depth ? children(node, kids) : uint16_t{0};
        for (uint16_t k = 0u; k < nk; ++k) {
            if (!sane(kids[k]))
                continue;
            if (rd<uint32_t>(kids[k]) == key)
                return &kids[k];
            if (uint8_t** hit = find(kids[k], key, depth + 1))
                return hit;
        }
        return nullptr;
    }

    struct Gather { Sells sells; void* user; std::size_t count; std::size_t runs; };

    // Adds what the shop sells from one section, each item once.
    void take(const uint8_t* leaf, Gather& g, SwapReport& rep)
    {
        const auto* items = rd<uint8_t*>(leaf + 0x28u);
        const auto ni = rd<uint16_t>(leaf + 0x30u);
        if (!sane(items) || ni == 0u)
            return;
        const auto key = rd<uint32_t>(leaf);
        const std::size_t before = g.count;
        for (uint16_t e = 0u; e < ni && g.count < max_items; ++e) {
            if (g.count - before > few_items) // one more than can stay: enough to know it is cut
                break;
            const uint8_t* entry = items + std::size_t{e} * entry_size;
            const auto item = rd<uint32_t>(entry);
            const auto end = sorted_.begin() + g.count;
            const auto at = std::lower_bound(sorted_.begin(), end, item);
            if ((at != end && *at == item) || !g.sells(g.user, item, key))
                continue;
            std::copy_backward(at, end, end + 1);
            *at = item;
            std::memcpy(items_.data() + g.count++ * entry_size, entry, entry_size);
        }
        if (g.count != before) {
            ++rep.sections;
            runs_[g.runs++] = static_cast<uint16_t>(g.count - before);
        }
    }

    // Too many for the game: cuts the big sections down until all fit.
    void trim(Gather& g, SwapReport& rep)
    {
        if (g.count <= many_items)
            return;
        std::size_t each = few_items;
        for (; each > 1u; --each) {
            std::size_t sum = 0u;
            for (std::size_t r = 0u; r < g.runs; ++r)
                sum += std::min<std::size_t>(runs_[r], each);
            if (sum <= few_items)
                break;
        }
        std::size_t from = 0u, to = 0u;
        for (std::size_t r = 0u; r < g.runs; ++r) {
            const std::size_t keep = std::min<std::size_t>({runs_[r], each, few_items - to});
            if (keep < runs_[r])
                ++rep.cut;
            for (std::size_t i = 0u; i < keep; ++i, ++to) {
                std::memmove(items_.data() + to * entry_size, items_.data() + (from + i) * entry_size, entry_size);
                sorted_[to] = rd<uint32_t>(items_.data() + to * entry_size);
            }
            from += runs_[r];
            if (r == 0u && rep.own != 0u)
                rep.own = static_cast<uint32_t>(keep);
        }
        g.count = to;
        std::sort(sorted_.begin(), sorted_.begin() + to);
    }

    void gather(uint8_t* node, const uint8_t* own, Gather& g, SwapReport& rep, int depth)
    {
        uint8_t** kids = nullptr;
        const uint16_t nk = depth < max_depth ? children(node, kids) : uint16_t{0};
        for (uint16_t k = 0u; k < nk; ++k) {
            uint8_t** below = nullptr;
            if (!sane(kids[k]))
                continue;
            if (children(kids[k], below) != 0u) {
                gather(kids[k], own, g, rep, depth + 1);
                continue;
            }
            ++rep.leaves;
            if (kids[k] != own)
                take(kids[k], g, rep);
        }
    }

    void swap_in(uint8_t* root, uint8_t** slot, uint32_t set, uint32_t section, Sells sells, void* user, SwapReport& rep)
    {
        uint8_t* leaf = *slot;
        uint8_t** below = nullptr;
        if (children(leaf, below) != 0u) {
            rep.result = SwapResult::has_tabs;
            return;
        }
        Gather g{sells, user, 0u, 0u};
        take(leaf, g, rep); // what the player stands next to comes first
        rep.own = static_cast<uint32_t>(g.count);
        gather(root, leaf, g, rep, 0);
        trim(g, rep);
        rep.items = static_cast<uint32_t>(g.count);
        if (rep.items <= rep.own) {
            rep.result = SwapResult::nothing_else;
            return;
        }
        std::memcpy(node_.data(), leaf, node_size);
        const uint8_t* list = items_.data();
        const auto cnt = static_cast<uint16_t>(g.count);
        std::memcpy(node_.data() + 0x28u, &list, sizeof(list));
        std::memcpy(node_.data() + 0x30u, &cnt, 2u);
        std::memcpy(node_.data() + 0x32u, &cnt, 2u);
        original_ = leaf;
        slot_ = slot;
        set_ = set;
        section_ = section;
        listed_.store(g.count, std::memory_order_release);
        publish(slot, node_.data());
        rep.result = SwapResult::ok;
    }

    static bool sells_any(const uint8_t* leaf, uint32_t key, Sells sells, void* user)
    {
        const auto* items = rd<uint8_t*>(leaf + 0x28u);
        const auto ni = rd<uint16_t>(leaf + 0x30u);
        for (uint16_t e = 0u; sane(items) && e < ni; ++e)
            if (sells(user, rd<uint32_t>(items + std::size_t{e} * entry_size), key))
                return true;
        return false;
    }

    static void collect(uint8_t* node, Sells sells, void* user, Sections& out, std::size_t& n, int depth)
    {
        uint8_t** kids = nullptr;
        const uint16_t nk = depth < max_depth ? children(node, kids) : uint16_t{0};
        for (uint16_t k = 0u; k < nk; ++k) {
            uint8_t** below = nullptr;
            if (!sane(kids[k]))
                continue;
            if (children(kids[k], below) != 0u) {
                collect(kids[k], sells, user, out, n, depth + 1);
                continue;
            }
            const auto key = rd<uint32_t>(kids[k]);
            if (key != 0u && n < out.size() && std::find(out.begin(), out.begin() + n, key) == out.begin() + n &&
                sells_any(kids[k], key, sells, user))
                out[n++] = key;
        }
    }

    alignas(16) std::array<uint8_t, 0x40> node_{};
    std::atomic<uint32_t> alias_{0u};
    alignas(16) std::array<uint8_t, max_items * entry_size> items_{};
    std::array<uint32_t, max_items + 1u> sorted_{};
    std::array<uint16_t, max_items> runs_{}; // how many items each section gave, in order
    std::atomic<std::size_t> listed_{0u};
    uint32_t set_ = 0u, section_ = 0u, want_ = 0u;
    uint8_t** slot_ = nullptr;
    uint8_t* original_ = nullptr;
    uint8_t* db_ = nullptr;
    uint8_t* recs_ = nullptr;
    uint16_t rec_count_ = 0u;
};
#pragma warning(pop)

} // namespace clerk
