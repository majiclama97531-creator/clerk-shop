// Clerk Shop plugin for VISE. Story mode, game build 1.0.2.1 only.
//
// While a shop sets up a rack it asks the item database "does this shop sell
// item I of set S from section K under store rules R?". That names the rack's
// section, whose clothes it holds (Jason's or Lucia's set) and the store, so the
// plugin only has to listen. The other racks of the store come from the store's own
// data file, read when the shop's scripts read it. When clerk_shop.luau asks, it opens the game's own
// shop menu at the nearest rack with everything the shop sells in the list.
// The rack event, the item tree layout and the nearby-people list layout come
// from VISE's sources and notes (MIT, letilav0).
#include "game_hook.hpp"
#include "shop_list.hpp"
#include "store_file.hpp"
#include <vise.hpp>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

namespace {

struct GameCtx {
    uint64_t* args;
    uint64_t* result;
    int32_t arg_count;
    int32_t reserved;
};
using Handler = void(GameCtx*);
using MakeFn = uint64_t(void*, uint64_t, const float*, const void*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);

constexpr uint32_t rack_group = 0xAF7C55A7u, rack_browse = 0x86466347u, rack_event = 0x1F998B4Du;
constexpr uint32_t set_jason = 0x39C5D33Fu, set_lucia = 0x9D28EA9Cu;
constexpr uint32_t name_jason = 0x072B3FF4u, name_lucia = 0xD058819Fu;   // player_jason, player_lucia
constexpr uint32_t model_jason = 0x1545B75Du, model_lucia = 0x3F959856u; // low half of their models
constexpr const char* own_words = "ALL CLOTHING"; // the only line, when the player is alone
constexpr const char* theirs_words = "CLOTHING"; // after the portrait and "JASON'S "
constexpr uint64_t item_db_rva = 0x0ABB8E50u;

constexpr uint64_t make_rva = 0x04513E70u, source_rva = 0x03E8E090u, label_rva = 0x045077B0u, ungroup_rva = 0x0450A780u,
                   submit_rva = 0x04465310u, option_rva = 0x044FBFC0u, visit_rva = 0x044CAFC0u, entries_rva = 0x03E8DA00u;
// the scripts' data files: read a value, close, unload; and the engine's list of loaded files
constexpr uint64_t data_get_rva = 0x03CD5240u, data_close_rva = 0x03CD4D80u, data_unload_rva = 0x03CD5070u, data_files_rva = 0x0AAD45A0u;
// the game's prompt types: records of 0x150 bytes, u32 name first, from +8 the settings; the first is the button
constexpr uint64_t types_rva = 0x0A9B3EB8u, type_count_rva = 0x0A9B3EC0u;
constexpr uint32_t button_square = 0xE3BF959Bu; // INPUT_CONTEXT_X
constexpr uint8_t make_bytes[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53, 0x48, 0x81, 0xEC, 0xF8, 0, 0, 0};
constexpr uint8_t source_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78};
constexpr uint8_t entries_bytes[] = {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78};
constexpr uint8_t option_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78};
constexpr uint8_t visit_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78};
constexpr uint8_t data_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78}; // all three
constexpr uint8_t ungroup_bytes[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78};
constexpr uint8_t label_bytes[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00};
constexpr uint8_t submit_bytes[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00};

namespace native {
constexpr uint64_t player_ped = 0x6471F11FF69D8A77ull, coords = 0x6C660BB25792A0F9ull, model = 0x6DEF2C9A2589560Cull,
                   speed = 0x5ACC207E04945AEFull, dead = 0x18AFB44582A4E077ull,
                   human = 0x566D8862467FF9E2ull, nearby = 0x8173B594DC070A03ull,
                   who_am_i = 0x6BB683FC651CCE47ull, partner = 0xDA47D31E9BE29968ull,
                   words_set = 0x5649534554584C31ull, words_clear = 0x5649534554584C30ull, words_get = 0x5649534554584C47ull;
}

// The kinds of store that sell from the clothing lists. The clerk serves the
// clothing and shoe stores only.
struct StoreType { uint32_t type; const char* name; bool served; };
constexpr StoreType store_types[] = {
    {0xC2286F01u, "clothing", true},       {0xB68E74BDu, "shoe", true},
    {0x2D628655u, "formal clothing", true}, {0x5FEF989Bu, "sports clothing", true},
    {0xDD94C23Eu, "thrift clothing", true}, {0x6DDC7642u, "souvenir", false},
    {0x3F50F40Fu, "other", false},
};

// The people who work in the clothing and shoe stores: the low half of the
// game's number for their model name. Everybody else in a store is a customer.
constexpr uint32_t staff_models[] = {
    0x95B81ACAu, 0xDD48829Du, // s_f_x_aa_clothingshoplow_00, s_m_...
    0x3777D901u, 0x56DEADC4u, // s_f_x_aa_shopkeeperclothingmid_00, s_m_...
    0x35C9757Bu, 0xD13FE2B0u, // s_f_x_aa_shopkeeperclothinghigh_00, s_m_...
    0x1277EC66u, 0x9A2B3B85u, // s_f_x_aa_shopkeeperclothingstorefashion_00, s_m_...
    0x76A829D0u, 0xB1D61380u, // s_f_x_aa_shopkeepereris_00, s_m_...
    0xA0FE9FC9u, 0xEF28B002u, // s_f_x_aa_shopkeeperthrifthip_00, s_m_...
    0x5FEA8E1Eu, 0xB13947AAu, // s_f_x_aa_shopkeepershoestafflow_00, s_m_...
    0x96546703u, 0xC1864120u, // s_f_x_aa_shopkeepershoestaffmall_00, s_m_...
    0xDBE180FDu, 0xAF0D7473u, // a_f_x_kl_genshopkeeper_00, a_m_...
};

// One line of one rack. A rack both characters can use has two: the second
// belongs to the other character and has its own button.
struct Rack {
    int32_t group = 0, option = 0;
    uint32_t action = rack_browse; // the line's prompt type
    bool second = false;
    float x = 0.f, y = 0.f, z = 0.f;
    uint32_t set = 0u, rules = 0u, section = 0u;
    bool sells = false;
    char label[1024]{}; // the rack's prompt as the game wrote it, portrait included
};

// A section the shop has a rack for. What the store data allows is more than what
// the shop really sells: sections without a rack are left out.
struct Seen { uint32_t set, rules, section; float x, y; };

// How the shop sets up its racks' prompts, for ours to be the same.
struct Mode { bool a = false, b = false, d = false, e = false; int32_t c = 0; };

vise::Host g_host(nullptr);
uint64_t g_base = 0u;
vise_handle_t g_tick{}, g_sub{}, g_sub_turn{}, g_hooks[10]{};
MakeFn* o_make = nullptr;
Handler *o_source = nullptr, *o_label = nullptr, *o_ungroup = nullptr, *o_option = nullptr, *o_visit = nullptr,
        *o_data_get = nullptr, *o_data_close = nullptr, *o_data_unload = nullptr, *o_entries = nullptr;

SRWLOCK g_lock = SRWLOCK_INIT; // racks and menu reads
std::array<Rack, 128> g_racks{};
std::size_t g_next_rack = 0u;
Mode g_mode{};
std::vector<clerk::StoreFile> g_files; // the rack lists of the stores loaded so far
std::array<uint32_t, 512> g_files_done{}; // files looked at, with or without racks
std::size_t g_files_next = 0u;
std::atomic<uint32_t> g_last_file{0u};
float g_spot[3]{}; // where our own prompt stands
bool g_has_spot = false;
bool g_in_shop = false; // racks in reach: look around more often
uint32_t g_second_type = 0u; // the prompt type the shop gives the other character's line
std::array<uint32_t, 256> g_read_sections{};
std::size_t g_read_count = 0u;
std::atomic<bool> g_watch_menu{false};
std::atomic<uint64_t> g_last_read{0u};
std::atomic<uint64_t> g_visit{0u}; // the store type the game reported last, and how many reports there were
thread_local int32_t t_new_rack = 0; // the rack line this script thread is setting up

clerk::ShopList g_list;
clerk::GameHooks g_game_hooks;
// script thread only, from here on
uint64_t g_opened_ms = 0u, g_scan_ms = 0u, g_copy_ms = 0u;
uint32_t g_title = 0u; // the label that shows our words while the menu is open
std::atomic<bool> g_one{false};      // the open menu shows one section, chosen at the clerk
std::atomic<uint32_t> g_given{0u};   // how many items the menu was given for it
uint32_t g_one_set = 0u, g_one_section = 0u;
bool g_one_theirs = false;           // it was opened for the other character
// The script shows the sections as a list of the game's own (a "picker") and says which one
// to open. Then the prompt keeps the shop's own words, and the list comes back after a menu.
std::atomic<bool> g_picker{false};
// The sections the clerk offers one character, and the one on the prompt now.
struct Choice {
    uint32_t set = 0u, rules = 0u;
    float x = 0.f, y = 0.f;
    std::size_t known = 0u, files = 0u, count = 0u, at = 0u;
    uint64_t made = 0u;
    clerk::ShopList::Sections sections{};
    std::string list; // for the script: the sections' keys and names
};
std::array<Choice, 2> g_choice{}; // Jason's, Lucia's
bool g_told_menu = false;
std::string g_last_state;
std::array<uint32_t, 64> g_told_people{}, g_told_racks{}, g_told_clerks{}, g_told_types{}, g_told_files{};
uint64_t g_visit_seen = 0u;
float g_visit_at[2]{};
std::vector<Seen> g_seen;
std::string g_seen_file;
uint32_t g_square = 0u;
bool g_square_known = false;
int g_told_slow = 0;

struct Lock {
    Lock() { AcquireSRWLockExclusive(&g_lock); }
    ~Lock() { ReleaseSRWLockExclusive(&g_lock); }
};

void say(vise_log_level_t level, const char* fmt, ...)
{
    char line[400];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    g_host.log(level, line);
}

bool first_time(std::array<uint32_t, 64>& told, uint32_t key)
{
    for (auto& t : told) {
        if (t == key)
            return false;
        if (t == 0u) {
            t = key;
            return true;
        }
    }
    return false;
}

// ---- listening to the shop's scripts (game script threads) --------------------

bool copy_bytes(const void* from, void* to, std::size_t n) noexcept
{
    const auto v = reinterpret_cast<uintptr_t>(from);
    if (v < 0x10000u || v >= 0x00007FFFFFFF0000ull)
        return false;
    __try {
        std::memcpy(to, from, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The whole text or nothing: cut-off markup would show as rubbish.
template <std::size_t N>
bool copy_text(const char* from, char (&to)[N]) noexcept
{
    for (std::size_t i = 0u; i < N; ++i) {
        if (!copy_bytes(from + i, to + i, 1u))
            break;
        if (to[i] == '\0')
            return i != 0u;
    }
    to[0] = '\0';
    return false;
}

Rack* find_line(int32_t option) // hold g_lock
{
    if (option != 0)
        for (auto& e : g_racks)
            if (e.group != 0 && e.option == option)
                return &e;
    return nullptr;
}

void add_rack(const Rack& r) // hold g_lock
{
    Rack* slot = nullptr;
    for (auto& e : g_racks) {
        if (e.group == r.group && e.second == r.second) {
            slot = &e;
            break;
        }
        if (!slot && e.group == 0)
            slot = &e;
    }
    if (!slot)
        slot = &g_racks[g_next_rack++ % g_racks.size()];
    *slot = r;
}

uint64_t on_make(void* out, uint64_t name, const float* pos, const void* who, uint64_t a5, uint64_t a6, uint64_t a7,
                 uint64_t a8, uint64_t a9, uint64_t a10)
{
    if (static_cast<uint32_t>(name) != rack_group)
        return o_make(out, name, pos, who, a5, a6, a7, a8, a9, a10);
    float at[3]{};
    const bool ok = copy_bytes(pos, at, sizeof(at));
    const uint64_t id = o_make(out, name, pos, who, a5, a6, a7, a8, a9, a10);
    t_new_rack = 0;
    Rack r{};
    r.group = static_cast<int32_t>(id);
    r.x = at[0];
    r.y = at[1];
    r.z = at[2];
    if (!ok || r.group == 0 || !std::isfinite(r.x) || !std::isfinite(r.y) || !std::isfinite(r.z))
        return id;
    Lock lock;
    if (g_has_spot && std::fabs(r.x - g_spot[0]) + std::fabs(r.y - g_spot[1]) + std::fabs(r.z - g_spot[2]) < 0.02f)
        return id; // our own prompt on the clerk
    g_mode.a = (a6 & 0xFFu) != 0u;
    g_mode.b = (a7 & 0xFFu) != 0u;
    g_mode.c = static_cast<int32_t>(a8);
    g_mode.d = (a9 & 0xFFu) != 0u;
    g_mode.e = (a10 & 0xFFu) != 0u;
    add_rack(r);
    return id;
}

// _ADD_INTERACTION_OPTION(group, type) -> option: a line of a rack's prompt
void on_option(GameCtx* c)
{
    uint64_t a[2]{}, id = 0u;
    const bool ok = c && c->arg_count >= 2 && copy_bytes(c->args, a, sizeof(a));
    o_option(c);
    const auto group = static_cast<int32_t>(a[0]);
    if (!ok || group == 0 || !copy_bytes(c->result, &id, sizeof(id)) || static_cast<int32_t>(id) == 0)
        return;
    Lock lock;
    Rack* first = nullptr;
    for (auto& e : g_racks)
        if (e.group == group && !e.second)
            first = &e;
    if (!first)
        return;
    if (first->option == 0) {
        first->option = static_cast<int32_t>(id);
        first->action = static_cast<uint32_t>(a[1]);
    } else {
        Rack r{};
        r.group = group;
        r.x = first->x;
        r.y = first->y;
        r.z = first->z;
        r.second = true;
        r.option = static_cast<int32_t>(id);
        r.action = static_cast<uint32_t>(a[1]);
        add_rack(r);
    }
    t_new_rack = static_cast<int32_t>(id);
}

// Passes a call on with another section in argument `n`, and puts the argument back.
void ask_as(GameCtx* c, std::size_t n, uint32_t asked, uint32_t section, Handler* next)
{
    const uint64_t as = section, was = asked;
    const bool swap = section != asked && copy_bytes(&as, c->args + n, sizeof(as));
    next(c);
    if (swap)
        (void)copy_bytes(&was, c->args + n, sizeof(was));
}

// _ITEMDATABASE_GET_ITEM_SET_ENTRIES(set, section, 0) -> {items, count}: the menu reads its section
void on_entries(GameCtx* c)
{
    if (!g_one.load(std::memory_order_relaxed))
        return o_entries(c);
    uint64_t a[2]{};
    if (!c || c->arg_count < 2 || !copy_bytes(c->args, a, sizeof(a)))
        return o_entries(c);
    const auto asked = static_cast<uint32_t>(a[1]);
    ask_as(c, 1u, asked, g_list.real_section(static_cast<uint32_t>(a[0]), asked), o_entries);
    uint64_t out[2]{};
    if (!copy_bytes(c->result, out, sizeof(out)))
        return;
    g_last_read.store(GetTickCount64());
    g_given.store(static_cast<uint32_t>(out[1] & 0xFFFFu));
}

// _ITEMDATABASE_IS_SOURCE_LIST_ITEM(item, set, rules, section, 0): busy while a menu is built
void on_source(GameCtx* c)
{
    const int32_t rack = t_new_rack;
    if (rack == 0 && !g_watch_menu.load(std::memory_order_relaxed))
        return o_source(c);
    uint64_t a[4]{};
    const bool ok = c && c->arg_count >= 4 && copy_bytes(c->args, a, sizeof(a));
    const auto asked = static_cast<uint32_t>(a[3]);
    // a rack being set up meanwhile means its own section
    const uint32_t section = ok && rack == 0 ? g_list.real_section(static_cast<uint32_t>(a[1]), asked) : asked;
    ask_as(c, 3u, asked, section, o_source);
    if (!ok)
        return;
    if (g_list.lists(static_cast<uint32_t>(a[1]), section, static_cast<uint32_t>(a[0]))) {
        const uint64_t sold = 1u;
        (void)copy_bytes(&sold, c->result, sizeof(sold));
    }
    Lock lock;
    if (rack != 0) {
        uint64_t yes = 0u;
        Rack* r = find_line(rack);
        if (!r || section == 0u || !copy_bytes(c->result, &yes, sizeof(yes)))
            return;
        if (r->section == 0u) {
            r->set = static_cast<uint32_t>(a[1]);
            r->rules = static_cast<uint32_t>(a[2]);
            r->section = section;
            if (r->second)
                for (const auto& e : g_racks)
                    if (e.group == r->group && !e.second && e.set != 0u && e.set != r->set)
                        g_second_type = r->action;
        }
        if (r->section == section && (yes & 0xFFu) != 0u)
            r->sells = true;
        return;
    }
    g_last_read.store(GetTickCount64());
    for (std::size_t i = 0u; i < g_read_count; ++i)
        if (g_read_sections[i] == section)
            return;
    if (g_read_count < g_read_sections.size())
        g_read_sections[g_read_count++] = section;
}

void on_label(GameCtx* c) // the last step of setting up a rack
{
    if (const int32_t rack = t_new_rack; rack != 0) {
        t_new_rack = 0;
        uint64_t a[2]{};
        char text[sizeof(Rack::label)]{};
        if (c && c->arg_count >= 2 && copy_bytes(c->args, a, sizeof(a)) && copy_text(reinterpret_cast<const char*>(a[1]), text)) {
            Lock lock;
            if (Rack* r = find_line(rack))
                std::memcpy(r->label, text, sizeof(text));
        }
    }
    o_label(c);
}

// _TELEMETRY_SHOP_ENTRY(store type, person): the player walked into a store
void on_visit(GameCtx* c)
{
    uint64_t type = 0u;
    if (c && c->arg_count >= 1 && copy_bytes(c->args, &type, sizeof(type)))
        g_visit.store(((g_visit.load() >> 32) + 1u) << 32 | static_cast<uint32_t>(type));
    o_visit(c);
}

// A script uses a data file: if it is a store's, keep its list of racks.
void look_at_file(uint32_t id)
{
    if (id == 0u || id == 0xFFFFFFFFu || g_last_file.load(std::memory_order_relaxed) == id)
        return;
    {
        Lock lock;
        if (std::find(g_files_done.begin(), g_files_done.end(), id) != g_files_done.end()) {
            g_last_file.store(id, std::memory_order_relaxed);
            return;
        }
    }
    const uint8_t* manager = nullptr;
    clerk::StoreFile file{};
    if (!copy_bytes(reinterpret_cast<const void*>(g_base + data_files_rva), &manager, sizeof(manager)))
        return;
    const auto result = clerk::read_store_file(manager, id, [](const void* from, void* to, std::size_t n) { return copy_bytes(from, to, n); }, file);
    if (result == clerk::ReadResult::not_ready)
        return; // next time
    Lock lock;
    g_files_done[g_files_next++ % g_files_done.size()] = id;
    g_last_file.store(id, std::memory_order_relaxed);
    if (result != clerk::ReadResult::ok)
        return;
    std::erase_if(g_files, [id](const clerk::StoreFile& f) { return f.id == id; });
    g_files.push_back(std::move(file));
}

uint32_t file_of(GameCtx* c)
{
    uint64_t id = 0u;
    return c && c->arg_count >= 1 && copy_bytes(c->args, &id, sizeof(id)) ? static_cast<uint32_t>(id) : 0u;
}

void on_data_get(GameCtx* c)
{
    const uint32_t id = file_of(c); // before the call: the arguments may be reused
    o_data_get(c);
    look_at_file(id);
}

void on_data_close(GameCtx* c)
{
    look_at_file(file_of(c)); // before it is gone
    o_data_close(c);
}

void on_data_unload(GameCtx* c)
{
    look_at_file(file_of(c));
    o_data_unload(c);
}

void on_ungroup(GameCtx* c)
{
    uint64_t group = 0u;
    if (c && c->arg_count >= 1 && copy_bytes(c->args, &group, sizeof(group))) {
        Lock lock;
        if (static_cast<int32_t>(group) != 0)
            for (auto& e : g_racks)
                if (e.group == static_cast<int32_t>(group))
                    e = Rack{};
    }
    o_ungroup(c);
}

// ---- natives (script thread) --------------------------------------------------

using Person = vise::NativeHandle;

template <typename... A>
bool ask(vise::NativeCall& nc, uint64_t hash, A... push)
{
    (push(nc), ...);
    return g_host.invoke_native(hash, nc) == VISE_OK;
}

auto of(Person p) { return [p](vise::NativeCall& nc) { nc.push_handle(p); }; }
auto flag(bool b) { return [b](vise::NativeCall& nc) { nc.push_bool(b); }; }

bool yes(uint64_t hash, Person p)
{
    vise::NativeCall nc{};
    return ask(nc, hash, of(p)) && (nc.ctx.returns[0] & 0xFFu) != 0u;
}

uint32_t model_of(Person p)
{
    vise::NativeCall nc{};
    return ask(nc, native::model, of(p)) ? static_cast<uint32_t>(nc.ctx.returns[0]) : 0u;
}

bool where_is(Person p, float (&at)[3])
{
    vise::NativeCall nc{};
    if (!ask(nc, native::coords, of(p), flag(true)))
        return false;
    std::memcpy(at, nc.ctx.returns, sizeof(at));
    return std::isfinite(at[0]) && std::isfinite(at[1]) && std::isfinite(at[2]);
}

Person player()
{
    vise::NativeCall nc{};
    return ask(nc, native::player_ped) ? Person{nc.ctx.returns[0], nc.ctx.returns[1]} : Person{};
}

// The clothes of the character being played (0 = unknown).
uint32_t my_set(Person me)
{
    vise::NativeCall nc{};
    const uint32_t name = ask(nc, native::who_am_i, [](vise::NativeCall& c) { c.push_i32(0); }) ? static_cast<uint32_t>(nc.ctx.returns[0]) : 0u;
    const uint32_t model = name == name_jason || name == name_lucia ? 0u : model_of(me);
    return name == name_jason || model == model_jason ? set_jason : name == name_lucia || model == model_lucia ? set_lucia : 0u;
}

uint32_t other_set(uint32_t set) { return set == set_jason ? set_lucia : set == set_lucia ? set_jason : 0u; }

struct Scene {
    Person clerk{};
    bool partner = false; // the other character is in the shop too
    bool copy = false;    // the menu's dressed-up copy of a character is there: a shop menu is open
};

bool works_here(uint32_t model) { return std::find(std::begin(staff_models), std::end(staff_models), model) != std::end(staff_models); }

// The staff around, and since when they have not moved.
// Watched from further away than the clerk's reach, so that the player does not
// have to wait at the counter.
constexpr float clerk_reach = 3.f, watch_reach = 10.f;
constexpr uint64_t still_for_ms = 1000u;
struct Watched { Person who{}; float x = 0.f, y = 0.f; uint64_t since = 0u, seen = 0u; };
std::array<Watched, 32> g_watched{};

bool stands_still(Person p, const float (&o)[3], uint64_t now)
{
    Watched* w = &g_watched[0]; // theirs, else the one not seen for longest
    for (auto& e : g_watched) {
        if (e.who == p) { w = &e; break; }
        if (e.seen < w->seen)
            w = &e;
    }
    vise::NativeCall sp{};
    float speed = 1.f;
    if (ask(sp, native::speed, of(p)))
        std::memcpy(&speed, sp.ctx.returns, sizeof(speed));
    // somebody found in the same place after a while away has stood there: no new wait
    if (!(w->who == p) || !(speed < 0.2f) || std::fabs(o[0] - w->x) + std::fabs(o[1] - w->y) > 0.5f)
        *w = {p, o[0], o[1], now, now};
    w->seen = now;
    return now - w->since >= still_for_ms;
}

// The clerk is the nearest of the shop's staff who stands within reach over a
// counter. Customers never are, however long they stand there.
Scene look_around(Person me, uint32_t mine, const float (&at)[3], uint64_t now)
{
    Scene scene{};
    vise::NativeCall pc{};
    const Person partner = ask(pc, native::partner) ? Person{pc.ctx.returns[0], pc.ctx.returns[1]} : Person{};
    const uint32_t my_model = model_of(me);
    alignas(16) uint64_t box[8]{};
    vise::NativeCall nc{};
    if (!ask(nc, native::nearby, of(me), [&](vise::NativeCall& c) { c.push_u64(reinterpret_cast<uint64_t>(box)); },
             [](vise::NativeCall& c) { c.push_i32(-1); }))
        return scene;
    const auto* list = reinterpret_cast<const uint8_t*>(box[0]);
    uint64_t count = 0u;
    if (!copy_bytes(list, &count, 1u) || !copy_bytes(list + 0x10, &count, sizeof(count)) || count > 512u)
        return scene;
    float clerk_away = clerk_reach;
    for (uint64_t i = 0u; i < count; ++i) {
        Person p{};
        float o[3]{};
        if (!copy_bytes(list + 0x28 + i * 16u, &p, sizeof(p)) || !p.valid() || p == me || !where_is(p, o))
            continue;
        const float away = std::sqrt((o[0] - at[0]) * (o[0] - at[0]) + (o[1] - at[1]) * (o[1] - at[1]));
        if (away > 15.f || std::fabs(o[2] - at[2]) > 2.5f)
            continue;
        const uint32_t model = model_of(p);
        if (p == partner || model == model_jason || model == model_lucia || model == my_model) {
            const bool same = model == my_model || (mine == set_jason && model == model_jason) || (mine == set_lucia && model == model_lucia);
            if (p == partner || (!partner.valid() && !same))
                scene.partner = scene.partner || !yes(native::dead, p);
            else
                scene.copy = true;
            continue;
        }
        if (away > watch_reach || std::fabs(o[2] - at[2]) > 1.2f || !yes(native::human, p) || yes(native::dead, p))
            continue;
        const bool staff = works_here(model), still = staff && stands_still(p, o, now);
        if (away > clerk_reach)
            continue;
        if (first_time(g_told_people, model))
            say(VISE_LOG_INFO, "clerk_shop: person %08X %.1f m away, works here: %s", model, away, staff ? "yes" : "no");
        if (still && away < clerk_away) {
            scene.clerk = p;
            clerk_away = away;
        }
    }
    return scene;
}

struct Slow { // tells which step took long, if one did
    LARGE_INTEGER from{};
    const char* step;
    explicit Slow(const char* s) : step(s) { QueryPerformanceCounter(&from); }
    ~Slow()
    {
        LARGE_INTEGER to{}, hz{};
        QueryPerformanceCounter(&to);
        QueryPerformanceFrequency(&hz);
        const double ms = 1000.0 * static_cast<double>(to.QuadPart - from.QuadPart) / static_cast<double>(hz.QuadPart);
        if (ms > 15.0 && g_told_slow < 20) {
            ++g_told_slow;
            say(VISE_LOG_WARN, "clerk_shop: %s took %.0f ms", step, ms);
        }
    }
};

// ---- opening the menu (script thread) -----------------------------------------

uint8_t* item_db() noexcept
{
    uint8_t* db = nullptr;
    return copy_bytes(reinterpret_cast<const void*>(g_base + item_db_rva), &db, sizeof(db)) ? db : nullptr;
}

struct Store {
    uint32_t set, rules;
    std::array<uint32_t, 128> racks{}, left_out{}; // sections with a rack here, and without
    std::array<uint32_t, 128> codes{};             // the sections in the store's own file
    std::size_t rack_count = 0u, left_count = 0u, code_count = 0u, from_file = 0u;
    std::size_t seen_count = 0u; // of racks: those the player has been near
    bool quiet = false;
};

bool holds(const std::array<uint32_t, 128>& list, std::size_t n, uint32_t v)
{
    return std::find(list.begin(), list.begin() + n, v) != list.begin() + n;
}

bool sells(void* user, uint32_t item, uint32_t section)
{
    auto& s = *static_cast<Store*>(user);
    bool rack = holds(s.racks, s.rack_count, section);
    if (!rack && s.rack_count < s.racks.size() && !holds(s.left_out, s.left_count, section) &&
        holds(s.codes, s.code_count, clerk::section_code(section))) {
        s.racks[s.rack_count++] = section; // a rack the player has not been near
        ++s.from_file;
        rack = true;
    }
    if (!rack && (holds(s.left_out, s.left_count, section) || s.left_count == s.left_out.size()))
        return false;
    uint64_t args[5]{item, s.set, s.rules, section, 0u}, result[4]{};
    GameCtx c{args, result, 5, 0};
    o_source(&c);
    const bool sold = (result[0] & 0xFFu) != 0u;
    if (sold && !rack)
        s.left_out[s.left_count++] = section;
    return sold && rack;
}

// The same shop: a chain's shops may share their store rules but not their racks.
bool same_place(const Seen& a, float x, float y) { return std::fabs(a.x - x) < 40.f && std::fabs(a.y - y) < 40.f; }

// Notes what the racks in the store's own file sell to this character, seen or not.
// Returns how many racks the file has (0 = no file for this store).
std::size_t add_file_racks(const Rack& here, Store& store)
{
    std::vector<clerk::KnownRack> known;
    for (const Seen& k : g_seen)
        if (same_place(k, here.x, here.y))
            known.push_back({k.section, k.x, k.y});
    const uint32_t not_theirs = here.set == set_jason ? clerk::for_women : clerk::for_men;
    std::size_t racks = 0u, others = 0u;
    uint32_t id = 0u, kind = 0u;
    {
        Lock lock;
        const auto* file = clerk::find_store(g_files, {here.section, here.x, here.y}, known);
        if (!file)
            return 0u;
        id = file->id;
        kind = file->kind;
        racks = file->racks.size();
        for (const auto& p : file->racks) {
            if (p.gender == not_theirs)
                ++others;
            else if (store.code_count < store.codes.size() && !holds(store.codes, store.code_count, p.code))
                store.codes[store.code_count++] = p.code;
        }
    }
    if (!store.quiet)
        say(VISE_LOG_INFO, "clerk_shop: the store's own list (%08X, %08X) has %u racks, %u for the other character only; %u sections for this one", id, kind,
        static_cast<unsigned>(racks), static_cast<unsigned>(others), static_cast<unsigned>(store.code_count));
    return racks;
}

// Remembers the shop's racks. The game sets a rack up only when the player is
// near it, so what was seen before is kept, also for the next time (in a file).
void learn_racks()
{
    std::vector<Seen> found;
    {
        Lock lock;
        for (const auto& e : g_racks)
            if (e.group != 0 && e.section != 0u && e.sells && (e.set == set_jason || e.set == set_lucia))
                found.push_back({e.set, e.rules, e.section, e.x, e.y});
    }
    std::string lines;
    for (const Seen& f : found) {
        const bool known = std::any_of(g_seen.begin(), g_seen.end(), [&](const Seen& k) {
            return k.set == f.set && k.rules == f.rules && k.section == f.section && same_place(k, f.x, f.y); });
        if (known || g_seen.size() >= 20000u)
            continue;
        g_seen.push_back(f);
        char line[96];
        std::snprintf(line, sizeof(line), "%08X %08X %08X %.1f %.1f\n", f.set, f.rules, f.section, f.x, f.y);
        lines += line;
    }
    if (lines.empty() || g_seen_file.empty())
        return;
    if (std::FILE* file = nullptr; fopen_s(&file, g_seen_file.c_str(), "ab") == 0 && file) {
        std::fwrite(lines.data(), 1u, lines.size(), file);
        std::fclose(file);
    }
}

void load_racks()
{
    g_seen.clear();
    char path[MAX_PATH]{};
    HMODULE self = nullptr;
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCSTR>(&load_racks), &self))
        return;
    const DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    if (n == 0u || n >= MAX_PATH)
        return;
    const std::string whole = path;
    g_seen_file = whole.substr(0u, whole.find_last_of("\\/") + 1u) + "clerk_shop_racks.txt";
    std::FILE* file = nullptr;
    if (fopen_s(&file, g_seen_file.c_str(), "rb") != 0 || !file)
        return;
    char line[160];
    while (g_seen.size() < 20000u && std::fgets(line, sizeof(line), file)) {
        Seen k{};
        if (sscanf_s(line, "%x %x %x %f %f", &k.set, &k.rules, &k.section, &k.x, &k.y) == 5 && k.set != 0u && k.section != 0u &&
            std::isfinite(k.x) && std::isfinite(k.y))
            g_seen.push_back(k);
    }
    std::fclose(file);
}

// The prompt type for the second line. The shop's own choice when it was seen;
// else the type most like the racks' that has Square as its button.
uint32_t second_type()
{
    {
        Lock lock;
        if (g_second_type != 0u) {
            if (g_square != g_second_type)
                say(VISE_LOG_INFO, "clerk_shop: the shop's second line has prompt type %08X", g_second_type);
            g_square = g_second_type;
            g_square_known = true;
            return g_square;
        }
    }
    if (g_square_known)
        return g_square;
    constexpr std::size_t size = 0x150u, words_n = 82u;
    const uint8_t* table = nullptr;
    uint16_t count = 0u;
    if (!copy_bytes(reinterpret_cast<const void*>(g_base + types_rva), &table, sizeof(table)) ||
        !copy_bytes(reinterpret_cast<const void*>(g_base + type_count_rva), &count, sizeof(count)) || !table || count == 0u)
        return 0u;
    std::array<uint32_t, size / 4u> base{}, rec{};
    for (uint32_t i = 0u; i < count && base[0] != rack_browse; ++i)
        if (!copy_bytes(table + i * size, base.data(), size))
            return 0u;
    if (base[0] != rack_browse)
        return 0u;
    g_square_known = true;
    uint32_t best = 0u;
    std::size_t best_same = 0u;
    for (uint32_t i = 0u; i < count; ++i) {
        if (!copy_bytes(table + i * size, rec.data(), size) || rec[0] == rack_browse || rec[2] != button_square)
            continue;
        std::size_t same = 0u;
        for (std::size_t w = 3u; w < 2u + words_n; ++w)
            same += rec[w] == base[w];
        if (same > best_same) {
            best_same = same;
            best = rec[0];
        }
    }
    const bool good = best_same * 10u >= (words_n - 1u) * 7u;
    say(good ? VISE_LOG_INFO : VISE_LOG_WARN, "clerk_shop: %u prompt types, the racks' button is %08X; for Square: type %08X, %u of %u settings alike%s",
        count, base[2], best, static_cast<unsigned>(best_same), static_cast<unsigned>(words_n - 1u), good ? "" : ", not used");
    g_square = good ? best : 0u;
    return g_square;
}

bool guarded_open(const Rack& r, Store& store, clerk::SwapReport* rep) noexcept
{
    __try {
        *rep = g_list.open(item_db(), r.set, r.section, &sells, &store);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guarded_close(bool* done) noexcept
{
    __try {
        *done = g_list.close(item_db());
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool guarded_as(const Rack& r, uint32_t want, clerk::SwapReport* rep) noexcept
{
    __try {
        *rep = g_list.open_as(item_db(), r.set, r.section, want);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

std::size_t guarded_sections(const Rack& r, Store& store, clerk::ShopList::Sells has, clerk::ShopList::Sections& out) noexcept
{
    __try {
        return g_list.sections(item_db(), r.set, r.section, has, &store, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

std::size_t guarded_count(const Rack& r, uint32_t want) noexcept
{
    __try {
        return g_list.count(item_db(), r.set, r.section, want);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0u;
    }
}

// ExtendedShops fills every rack with thousands of clothes and leaves its address
// for other mods here (its docs, "Mod API").
bool racks_filled_by_other_mod()
{
    char value[32]{};
    return GetEnvironmentVariableA("EXTENDEDSHOPS_API", value, sizeof(value)) != 0u || GetModuleHandleA("ExtendedShops.asi") != nullptr;
}

// Then the clerk sells one whole section at a time, as the racks do.
bool one_by_one() { return o_entries && racks_filled_by_other_mod(); }

// A section's key is also the label of its name, which the menu shows on top.
void untitle()
{
    if (g_title == 0u)
        return;
    vise::NativeCall nc{};
    (void)ask(nc, native::words_clear, [](vise::NativeCall& c) { c.push_u32(g_title); });
    g_title = 0u;
}

void title(uint32_t section, const char* text)
{
    vise::NativeCall nc{};
    if (ask(nc, native::words_set, [&](vise::NativeCall& c) { c.push_u32(section); },
            [&](vise::NativeCall& c) { c.push_u64(reinterpret_cast<uint64_t>(text)); }) && (nc.ctx.returns[0] & 0xFFu) != 0u)
        g_title = section;
}

std::string section_name(uint32_t section);

Choice& choice_of(uint32_t set) { return g_choice[set == set_jason ? 0u : 1u]; }

void turn(Choice& ch, int by)
{
    if (ch.count != 0u)
        ch.at = (ch.at + ch.count + static_cast<std::size_t>(by + static_cast<int>(ch.count))) % ch.count;
}

void put_back(const char* why, bool done_with = false)
{
    g_watch_menu.store(false);
    g_copy_ms = 0u;
    untitle();
    if (g_one.exchange(false)) {
        say(VISE_LOG_INFO, "clerk_shop: section %08X %s: the menu was given %u items (%s)", g_one_section, section_name(g_one_section).c_str(), g_given.load(), why);
        Choice& ch = choice_of(g_one_set);
        if (done_with && g_last_read.load() != 0u && ch.set == g_one_set && ch.at < ch.count && ch.sections[ch.at] == g_one_section)
            turn(ch, 1); // the next one is on the prompt when the player comes back to the clerk
        if (done_with && g_picker.load()) { // the list of sections comes back, on the next one
            char msg[48];
            std::snprintf(msg, sizeof(msg), "{\"who\":%d,\"at\":%u}", g_one_theirs ? 2 : 1, static_cast<unsigned>(ch.set == g_one_set ? ch.at + 1u : 1u));
            (void)g_host.emit_event("clerk_shop.closed", msg, VISE_EVENT_EMIT_DEFERRED);
        }
    }
    if (!g_list.active())
        return;
    bool done = false;
    const bool ran = guarded_close(&done);
    say(ran && done ? VISE_LOG_INFO : VISE_LOG_WARN, "clerk_shop: shop section %s (%s)", ran && done ? "put back" : "was not put back", why);
}

struct Submit {
    uint64_t data[6]{};
    alignas(16) uint8_t info[0x80]{};
    uint64_t type[4]{};
    uint64_t mask = 1u;
    uint64_t args[4]{};
    uint64_t result[4]{};
};

bool use_rack(const Rack& r) noexcept
{
    static Submit s;
    s = Submit{};
    std::memcpy(&s.data[2], &r.x, 4);
    std::memcpy(reinterpret_cast<uint8_t*>(&s.data[2]) + 4, &r.y, 4);
    std::memcpy(&s.data[3], &r.z, 4);
    s.data[4] = r.action;
    const uint16_t size = 0x30u;
    std::memcpy(s.info + 0x18, &rack_event, 4);
    std::memcpy(s.info + 0x70, &size, 2);
    s.type[2] = reinterpret_cast<uint64_t>(s.info);
    s.args[0] = reinterpret_cast<uint64_t>(s.data);
    s.args[1] = reinterpret_cast<uint64_t>(s.type);
    s.args[2] = reinterpret_cast<uint64_t>(&s.mask);
    __try {
        GameCtx c{s.args, s.result, 3, 0};
        reinterpret_cast<Handler*>(g_base + submit_rva)(&c); // the game copies the data
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void reply(const char* what) { (void)g_host.emit_event("clerk_shop.result", what, VISE_EVENT_EMIT_DEFERRED); }

const char* words(clerk::SwapResult r)
{
    switch (r) {
    case clerk::SwapResult::ok: return "ok";
    case clerk::SwapResult::no_database: return "the item list is not loaded";
    case clerk::SwapResult::no_menu: return "this shop's menu was not found";
    case clerk::SwapResult::no_section: return "the rack's section was not found";
    case clerk::SwapResult::has_tabs: return "the rack already has tabs";
    default: return "no other section sells anything here";
    }
}

// Prompt words for the other character, made from one of their racks: the game
// writes "<portrait>JASON'S EYEWEAR", so what stands before "EYEWEAR" is kept.
std::string name_words(uint32_t set, const std::string& what) { return std::string(set == set_jason ? "JASON'S " : "LUCIA'S ") + what; }

std::string section_name(uint32_t section)
{
    char name[128]{};
    vise::NativeCall nc{};
    const bool named = ask(nc, native::words_get, [&](vise::NativeCall& c) { c.push_u32(section); },
                           [&](vise::NativeCall& c) { c.push_u64(reinterpret_cast<uint64_t>(name)); },
                           [](vise::NativeCall& c) { c.push_i32(127); }) && static_cast<int32_t>(nc.ctx.returns[0]) > 0;
    return named ? name : "";
}

std::string their_words(const Rack& r, const std::string& what)
{
    const std::string whole = r.label;
    const std::string name = section_name(r.section);
    const auto lower = [](std::string t) { for (char& ch : t) if (ch >= 'A' && ch <= 'Z') ch += 32; return t; };
    std::size_t cut = !name.empty() ? lower(whole).rfind(lower(name)) : std::string::npos;
    if (cut == std::string::npos || cut == 0u) {
        cut = std::string::npos;
        for (const std::string mark : {"'s ", "\xE2\x80\x99s "}) // both kinds of apostrophe
            if (const std::size_t p = lower(whole).rfind(mark); p != std::string::npos)
                cut = p + mark.size();
    }
    if (cut != std::string::npos && cut + what.size() <= 255u)
        return whole.substr(0u, cut) + what;
    return name_words(r.set, what);
}

bool clothes(uint32_t set) { return set == set_jason || set == set_lucia; }

// False in a store the game itself calls something else than clothing or shoes.
bool served(const float (&at)[3])
{
    const uint64_t visit = g_visit.load();
    if (visit != g_visit_seen) {
        g_visit_seen = visit;
        g_visit_at[0] = at[0];
        g_visit_at[1] = at[1];
    }
    const auto type = static_cast<uint32_t>(visit);
    if (type == 0u || std::fabs(at[0] - g_visit_at[0]) > 30.f || std::fabs(at[1] - g_visit_at[1]) > 30.f)
        return true;
    const auto* known = std::find_if(std::begin(store_types), std::end(store_types), [&](const StoreType& t) { return t.type == type; });
    const bool found = known != std::end(store_types);
    if (first_time(g_told_types, type))
        say(VISE_LOG_INFO, "clerk_shop: store type %08X (%s)%s", type, found ? known->name : "not known", found && !known->served ? ", no clerk here" : "");
    return !found || known->served;
}

// The nearest rack that sells something, of one character's clothes (0 = both).
Rack nearest(uint32_t set, const float (&at)[3], float& away, int& in_reach)
{
    Rack best{};
    float best_rank = 1000.f;
    away = 25.f;
    in_reach = 0;
    Lock lock;
    for (const auto& e : g_racks) {
        if (e.group == 0 || e.section == 0u || !e.sells || !clothes(e.set) || (set != 0u && e.set != set))
            continue;
        const float d = std::sqrt((e.x - at[0]) * (e.x - at[0]) + (e.y - at[1]) * (e.y - at[1]) + (e.z - at[2]) * (e.z - at[2]));
        if (d > 25.f)
            continue;
        ++in_reach;
        // a rack of their own before the second line of a shared one
        if (const float rank = d + (e.second ? 100.f : 0.f); rank < best_rank) { best_rank = rank; away = d; best = e; }
    }
    return best;
}

// The sections this store has racks for, as far as is known.
void fill_store(const Rack& best, Store& store)
{
    for (const Seen& k : g_seen)
        if (k.set == best.set && k.rules == best.rules && same_place(k, best.x, best.y) && store.rack_count < store.racks.size() &&
            !holds(store.racks, store.rack_count, k.section))
            store.racks[store.rack_count++] = k.section;
    store.seen_count = store.rack_count;
    if (add_file_racks(best, store) == 0u && !store.quiet) {
        std::size_t files = 0u;
        { Lock lock; files = g_files.size(); }
        say(VISE_LOG_WARN, "clerk_shop: no rack list found for this store (%u stores read); only racks seen so far are used", static_cast<unsigned>(files));
    }
}

// Everything the clerk offers here, with the length of each list, and the racks he does not sell from.
void tell_choice(const Rack& best, const Store& store, const Choice& ch)
{
    std::string line = "clerk_shop: the clerk offers " + std::to_string(ch.count) + " sections of " + std::to_string(store.rack_count) + " kinds of racks (" +
                       (best.set == set_jason ? "Jason" : "Lucia") + "):";
    const auto add = [&line](const std::string& part) {
        if (line.size() + part.size() > 230u) { // a log line has an end
            say(VISE_LOG_INFO, "%s", line.c_str());
            line = "clerk_shop:  ";
        }
        line += part;
    };
    for (std::size_t i = 0u; i < ch.count; ++i)
        add(" " + std::to_string(i + 1u) + " " + section_name(ch.sections[i]) + " " + std::to_string(guarded_count(best, ch.sections[i])) + ",");
    for (std::size_t i = 0u; i < store.rack_count; ++i)
        if (!holds(ch.sections, ch.count, store.racks[i])) {
            char part[32];
            std::snprintf(part, sizeof(part), " NOT %08X %u,", store.racks[i], static_cast<unsigned>(guarded_count(best, store.racks[i])));
            add(part);
        }
    say(VISE_LOG_INFO, "%s", line.c_str());
}

std::string hex(const void* data, std::size_t n)
{
    std::string out;
    for (std::size_t i = 0u; i < n; ++i) {
        char two[3]{};
        std::snprintf(two, sizeof(two), "%02x", static_cast<const uint8_t*>(data)[i]);
        out += two;
    }
    return out;
}

// What the clerk offers this character; worked out again when more is known of the store.
Choice& choices(const Rack& best, uint64_t now)
{
    Choice& ch = choice_of(best.set);
    std::size_t known = 0u, files = 0u;
    for (const Seen& k : g_seen)
        known += k.set == best.set && k.rules == best.rules && same_place(k, best.x, best.y);
    { Lock lock; files = g_files.size(); }
    const bool same = ch.set == best.set && ch.rules == best.rules && std::fabs(ch.x - best.x) < 40.f && std::fabs(ch.y - best.y) < 40.f;
    if (g_list.active() || (same && ((ch.known == known && ch.files == files && ch.count != 0u) || now - ch.made < 1000u)))
        return ch;
    const uint32_t was = same && ch.count != 0u ? ch.sections[ch.at] : g_picker.load() ? 0u : best.section; // a list starts at its top
    ch = Choice{};
    ch.set = best.set;
    ch.rules = best.rules;
    ch.x = best.x;
    ch.y = best.y;
    ch.known = known;
    ch.files = files;
    ch.made = now;
    Store store{best.set, best.rules};
    store.quiet = true;
    fill_store(best, store);
    const auto has = [](void* user, uint32_t item, uint32_t section) {
        const auto& s = *static_cast<const Store*>(user);
        return holds(s.racks, s.seen_count, section) || sells(user, item, section);
    };
    ch.count = guarded_sections(best, store, has, ch.sections);
    std::string keys, names;
    for (std::size_t i = 0u; i < ch.count; ++i) {
        if (ch.sections[i] == was)
            ch.at = i;
        const std::string name = section_name(ch.sections[i]);
        keys += (i ? "," : "") + std::to_string(ch.sections[i]);
        names += std::string(i ? "," : "") + "\"" + hex(name.data(), name.size()) + "\"";
    }
    ch.list = "\"keys\":[" + keys + "],\"names\":[" + names + "]";
    tell_choice(best, store, ch);
    return ch;
}

// "HATS 3/25": the section on the prompt.
std::string choice_words(const Choice& ch, const char* none)
{
    if (ch.count == 0u)
        return none;
    std::string name = section_name(ch.sections[ch.at]);
    if (name.empty())
        name = theirs_words;
    for (char& c : name)
        if (c >= 'a' && c <= 'z')
            c -= 32;
    return ch.count == 1u ? name : name + " " + std::to_string(ch.at + 1u) + "/" + std::to_string(ch.count);
}

// payload: [who]; 1 = for the character being played, 2 = for the other one
void VISE_CALL on_open(void*, vise_str_view_t, vise_str_view_t payload)
{
    const std::string text(payload.data ? payload.data : "", payload.len);
    double asked[2]{}; // who, and the section picked from the list (its key; none = the one on the prompt)
    std::size_t numbers = 0u;
    for (const char* at = text.c_str(); *at != '\0' && numbers < 2u;) {
        if ((*at < '0' || *at > '9') && *at != '-') {
            ++at;
            continue;
        }
        char* end = nullptr;
        const double v = std::strtod(at, &end); // "2", "2.0" and "4.2e9" alike
        if (end == at)
            break;
        asked[numbers++] = v;
        at = end;
    }
    const bool theirs = asked[0] == 2.0;
    const uint32_t picked = asked[1] >= 1.0 && asked[1] <= 4294967295.0 ? static_cast<uint32_t>(asked[1]) : 0u;
    put_back("a new request");
    const Person me = player();
    float at[3]{};
    if (!me.valid() || !where_is(me, at))
        return reply("\"no player\"");
    if (!served(at))
        return reply("\"not here\"");
    const uint32_t mine = my_set(me);
    float best_d = 0.f;
    int in_reach = 0;
    const Rack best = nearest(theirs ? other_set(mine) : mine, at, best_d, in_reach);
    if (best.group == 0) {
        say(VISE_LOG_WARN, "clerk_shop: no rack that sells anything within reach of %.1f %.1f %.1f", at[0], at[1], at[2]);
        return reply("\"no rack\"");
    }
    learn_racks();
    Store store{best.set, best.rules};
    fill_store(best, store);
    const Slow slow("gathering the items");
    clerk::SwapReport rep{};
    const bool single = one_by_one();
    if (single) {
        Choice& ch = choices(best, GetTickCount64());
        for (std::size_t i = 0u; i < ch.count; ++i)
            if (ch.sections[i] == picked)
                ch.at = i; // picked from the list
        g_one_set = best.set;
        g_one_theirs = theirs;
        g_one_section = ch.count != 0u ? ch.sections[ch.at] : best.section;
        if (!guarded_as(best, g_one_section, &rep)) {
            put_back("a fault");
            g_one_section = best.section;
            say(VISE_LOG_WARN, "clerk_shop: fault while changing the section; opening the nearest rack only");
        }
        say(VISE_LOG_INFO, "clerk_shop: section %08X %s, %u of %u, at rack %08X of menu %08X: %s", g_one_section, section_name(g_one_section).c_str(),
            static_cast<unsigned>(ch.at + 1u), static_cast<unsigned>(ch.count), best.section, best.set,
            g_one_section == best.section ? "its own" : words(rep.result));
    } else if (!guarded_open(best, store, &rep)) {
        put_back("a fault");
        say(VISE_LOG_WARN, "clerk_shop: fault while gathering the items; opening the nearest rack only");
    } else {
        say(VISE_LOG_INFO, "clerk_shop: rack %08X of menu %08X: %s, %u items from %u of %u sections (%u its own)", best.section, best.set,
            words(rep.result), rep.items, rep.sections, rep.leaves, rep.own);
        if (rep.cut != 0u)
            say(VISE_LOG_INFO, "clerk_shop: too many items for the game to load at once; %u section(s) show their first ones, the rest is at the racks", rep.cut);
        std::string left;
        for (std::size_t i = 0u; i < store.left_count; ++i) {
            char one[12];
            std::snprintf(one, sizeof(one), "%08X ", store.left_out[i]);
            if (left.size() > 250u) { // a log line has an end
                say(VISE_LOG_INFO, "clerk_shop: left out, no rack: %s", left.c_str());
                left.clear();
            }
            left += (left.empty() ? "" : ", ") + std::string(one) + section_name(store.left_out[i]);
        }
        say(VISE_LOG_INFO, "clerk_shop: %u sections have a rack here, %u known only from the store's own list; left out, no rack: %s",
            static_cast<unsigned>(store.rack_count), static_cast<unsigned>(store.from_file),
            left.empty() ? "none" : left.c_str());
    }
    { Lock lock; g_read_count = 0u; }
    if (rep.result == clerk::SwapResult::ok)
        title(best.section, single ? section_name(g_one_section).c_str() : best.set == set_jason ? "JASON'S CLOTHING" : "LUCIA'S CLOTHING");
    g_given.store(0u);
    g_one.store(single);
    g_opened_ms = GetTickCount64();
    g_last_read.store(0u);
    g_told_menu = false;
    g_watch_menu.store(true);
    if (!use_rack(best)) {
        put_back("a fault");
        say(VISE_LOG_WARN, "clerk_shop: the game refused the open request");
        return reply("\"refused\"");
    }
    say(VISE_LOG_INFO, "clerk_shop: asked the rack %.1f m away to open (%d in reach), for %s", best_d, in_reach, theirs ? "the other character" : "the played one");
    reply(rep.result == clerk::SwapResult::ok || single ? "\"opening\"" : "\"opening one section\"");
}

// payload: [1] or [-1]; the clerk's prompt goes to the next section or the one before
void VISE_CALL on_turn(void*, vise_str_view_t, vise_str_view_t payload)
{
    const std::string text(payload.data ? payload.data : "", payload.len);
    for (Choice& ch : g_choice)
        turn(ch, text.find('-') != std::string::npos ? -1 : 1);
    g_scan_ms = 0u; // show it at once
    static int told = 0;
    if (told < 40) {
        ++told;
        say(VISE_LOG_INFO, "clerk_shop: section changed by the player (%s): Jason %u, Lucia %u", text.c_str(), static_cast<unsigned>(g_choice[0].at + 1u),
            static_cast<unsigned>(g_choice[1].at + 1u));
    }
}

void VISE_CALL on_tick(void*, double)
{
    const uint64_t now = GetTickCount64();
    if (g_watch_menu.load()) {
        const uint64_t last = g_last_read.load();
        if (!g_told_menu && now - g_opened_ms > 5000u) {
            g_told_menu = true;
            std::size_t n = 0u;
            { Lock lock; n = g_read_count; }
            say(n ? VISE_LOG_INFO : VISE_LOG_WARN, "clerk_shop: the menu read %u section(s)", static_cast<unsigned>(n));
            if (n == 0u)
                reply("\"no menu\"");
        }
        if (now - (std::max)({last, g_opened_ms, g_copy_ms}) > (last ? 30000u : 60000u))
            put_back(last ? "menu finished" : "no menu was seen", last != 0u);
    }
    if (now - g_scan_ms < (g_in_shop ? 200u : 500u))
        return;
    g_scan_ms = now;

    int racks = 0;
    Rack fresh{};
    {
        Lock lock;
        for (const auto& e : g_racks) {
            if (e.group == 0 || e.section == 0u || !e.sells || !clothes(e.set))
                continue;
            ++racks;
            if (fresh.group == 0 && first_time(g_told_racks, e.section ^ e.set))
                fresh = e;
        }
    }
    if (fresh.group != 0)
        say(VISE_LOG_INFO, "clerk_shop: rack %08X of menu %08X, store %08X, at %.1f %.1f %.1f", fresh.section, fresh.set, fresh.rules,
            fresh.x, fresh.y, fresh.z);

    {
        char line[200]{};
        {
            Lock lock;
            for (const auto& f : g_files)
                if (!line[0] && first_time(g_told_files, f.id))
                    std::snprintf(line, sizeof(line), "clerk_shop: read a store's rack list: %08X, %08X, %u racks, the first at %.1f %.1f %.1f", f.id, f.kind,
                                  static_cast<unsigned>(f.racks.size()), f.racks[0].x, f.racks[0].y, f.racks[0].z);
        }
        if (line[0])
            say(VISE_LOG_INFO, "%s", line);
    }

    g_in_shop = racks > 0;

    // nothing else runs outside shops
    std::string json = "{\"racks\":0,\"clerk\":\"\"}";
    const Person me = racks > 0 || g_watch_menu.load() ? player() : Person{};
    float at[3]{};
    if (me.valid() && where_is(me, at)) {
        const uint32_t mine = my_set(me);
        Scene scene{};
        { const Slow slow("looking at the people around"); scene = look_around(me, mine, at, now); }
        const Slow slow("working out the prompt");
        if (scene.copy) {
            g_copy_ms = now;
        } else if (g_watch_menu.load() && g_copy_ms != 0u && now - g_copy_ms > (g_one.load() ? 600u : 1200u)) {
            put_back("menu closed", true);
        }
        learn_racks();
        float d = 0.f;
        int own = 0, their = 0;
        const Rack mine_here = nearest(mine, at, d, own);
        const Rack rack = mine != 0u ? nearest(other_set(mine), at, d, their) : Rack{};
        // Just closed: no prompt until the next section is on it, or a quick press opens the same one again.
        const bool closing = g_one.load() && g_copy_ms != 0u;
        const Person clerk = scene.copy || closing || own + their == 0 || !served(at) ? Person{} : scene.clerk; // no prompt while a menu is open
        std::string lines;
        const auto line = [&lines](int who, const std::string& text, uint32_t type, bool on) {
            lines += std::string(lines.empty() ? "" : ",") + "{\"who\":" + std::to_string(who) + ",\"text\":\"" + hex(text.data(), text.size()) +
                     "\",\"type\":" + std::to_string(type) + ",\"on\":" + (on ? "true" : "false") + "}";
        };
        float spot[3]{};
        Mode mode{};
        bool both = false;
        std::size_t pages = 0u;
        std::string lists;
        const bool picker = g_picker.load();
        if (clerk.valid() && where_is(clerk, spot)) {
            std::string my_what = theirs_words, alone_what = own_words, their_what = theirs_words;
            if (one_by_one()) {
                const auto list_of = [](const Choice& ch) { return "{\"at\":" + std::to_string(ch.at + 1u) + "," + ch.list + "}"; };
                if (own > 0) {
                    const Choice& ch = choices(mine_here, now);
                    if (picker && ch.count > 1u) {
                        lists += ",\"s1\":" + list_of(ch);
                    } else {
                        my_what = choice_words(ch, theirs_words);
                        alone_what = choice_words(ch, own_words);
                    }
                    pages = ch.count;
                }
                if (their > 0) {
                    const Choice& ch = choices(rack, now);
                    if (picker && ch.count > 1u)
                        lists += ",\"s2\":" + list_of(ch);
                    else
                        their_what = choice_words(ch, theirs_words);
                    pages = (std::max)(pages, ch.count);
                }
            }
            spot[2] += 0.35f;
            const uint32_t square = own > 0 && their > 0 && scene.partner ? second_type() : 0u;
            both = square != 0u;
            if (both && mine == set_jason) { // Jason on Triangle, Lucia on Square, whoever is played
                line(1, name_words(mine, my_what), rack_browse, true);
                line(2, their_words(rack, their_what), square, true);
            } else if (both) {
                line(2, their_words(rack, their_what), rack_browse, true);
                line(1, name_words(mine, my_what), square, true);
            } else if (own > 0) {
                line(1, alone_what, rack_browse, true);
                if (const uint32_t next = pages > 1u && !picker ? second_type() : 0u; next != 0u) // Square is free then
                    line(3, "NEXT SECTION", next, true);
            } else { // nothing here for the played one: as at the racks, grey until the other one comes
                line(2, their_words(rack, their_what), rack_browse, scene.partner);
            }
            Lock lock;
            mode = g_mode;
            if (!g_has_spot || std::fabs(spot[0] - g_spot[0]) + std::fabs(spot[1] - g_spot[1]) + std::fabs(spot[2] - g_spot[2]) > 0.4f)
                std::memcpy(g_spot, spot, sizeof(spot)); // the clerk's small movements do not move the prompt
            g_has_spot = true;
            std::memcpy(spot, g_spot, sizeof(spot));
        }
        const auto yn = [](bool b) { return b ? "true" : "false"; };
        char where[160];
        std::snprintf(where, sizeof(where), "\"x\":%.3f,\"y\":%.3f,\"z\":%.3f,\"a\":%s,\"b\":%s,\"c\":%d,\"d\":%s,\"e\":%s", spot[0], spot[1], spot[2],
                      yn(mode.a), yn(mode.b), mode.c, yn(mode.d), yn(mode.e));
        json = "{\"racks\":" + std::to_string(racks) + ",\"clerk\":\"" + (lines.empty() ? "" : hex(&clerk, sizeof(clerk))) + "\"," + where +
               ",\"pages\":" + std::to_string(pages) + lists + ",\"lines\":[" + lines + "]}";
        if (!lines.empty() && first_time(g_told_clerks, model_of(clerk) ^ (both ? 1u : 0u)))
            say(VISE_LOG_INFO, "clerk_shop: clerk is person %08X, %d rack(s) of the played one, %d of the other (here: %s), lines for: %s",
                model_of(clerk), own, their, scene.partner ? "yes" : "no", both ? "both" : own > 0 ? "the played one" : "the other");
    }
    if (g_last_state != json) {
        g_last_state = json;
        (void)g_host.emit_event("clerk_shop.state", json.c_str());
    }
}

// the script asks for the current state when it (re)loads
void VISE_CALL on_hello(void*, vise_str_view_t, vise_str_view_t) { g_last_state.clear(); }
vise_handle_t g_sub_hello{}, g_sub_picker{};

// payload: [1] the script shows the sections as a list, [0] it cannot: then the prompt chooses them
void VISE_CALL on_picker(void*, vise_str_view_t, vise_str_view_t payload)
{
    const std::string text(payload.data ? payload.data : "", payload.len);
    const bool on = text.find('1') != std::string::npos;
    if (g_picker.exchange(on) != on)
        say(VISE_LOG_INFO, "clerk_shop: the sections are chosen %s", on ? "from a list at the clerk" : "on the clerk's prompt");
    g_last_state.clear();
    g_scan_ms = 0u;
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    const vise::Host api(host);
    if (const auto st = api.check(); st != VISE_OK)
        return st;
    if (g_host)
        return VISE_ERR_ALREADY_REGISTERED;
    if (!api.has_hooks() || !api.has_events() || !api.has_capability("script_tick"))
        return VISE_ERR_NOT_SUPPORTED;
    vise_target_image_info_v1 image{};
    image.size = sizeof(image);
    if (const auto st = api.target_image(&image); st != VISE_OK)
        return st;
    if (submit_rva + sizeof(submit_bytes) > image.image_size ||
        !clerk::GameHooks::known(reinterpret_cast<const uint8_t*>(image.base_address + submit_rva), submit_bytes))
        return VISE_ERR_NOT_FOUND; // another game build
    if (const auto st = vise::fill_info(info, "clerk-shop", "0.7.3", "Clerk Shop contributors"); st != VISE_OK)
        return st;
    g_base = image.base_address;
    g_host = api;
    vise_status_t st = g_game_hooks.add(api, g_base, ungroup_rva, &on_ungroup, &o_ungroup, &g_hooks[0], ungroup_bytes);
    if (st == VISE_OK) st = g_game_hooks.add(api, g_base, label_rva, &on_label, &o_label, &g_hooks[1], label_bytes);
    if (st == VISE_OK) st = g_game_hooks.add(api, g_base, source_rva, &on_source, &o_source, &g_hooks[2], source_bytes);
    if (st == VISE_OK) st = g_game_hooks.add(api, g_base, make_rva, &on_make, &o_make, &g_hooks[3], make_bytes);
    if (st == VISE_OK) st = g_game_hooks.add(api, g_base, option_rva, &on_option, &o_option, &g_hooks[4], option_bytes);
    if (st == VISE_OK) st = g_game_hooks.add(api, g_base, visit_rva, &on_visit, &o_visit, &g_hooks[5], visit_bytes);
    if (st == VISE_OK) st = api.subscribe_event("clerk_shop.open", on_open, nullptr, &g_sub);
    if (st == VISE_OK) st = api.subscribe_event("clerk_shop.turn", on_turn, nullptr, &g_sub_turn);
    if (st == VISE_OK) st = api.subscribe_event("clerk_shop.hello", on_hello, nullptr, &g_sub_hello);
    if (st == VISE_OK) st = api.subscribe_event("clerk_shop.picker", on_picker, nullptr, &g_sub_picker);
    if (st == VISE_OK) st = api.register_tick(on_tick, nullptr, &g_tick);
    if (st != VISE_OK) {
        say(VISE_LOG_WARN, "clerk_shop: could not start (status %d)", static_cast<int>(st));
        g_host = vise::Host(nullptr);
        g_game_hooks.release();
        return st; // VISE takes back whatever was registered
    }
    // without these the mod still works, with the racks the player has been near
    vise_status_t lists = g_game_hooks.add(api, g_base, data_get_rva, &on_data_get, &o_data_get, &g_hooks[6], data_bytes);
    if (lists == VISE_OK) lists = g_game_hooks.add(api, g_base, data_close_rva, &on_data_close, &o_data_close, &g_hooks[7], data_bytes);
    if (lists == VISE_OK) lists = g_game_hooks.add(api, g_base, data_unload_rva, &on_data_unload, &o_data_unload, &g_hooks[8], data_bytes);
    if (lists != VISE_OK)
        say(VISE_LOG_WARN, "clerk_shop: cannot read the stores' own rack lists (status %d)", static_cast<int>(lists));
    if (g_game_hooks.add(api, g_base, entries_rva, &on_entries, &o_entries, &g_hooks[9], entries_bytes) != VISE_OK) {
        o_entries = nullptr;
        say(VISE_LOG_WARN, "clerk_shop: next to a mod that fills the racks, the clerk shows a part of each section only");
    }
    if (g_game_hooks.shared() != 0u)
        say(VISE_LOG_INFO, "clerk_shop: another mod already uses %u of the game functions; working together with it", g_game_hooks.shared());
    load_racks();
    say(VISE_LOG_INFO, "clerk_shop 0.7.3 ready, %u racks remembered", static_cast<unsigned>(g_seen.size()));
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host)
{
    if (g_host.get() != host)
        return;
    put_back("shutdown");
    g_game_hooks.release();
    (void)g_host.unregister_tick(g_tick);
    (void)g_host.unsubscribe_event(g_sub);
    (void)g_host.unsubscribe_event(g_sub_turn);
    (void)g_host.unsubscribe_event(g_sub_hello);
    (void)g_host.unsubscribe_event(g_sub_picker);
    g_host = vise::Host(nullptr);
}
