// Runs the built plugin against a fake game that sets racks up in the order seen
// in a real clothing store, with people standing around.
#include "../src/store_file.hpp"
#include <vise.hpp>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
struct Ctx { uint64_t* args; uint64_t* result; int32_t n, r; };
using H = void(Ctx*);
using Make = uint64_t(void*, uint64_t, const float*, const void*, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t);
constexpr uint64_t MAKE = 0x04513E70, SOURCE = 0x03E8E090, LABEL = 0x045077B0, UNGROUP = 0x0450A780, SUBMIT = 0x04465310, OPTION = 0x044FBFC0, VISIT = 0x044CAFC0, DATAGET = 0x03CD5240, DATACLOSE = 0x03CD4D80, DATAUNLOAD = 0x03CD5070, ENTRIES = 0x03E8DA00;
constexpr uint32_t LUCIA = 0x9D28EA9C, JASON = 0x39C5D33F, RULES = 0x99FE0B46, RULESJ = 0x1BD6BD4D;
static uint8_t* image; static constexpr uint64_t image_size = 0x0B000000;
static std::map<uint64_t, void*> hooks; static std::vector<std::string> logs, states, results, closed;
static vise_tick_fn tick; static vise_event_fn on_open, on_hello, on_turn, on_picker;
static int asked_placed; // the game does not mark clerks this way: must not be used
static int next_id = 100, native_calls; static uint64_t stack_seen[6]; static uint32_t sent_action, sent_type; static float sent[3]; static int sent_count;
struct Entry { uint32_t item, tag; uint64_t z[2]; };
struct Node { uint32_t key, label, flags, x; uint64_t b; Node** kids; uint16_t nk, ck; uint32_t p; Entry* ents; uint16_t ne, ce; uint32_t p2; };
struct Rec { uint32_t set, p; Node** roots; uint16_t n, c; uint32_t p2; void* e; uint16_t ne, ce; uint32_t p3; };
struct Db { uint64_t a, b; Rec* recs; uint16_t n, c; uint32_t p; };
struct Person { uint32_t model; float x, y, z, speed; bool placed, dead, human; };
static std::map<uint64_t, Person> people; static uint64_t near_list[5 + 2 * 16];
static std::set<uint64_t> shop; // section << 32 | item
static uint32_t played = 0xD058819F; static uint64_t partner_id; static std::map<uint32_t, std::string> names, words_now;
static std::string unhex(const std::string& h) { std::string o; for (size_t i = 0; i + 1 < h.size(); i += 2) o += char(std::stoi(h.substr(i, 2), nullptr, 16)); return o; }
static uint64_t g_make(void*, uint64_t, const float*, const void*, uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{ uint64_t v[]{a, b, c, d, e, f}; std::memcpy(stack_seen, v, sizeof(v)); return static_cast<uint64_t>(++next_id); }
static void g_source(Ctx* c) { const auto rules = uint32_t(c->args[2]); c->result[0] = (rules == RULES || rules == RULESJ) && shop.count(uint64_t{uint32_t(c->args[3])} << 32 | uint32_t(c->args[0])); }
static void g_none(Ctx*) {}
static Rec* fake_sets; static std::map<uint32_t, uint64_t> filled; static std::vector<uint32_t> entries_asked; // what another mod answers for a section
static Node* deep(Node* n, uint32_t key) { if (n->key == key) return n; for (int i = 0; i < n->nk; ++i) if (Node* f = deep(n->kids[i], key)) return f; return nullptr; }
static void g_entries(Ctx* c) { const auto key = uint32_t(c->args[1]); entries_asked.push_back(key); Node* n = nullptr; for (int i = 0; i < 2; ++i) if (fake_sets[i].set == uint32_t(c->args[0])) n = deep(fake_sets[i].roots[0], key);
    if (filled.count(key)) { c->result[0] = 0x1234; c->result[1] = filled[key]; } else { c->result[0] = n ? uint64_t(n->ents) : 0; c->result[1] = n ? n->ne : 0; } }
static void g_option(Ctx* c) { c->result[0] = uint64_t(++next_id); }
extern "C" void g_submit(Ctx* c) { auto* d = reinterpret_cast<uint8_t*>(c->args[0]); auto* t = reinterpret_cast<uint64_t*>(c->args[1]);
    std::memcpy(sent, d + 0x10, 12); std::memcpy(&sent_action, d + 0x20, 4); std::memcpy(&sent_type, reinterpret_cast<uint8_t*>(t[2]) + 0x18, 4); ++sent_count; }
static std::string str(vise_str_view_t v) { return std::string(v.data, v.len); }
static H* hook(uint64_t r) { return reinterpret_cast<H*>(hooks[r]); }
static uint64_t call(uint64_t rva, std::vector<uint64_t> a) { uint64_t r[4]{}; const int n = int(a.size()); a.resize(32); Ctx c{a.data(), r, n, 0}; hook(rva)(&c); return r[0]; }
static void line(uint64_t g, uint32_t type, uint32_t set, uint32_t rules, uint32_t section, std::vector<uint32_t> items, const char* label);
static bool said(const char* s) { for (auto& l : logs) if (l.find(s) != std::string::npos) return true; return false; }
static std::string state(const char* key) { const std::string& j = states.back(), k = std::string("\"") + key + "\":"; auto p = j.find(k); if (p == std::string::npos) return "?"; p += k.size();
    const bool q = j[p] == '"'; if (q) ++p; return j.substr(p, j.find_first_of(q ? "\"" : ",}", p) - p); }
static void ask(const char* way) { on_open(nullptr, {"", 0}, {way, std::strlen(way)}); }
static void picker(const char* way) { on_picker(nullptr, {"", 0}, {way, std::strlen(way)}); tick(nullptr, 0.016); }
static void press(const char* way) { on_turn(nullptr, {"", 0}, {way, std::strlen(way)}); tick(nullptr, 0.016); }
static void ticks(int ms) { Sleep(DWORD(ms)); tick(nullptr, 0.016); }
static uint64_t rack(float x, float y, float z, uint32_t set, uint32_t rules, uint32_t section, std::vector<uint32_t> items, const char* label = "SHIRTS")
{
    alignas(16) float p[4] = {x, y, z, 0}; uint64_t o{};
    const uint64_t g = reinterpret_cast<Make*>(hooks[MAKE])(&o, 0xAF7C55A7, p, p, 11, 12, 13, 14, 15, 16);
    line(g, 0x86466347, set, rules, section, items, label);
    return g;
}
static void line(uint64_t g, uint32_t type, uint32_t set, uint32_t rules, uint32_t section, std::vector<uint32_t> items, const char* label)
{
    const uint64_t option = call(OPTION, {g, type});
    for (uint32_t i : items) if (call(SOURCE, {i, set, rules, section, 0})) break; // the shop stops at the first item it sells
    call(LABEL, {option, reinterpret_cast<uint64_t>(label)});
}
// who, type and words of line n as the script gets them
struct Shown { int who = 0; uint32_t type = 0; std::string text; bool on = false; };
static std::vector<Shown> shown() { std::vector<Shown> v; const std::string& j = states.back(); size_t p = 0;
    while ((p = j.find("{\"who\":", p)) != std::string::npos) { Shown s; s.who = std::atoi(j.c_str() + p + 7); size_t q = j.find("\"text\":\"", p) + 8; s.text = unhex(j.substr(q, j.find('"', q) - q));
        s.type = uint32_t(std::strtoul(j.c_str() + j.find("\"type\":", p) + 7, nullptr, 10)); s.on = j.compare(j.find("\"on\":", p) + 5, 4, "true") == 0; v.push_back(s); ++p; } return v; }
static bool one(int who, const char* text, bool on) { auto v = shown(); return v.size() == 1 && v[0].who == who && v[0].type == 0x86466347 && v[0].text == text && v[0].on == on; }
static bool two(int who1, const char* t1, int who2, const char* t2, uint32_t type2) { auto v = shown(); return v.size() == 2 && v[0].who == who1 && v[0].type == 0x86466347 && v[0].text == t1 && v[0].on
    && v[1].who == who2 && v[1].type == type2 && v[1].text == t2 && v[1].on; }
static vise_status_t natives(void*, uint64_t hash, vise_native_ctx_v1* c)
{
    ++native_calls;
    auto it = people.find(c->args[0]); Person* p = it == people.end() ? nullptr : &it->second;
    switch (hash) {
    case 0x6471F11FF69D8A77: c->returns[0] = 1; c->returns[1] = 0x77; return VISE_OK;
    case 0x6C660BB25792A0F9: if (!p) return VISE_ERR_NOT_FOUND; std::memcpy(c->returns, &p->x, 12); return VISE_OK;
    case 0x6DEF2C9A2589560C: c->returns[0] = p ? p->model : 0; return VISE_OK;
    case 0x5ACC207E04945AEF: if (p) std::memcpy(c->returns, &p->speed, 4); return VISE_OK;
    case 0xB24B442EEC7E6F09: ++asked_placed; c->returns[0] = p && p->placed; return VISE_OK;
    case 0x18AFB44582A4E077: c->returns[0] = p && p->dead; return VISE_OK;
    case 0x566D8862467FF9E2: c->returns[0] = p && p->human; return VISE_OK;
    case 0x6BB683FC651CCE47: c->returns[0] = played; return VISE_OK;
    case 0xDA47D31E9BE29968: c->returns[0] = partner_id; c->returns[1] = partner_id ? 0x77 : 0; return VISE_OK;
    case 0x5649534554584C47: { auto n = names.find(uint32_t(c->args[0])); if (n == names.end()) return VISE_OK; std::memcpy(reinterpret_cast<void*>(c->args[1]), n->second.c_str(), n->second.size() + 1); c->returns[0] = n->second.size(); return VISE_OK; }
    case 0x5649534554584C31: words_now[uint32_t(c->args[0])] = reinterpret_cast<const char*>(c->args[1]); c->returns[0] = 1; return VISE_OK;
    case 0x5649534554584C30: words_now.erase(uint32_t(c->args[0])); c->returns[0] = 1; return VISE_OK;
    case 0x8173B594DC070A03: { CHECK(c->arg_count == 4); uint64_t n = 0; for (auto& [id, q] : people) if (id != 1) { near_list[5 + n * 2] = id; near_list[6 + n * 2] = 0x77; ++n; }
        near_list[2] = n; *reinterpret_cast<uint64_t*>(c->args[2]) = reinterpret_cast<uint64_t>(near_list); return VISE_OK; }
    }
    CHECK(!"unknown native"); return VISE_ERR_NOT_FOUND;
}
// a store's data file as the game has it in memory: root > kind > points > item...
struct FakeFile {
    struct Value { uint32_t name, hash, index; uint8_t kind, is_hash; uint16_t pad; };
    struct Item { uint32_t name; uint16_t parent, child, next, prev, first; uint8_t count, pad; };
    std::vector<Value> values; std::vector<float> vectors; std::vector<Item> items{{0xC090AFAD, 0xFFFF, 1, 0xFFFF, 0xFFFF, 0, 0, 0}, {0x77, 0, 2, 0xFFFF, 0xFFFF, 0, 0, 0}, {0x87F41B44, 1, 3, 0xFFFF, 0xFFFF, 0, 0, 0}};
    alignas(8) uint8_t data[0x60]{}, file[0x30]{}, holder[0x90]{};
    void add(uint32_t section, float x, float y, float z, uint32_t gender = 0) {
        const auto first = uint16_t(values.size()); values.push_back({0x15906666, clerk::section_code(section), 0, 2, 1, 0}); if (gender) values.push_back({0x1234, gender, 0, 2, 1, 0});
        values.push_back({0x98A6CEEA, 1, uint32_t(vectors.size() / 3), 1, 0, 0}); vectors.insert(vectors.end(), {x, y, z});
        items.push_back({0xD3B360C4, 2, 0xFFFF, uint16_t(items.size() + 1), 0xFFFF, first, uint8_t(values.size() - first), 0}); }
    uint8_t* finish(uint32_t id, bool loaded = true) { items.back().next = 0xFFFF; auto put = [](uint8_t* p, auto v) { std::memcpy(p, &v, sizeof(v)); };
        put(data + 4, uint32_t(values.size())); put(data + 8, values.data()); put(data + 0x28, vectors.data()); put(data + 0x44, uint32_t(items.size())); put(data + 0x48, items.data());
        put(file + 8, &data[0]); put(file + 0x10, id); file[0x2D] = loaded; put(holder + 0x88, &file[0]); return holder; }
};
// another mod's jump on a game function, as hook libraries write it: five bytes, the game's own code after them,
// to a stub nearby that goes to the mod. With "jumped" the whole test runs on top of these.
static uint8_t* stubs; static int foreign_calls;
static void foreign_source(Ctx* c) { ++foreign_calls; g_source(c); }
static void put_jump(uint64_t rva, const std::vector<uint8_t>& code, void* to)
{
    std::memcpy(image + rva, code.data(), code.size()); uint8_t jmp[14] = {0xFF, 0x25}; std::memcpy(jmp + 6, &to, 8); std::memcpy(stubs, jmp, 14);
    const auto rel = int32_t(stubs - (image + rva + 5)); image[rva] = 0xE9; std::memcpy(image + rva + 1, &rel, 4); stubs += 16;
}
int main(int argc, char** argv)
{
    const bool jumped = argc > 2;
    image = static_cast<uint8_t*>(VirtualAlloc(nullptr, image_size, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
    // the submit function: the bytes the plugin checks, patched to a jump once it has loaded
    const uint8_t sb[] = {0x56, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00}; std::memcpy(image + SUBMIT, sb, sizeof(sb));
    static Entry ea[]{{1}, {2}}, eb[]{{3}}, ec[]{{4}}, ed[]{{5}}, ej[]{{6}}, ek[]{{7}}, eo[]{{8}}, ey[]{{9}};
    auto leaf = [](uint32_t k, Entry* e, uint16_t n) { Node v{}; v.key = k; v.flags = 2; v.ents = e; v.ne = v.ce = n; return v; };
    static Node a = leaf(0x28ABCF3B, ea, 2), b = leaf(0xFAF3C3BD, eb, 1), c = leaf(0x958ED071, ec, 1), d = leaf(0x11111111, ed, 1), j = leaf(0x1E2BAB94, ej, 1), k = leaf(0x3AAA6AC8, ek, 1), armor = leaf(0x22222222, eo, 1), jeye = leaf(0xBC41C7C2, ey, 1);
    static Node* sub[] = {&b, &d}; static Node par{}; par.key = 0x5555; par.flags = 9; par.kids = sub; par.nk = par.ck = 2;
    static Node* kids[] = {&a, &par, &c, &armor}; static Node root{}; root.key = 0x44C6B5A1; root.kids = kids; root.nk = root.ck = 4; static Node* roots[] = {&root};
    static Node* jk[] = {&j, &k, &jeye}; static Node jroot{}; jroot.key = 0x44C6B5A1; jroot.kids = jk; jroot.nk = jroot.ck = 3; static Node* jroots[] = {&jroot};
    static Rec rec[2]{}; rec[0].set = LUCIA; rec[0].roots = roots; rec[0].n = 1; rec[1].set = JASON; rec[1].roots = jroots; rec[1].n = 1; fake_sets = rec; static Db db{}; db.recs = rec; db.n = 2;
    shop = {uint64_t{0x28ABCF3B} << 32 | 2, uint64_t{0xFAF3C3BD} << 32 | 3, uint64_t{0x958ED071} << 32 | 4, uint64_t{0x1E2BAB94} << 32 | 6, uint64_t{0x3AAA6AC8} << 32 | 7, uint64_t{0x22222222} << 32 | 8, uint64_t{0xBC41C7C2} << 32 | 9};
    people[1] = {0x3F959856, 1850, 690, 4.6f, 0, true, false, true};
    vise_host_api_v1 h{}; h.size = sizeof(h); h.abi_major = VISE_ABI_MAJOR; h.abi_minor = VISE_ABI_MINOR; h.ctx = &h;
    h.log = [](void*, vise_log_level_t, vise_str_view_t m) { logs.push_back(str(m)); };
    h.register_tick = [](void*, vise_tick_fn f, void*, vise_handle_t* o) { tick = f; *o = {1, 1}; return VISE_OK; };
    h.unregister_tick = [](void*, vise_handle_t) { return VISE_OK; };
    h.query_capability = [](void*, vise_str_view_t, int32_t* o) { *o = 1; return VISE_OK; };
    h.target_image = [](void*, vise_target_image_info_v1* o) { o->base_address = reinterpret_cast<uint64_t>(image); o->image_size = image_size; return VISE_OK; };
    h.subscribe_event = [](void*, vise_str_view_t n, vise_event_fn f, void*, vise_handle_t* o) { (str(n) == "clerk_shop.open" ? on_open : str(n) == "clerk_shop.turn" ? on_turn : str(n) == "clerk_shop.picker" ? on_picker : on_hello) = f; *o = {2, 1}; return VISE_OK; };
    h.unsubscribe_event = [](void*, vise_handle_t) { return VISE_OK; };
    h.emit_event = [](void*, vise_str_view_t n, vise_str_view_t p, uint32_t) { (str(n) == "clerk_shop.state" ? states : str(n) == "clerk_shop.closed" ? closed : results).push_back(str(p)); return VISE_OK; };
    h.invoke_native = natives;
    static bool refuse = false;
    h.register_hook = [](void*, const vise_hook_desc_v1* q, vise_handle_t* o) {
        if (image[q->target_rva] == 0xE9 || refuse) { if (!refuse) hooks[q->target_rva] = image + q->target_rva; return VISE_ERR_NOT_FOUND; } // as VISE does: does not start with the expected bytes
        *q->original = q->target_rva == ENTRIES ? reinterpret_cast<void*>(&g_entries) : q->target_rva == MAKE ? reinterpret_cast<void*>(&g_make) : q->target_rva == SOURCE ? reinterpret_cast<void*>(&g_source) : q->target_rva == OPTION ? reinterpret_cast<void*>(&g_option) : reinterpret_cast<void*>(&g_none);
        hooks[q->target_rva] = q->detour; *o = {3, 1}; return VISE_OK; };
    const std::string file = std::string(argv[1]).substr(0, std::string(argv[1]).find_last_of("\\/") + 1) + "clerk_shop_racks.txt";
    { std::FILE* f = nullptr; if (!fopen_s(&f, file.c_str(), "wb") && f) { std::fputs("junk\n9D28EA9C 99FE0B46 22222222 1850.0 2690.0\n9D28EA9C 99FE0B46 33333333 1850.0 690.0\n\n", f); std::fclose(f); } }
    // the game's prompt types: Triangle, a lookalike on Square, a hold prompt on Square, a lookalike on another button
    static uint32_t types[5][84]{}; for (int t = 0; t < 5; ++t) { for (uint32_t w = 0; w < 84; ++w) types[t][w] = w * 7; }
    types[0][0] = 0x10; types[0][2] = 0xE3BF959B; for (int w = 3; w < 60; ++w) types[0][w] = 9; types[1][0] = 0x20; types[1][2] = 5; types[2][0] = 0x86466347; types[2][2] = 0xD51B784F;
    types[3][0] = 0x90000001; types[3][2] = 0xE3BF959B; types[3][40] = 1; types[4][0] = 0xA0000000; types[4][2] = 6;
    const HMODULE m = LoadLibraryA(argv[1]); CHECK(m != nullptr); if (!m) return 1;
    auto init = reinterpret_cast<vise_plugin_entry_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_init")));
    auto stop = reinterpret_cast<vise_plugin_shutdown_fn>(reinterpret_cast<void*>(GetProcAddress(m, "vise_plugin_shutdown")));
    vise_plugin_info_v1 info{}; info.size = sizeof(info);
    if (jumped) {
        stubs = image + 0x1000; const std::vector<uint8_t> code{0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78};
        refuse = true; CHECK(init(&h, &info) == VISE_ERR_NOT_FOUND); refuse = false;                                    // nothing known there
        auto other = code; other[7] = 0x11; put_jump(OPTION, other, reinterpret_cast<void*>(&g_option)); CHECK(init(&h, &info) == VISE_ERR_NOT_FOUND); // a jump in some other function
        put_jump(OPTION, code, reinterpret_cast<void*>(&g_option)); put_jump(SOURCE, code, reinterpret_cast<void*>(&foreign_source)); logs.clear(); hooks.clear();
        put_jump(ENTRIES, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89, 0xCE, 0x78}, reinterpret_cast<void*>(&g_entries));
        uint8_t* const s = image + SUBMIT; const uint8_t was = s[0]; s[0] = 0xE9; CHECK(init(&h, &info) == VISE_OK); stop(&h); s[0] = was;   // the function we only call may be hooked too
        { Ctx q{}; uint64_t args[5]{2, LUCIA, RULES, 0x28ABCF3B, 0}, r[4]{}; q = {args, r, 5, 0}; const int n = foreign_calls; reinterpret_cast<H*>(image + SOURCE)(&q); CHECK(r[0] == 1 && foreign_calls == n + 1); foreign_calls = 0; } // stopped: goes to the other mod
        logs.clear(); hooks.clear();                                                                                     // and started again on top of our own old jump
    }
    CHECK(init(&h, &info) == VISE_OK); CHECK(hooks.size() == 10 && tick && on_open && on_hello && on_turn && on_picker);
    { uint8_t jmp[] = {0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xE0}; void* f = reinterpret_cast<void*>(&g_submit); std::memcpy(jmp + 2, &f, 8); std::memcpy(image + SUBMIT, jmp, sizeof(jmp)); }
    if (jumped) { CHECK(said("another mod already uses 3 of the game functions")); CHECK(image[SOURCE] == 0xE9 && image[SOURCE + 5] == 0x28 && call(SOURCE, {2, LUCIA, RULES, 0x28ABCF3B, 0}) == 1 && foreign_calls == 1); }
    else CHECK(!said("another mod already uses"));
    // 1: out in the world nothing is asked of the game at all
    for (int i = 0; i < 5; ++i) ticks(110);
    ticks(500); CHECK(native_calls == 0 && states.back() == "{\"racks\":0,\"clerk\":\"\"}" && said("2 racks remembered"));
    ask("[1]"); CHECK(results.back() == "\"no rack\"" && sent_count == 0);
    // 2: racks as the real shop sets them up; the item list is not loaded yet, so one section opens
    const uint64_t g1 = rack(1850, 691, 4.6f, LUCIA, RULES, 0x28ABCF3B, {1, 2}); CHECK(stack_seen[0] == 11 && stack_seen[5] == 16);
    ask("[1]"); CHECK(results.back() == "\"opening one section\"" && sent_count == 1 && sent[1] == 691.f && sent_action == 0x86466347 && sent_type == 0x1F998B4D);
    Db* pdb = &db; std::memcpy(image + 0x0ABB8E50, &pdb, 8);
    const uint64_t g2 = rack(1850.2f, 690.1f, 4.6f, JASON, RULESJ, 0x1E2BAB94, {6}, "<img id='jason'/>\xE2\x80\x8A JASON'S POLO SHIRTS"); // closer, but Jason's
    { const uint64_t x = rack(1853, 693, 4.9f, LUCIA, RULES, 0xFAF3C3BD, {3}), y = rack(1846, 690, 4.9f, LUCIA, RULES, 0x958ED071, {4}); ticks(510); call(UNGROUP, {x}); call(UNGROUP, {y}); }
    rack(1850, 690.1f, 4.6f, LUCIA, RULES, 0x11111111, {5});                         // closest, sells nothing
    { alignas(16) float p[4] = {1850, 690, 4.6f, 0}; uint64_t o{}; reinterpret_cast<Make*>(hooks[MAKE])(&o, 0x1234, p, p, 0, 0, 0, 0, 0, 0); call(SOURCE, {3, LUCIA, RULES, 0xFAF3C3BD, 0}); } // not a rack
    ticks(510); CHECK(state("racks") == "2" && state("clerk") == "");
    // 3: Lucia gets her nearest selling rack, listing every item sold to her
    names = {{0x28ABCF3B, "T-Shirts"}, {0x1E2BAB94, "Polo Shirts"}, {0x22222222, "Body Armor"}};
    ask("[1]"); CHECK(results.back() == "\"opening\"" && sent_count == 2 && sent[1] == 691.f && said("3 items from 3 of 5 sections (1 its own)") && said("left out, no rack: 22222222 Body Armor"));
    CHECK(kids[0] != &a && kids[0]->nk == 0 && kids[0]->ne == 3 && kids[0]->ents[0].item == 2 && kids[0]->ents[1].item == 3 && kids[0]->ents[2].item == 4);
    CHECK(words_now.size() == 1 && words_now[0x28ABCF3B] == "LUCIA'S CLOTHING");
    CHECK(call(SOURCE, {3, LUCIA, RULES, 0x28ABCF3B, 0}) == 1 && call(SOURCE, {4, LUCIA, RULES, 0x28ABCF3B, 0}) == 1);  // from other sections: the menu keeps them
    CHECK(call(SOURCE, {5, LUCIA, RULES, 0x28ABCF3B, 0}) == 0 && call(SOURCE, {3, JASON, RULES, 0x28ABCF3B, 0}) == 0 && call(SOURCE, {8, LUCIA, RULES, 0x28ABCF3B, 0}) == 0);  // not sold, other set, no rack
    // 4: the menu shows a dressed-up copy of her; once that is gone everything is put back
    people[20] = {0x3F959856, 1851, 690, 4.6f, 0, true, false, true}; people[7] = {0xDD48829D, 1852, 690, 4.6f, 0, true, false, true};
    ticks(510); CHECK(kids[0] != &a && state("clerk") == ""); ticks(1500); CHECK(kids[0] != &a); // no prompt over an open menu
    people.erase(20); ticks(510); CHECK(kids[0] != &a); ticks(800); CHECK(kids[0] == &a && words_now.empty() && said("menu closed") && call(SOURCE, {3, LUCIA, RULES, 0x28ABCF3B, 0}) == 0);
    // 4b: a mod that fills the racks itself: one whole section at a time, and nothing of ours in its lists
    { SetEnvironmentVariableA("EXTENDEDSHOPS_API", "1F00"); names[0x958ED071] = "Boots"; names[0xFAF3C3BD] = "Jewelry"; filled = {{0x28ABCF3B, 114}, {0xFAF3C3BD, 174}, {0x958ED071, 1300}, {0x22222222, 7}};
      const Node ra = a, rb = b, rc = c; const auto entries = [](uint32_t set, uint32_t key) { uint64_t args[3]{set, key, 0}, r[4]{}; Ctx q{args, r, 3, 0}; hook(ENTRIES)(&q); CHECK(args[1] == key); return r[1]; };
      const auto menu = [] { people[20] = {0x3F959856, 1851, 690, 4.6f, 0, true, false, true}; ticks(510); CHECK(state("clerk") == ""); ticks(1500); }; const auto leave = [] { people.erase(20); ticks(510); ticks(1300); };
      ticks(510); CHECK(one(1, "T-SHIRTS 1/3", true) && state("pages") == "3"); // the nearest rack's section first
      ask("[1]"); CHECK(results.back() == "\"opening\"" && kids[0] == &a && words_now.empty() && said("section 28ABCF3B T-Shirts, 1 of 3")); // its own: opened as it is
      entries_asked.clear(); CHECK(entries(LUCIA, 0x28ABCF3B) == 114 && entries_asked.back() == 0x28ABCF3B); menu(); leave(); CHECK(said("section 28ABCF3B T-Shirts: the menu was given 114 items (menu closed)"));
      ticks(210); CHECK(one(1, "JEWELRY 2/3", true)); // closed: the next one is up
      CHECK(said("offers 3 sections of 4 kinds of racks (Lucia): 1 T-Shirts 2, 2 Jewelry 1, 3 Boots 1, NOT 33333333 0,"));
      press("[1]"); CHECK(one(1, "BOOTS 3/3", true) && said("section changed by the player ([1])")); press("[1]"); CHECK(one(1, "T-SHIRTS 1/3", true)); press("[-1]"); CHECK(one(1, "BOOTS 3/3", true)); // round and round, shown at once
      ask("[1]"); Node* f = kids[0]; CHECK(results.back() == "\"opening\"" && f != &a && f->key == 0x28ABCF3B && f->ents == ec && f->ne == 1 && f->nk == 0 && words_now.size() == 1 && words_now[0x28ABCF3B] == "Boots");
      CHECK(entries(LUCIA, 0x28ABCF3B) == 1300 && entries_asked.back() == 0x958ED071); // the other mod's whole list of the wanted section
      CHECK(entries(JASON, 0x28ABCF3B) == 114 && entries_asked.back() == 0x28ABCF3B && entries(LUCIA, 0xFAF3C3BD) == 174); CHECK(entries(LUCIA, 0x28ABCF3B) == 1300);
      CHECK(call(SOURCE, {4, LUCIA, RULES, 0x28ABCF3B, 0}) == 1 && call(SOURCE, {2, LUCIA, RULES, 0x28ABCF3B, 0}) == 0 && call(SOURCE, {3, LUCIA, RULES, 0x28ABCF3B, 0}) == 0); // sold as at that section's own rack
      { const uint64_t x = rack(1853, 694, 4.6f, LUCIA, RULES, 0x28ABCF3B, {1, 2}); ticks(510); CHECK(kids[0] == f); call(UNGROUP, {x}); CHECK(call(SOURCE, {4, LUCIA, RULES, 0x28ABCF3B, 0}) == 1); } // a rack set up meanwhile is asked as itself
      menu(); CHECK(kids[0] == f); people.erase(20); ticks(210); CHECK(state("clerk") == "" && kids[0] == f); ticks(210); CHECK(state("clerk") == ""); // just closed: nothing to press until the next one is up
      leave(); CHECK(kids[0] == &a && words_now.empty() && said("section 958ED071 Boots: the menu was given 1300 items (menu closed)")); ticks(210); CHECK(one(1, "T-SHIRTS 1/3", true));
      CHECK(entries(LUCIA, 0x28ABCF3B) == 114 && !std::memcmp(&ra, &a, sizeof(a)) && !std::memcmp(&rb, &b, sizeof(b)) && !std::memcmp(&rc, &c, sizeof(c)));
      press("[1]"); ask("[1]"); CHECK(kids[0] != &a && kids[0]->ents == eb); ask("[1]"); CHECK(kids[0] != &a && kids[0]->ents == eb); // asked again: the same one, not the next
      ask("[2]"); CHECK(results.back() == "\"opening\"" && jk[0] == &j && kids[0] == &a); ask("[9]"); // one rack only: that rack, untouched
      SetEnvironmentVariableA("EXTENDEDSHOPS_API", nullptr); filled.clear(); names.erase(0x958ED071); names.erase(0xFAF3C3BD); ask("[1]"); CHECK(kids[0]->nk == 0 && kids[0]->ne == 3); // without it: one list as ever
      menu(); leave(); ticks(510); CHECK(kids[0] == &a && state("pages") == "0"); }
    // 4c: the script shows the sections as a list of the game's own: the prompt keeps the shop's words, the state carries the
    // list, a pick opens that section whatever is on the prompt, and after the menu the list is asked back on the next one
    { SetEnvironmentVariableA("EXTENDEDSHOPS_API", "1F00"); names[0x958ED071] = "Boots"; names[0xFAF3C3BD] = "Jewelry"; filled = {{0x28ABCF3B, 114}, {0xFAF3C3BD, 174}, {0x958ED071, 1300}, {0x22222222, 7}};
      const auto menu = [] { people[20] = {0x3F959856, 1851, 690, 4.6f, 0, true, false, true}; ticks(510); CHECK(state("clerk") == ""); ticks(1500); }; const auto leave = [] { people.erase(20); ticks(510); ticks(1300); };
      const std::string list = "\"keys\":[" + std::to_string(0x28ABCF3Bu) + "," + std::to_string(0xFAF3C3BDu) + "," + std::to_string(0x958ED071u) + "],\"names\":[\"542d536869727473\",\"4a6577656c7279\",\"426f6f7473\"]}";
      const auto entries = [](uint32_t set, uint32_t key) { uint64_t args[3]{set, key, 0}, r[4]{}; Ctx q{args, r, 3, 0}; hook(ENTRIES)(&q); return r[1]; };
      ticks(510); CHECK(shown().size() == 1 && shown()[0].text.find("/3") != std::string::npos && states.back().find("\"s1\"") == std::string::npos && closed.empty()); // not asked for: as before
      picker("[1]"); CHECK(said("the sections are chosen from a list at the clerk") && one(1, "ALL CLOTHING", true) && state("pages") == "3"); // one line, the shop's words
      CHECK(states.back().find("\"s1\":{\"at\":") != std::string::npos && states.back().find(list) != std::string::npos && states.back().find("\"s2\"") == std::string::npos);
      ask(("[1," + std::to_string(0x958ED071u) + "]").c_str()); CHECK(results.back() == "\"opening\"" && kids[0] != &a && kids[0]->ents == ec && said("section 958ED071 Boots, 3 of 3")); // the one picked
      CHECK(entries(LUCIA, 0x28ABCF3B) == 1300); menu(); CHECK(closed.empty()); leave(); CHECK(kids[0] == &a && closed.size() == 1 && closed.back() == "{\"who\":1,\"at\":1}"); // closed: the list again, on the next one
      ticks(210); CHECK(one(1, "ALL CLOTHING", true) && states.back().find("\"s1\":{\"at\":1,") != std::string::npos);
      ask(("[1.0, " + std::to_string(0xFAF3C3BDu) + ".0]").c_str()); CHECK(kids[0] != &a && kids[0]->ents == eb); // numbers written as 2.0 are read too
      ask("[1,77]"); CHECK(kids[0] != &a && kids[0]->ents == eb); ask("[1]"); CHECK(kids[0] != &a && kids[0]->ents == eb); // no such section, or none named: the one it is on
      CHECK(entries(LUCIA, 0x28ABCF3B) == 174); menu(); leave(); CHECK(kids[0] == &a && closed.size() == 2 && closed.back() == "{\"who\":1,\"at\":3}");
      ask("[2]"); CHECK(results.back() == "\"opening\"" && jk[0] == &j && kids[0] == &a); menu(); leave(); CHECK(closed.size() == 3 && closed.back().find("{\"who\":2,") == 0); // the other one's
      picker("[0]"); CHECK(said("the sections are chosen on the clerk's prompt")); ticks(210); CHECK(one(1, "BOOTS 3/3", true) && states.back().find("\"s1\"") == std::string::npos);
      ask("[1]"); CHECK(entries(LUCIA, 0x28ABCF3B) == 1300); menu(); leave(); CHECK(closed.size() == 3); // the script cannot show a list: nothing asked back
      SetEnvironmentVariableA("EXTENDEDSHOPS_API", nullptr); filled.clear(); names.erase(0x958ED071); names.erase(0xFAF3C3BD); ticks(510); CHECK(kids[0] == &a && state("pages") == "0"); }
    // 5: alone at the clerk: one line, ours; with Jason there too: his line, with the shop's own portrait
    ticks(510); CHECK(state("clerk") == "07000000000000007700000000000000" && one(1, "ALL CLOTHING", true));
    CHECK(state("x") == "1852.000" && state("z") == "4.950" && state("a") == "true" && state("c") == "14"); // stands on the clerk, set up like the racks
    { const auto n = state("racks"); alignas(16) float p[4] = {1852, 690, 4.95f, 0}, zero[4]{}; uint64_t o{}; const uint64_t g = reinterpret_cast<Make*>(hooks[MAKE])(&o, 0xAF7C55A7, p, zero, 0, 0, 0, 0, 0, 0);
      call(OPTION, {g, 0x86466347}); call(SOURCE, {7, JASON, RULESJ, 0x3AAA6AC8, 0}); ticks(510); CHECK(state("racks") == n && state("c") == "14"); }  // our own prompt is no rack
    people[7].x = 1852.2f; ticks(510); CHECK(state("x") == "1852.000"); people[7].x = 1851; for (int i = 0; i < 4; ++i) ticks(510); CHECK(state("x") == "1851.000"); people[7].x = 1852; for (int i = 0; i < 4; ++i) ticks(510);
    people[5] = {0x1545B75D, 1850, 685, 4.6f, 0, true, false, true}; partner_id = 5;
    #define JASONS "<img id='jason'/>\xE2\x80\x8A JASON'S CLOTHING"
    ticks(510); CHECK(one(1, "ALL CLOTHING", true)); // the list of prompt types is not loaded: never two lines on one button
    uint32_t* pt = &types[0][0]; const uint16_t five = 5; std::memcpy(image + 0x0A9B3EB8, &pt, 8); std::memcpy(image + 0x0A9B3EC0, &five, 2);
    ticks(510); CHECK(two(2, JASONS, 1, "LUCIA'S CLOTHING", 0x90000001) && said("type 90000001, 80 of 81 settings alike") && state("clerk").substr(0, 2) == "07");
    { SetEnvironmentVariableA("EXTENDEDSHOPS_API", "1F00"); names[0x958ED071] = "Boots"; names[0xFAF3C3BD] = "Jewelry"; ticks(1100); ticks(510); auto v = shown(); // both here: a section each, no third line
      CHECK(v.size() == 2 && v[0].who == 2 && v[1].who == 1 && v[1].text.find("/3") != std::string::npos);
      const auto away = people[5]; people.erase(5); partner_id = 0; ticks(510); v = shown(); CHECK(v.size() == 2 && v[0].who == 1 && v[0].type == 0x86466347 && v[1].who == 3 && v[1].type == 0x90000001 && v[1].text == "NEXT SECTION" && v[1].on); // alone: Square goes on
      const auto was = v[0].text; press("[1]"); CHECK(shown()[0].text != was); press("[-1]"); CHECK(shown()[0].text == was);
      people[5] = away; partner_id = 5; SetEnvironmentVariableA("EXTENDEDSHOPS_API", nullptr); names.erase(0x958ED071); names.erase(0xFAF3C3BD); ticks(510); CHECK(shown().size() == 2 && shown()[1].text == "LUCIA'S CLOTHING"); }
    people[5].model = 0xABCD; ticks(510); CHECK(shown().size() == 2); people[5].model = 0x1545B75D;   // changed into somebody else by a mod
    people[5].y = 750; ticks(510); CHECK(one(1, "ALL CLOTHING", true)); people[5].y = 685;            // too far away
    partner_id = 0; ticks(510); CHECK(shown().size() == 2); partner_id = 5;                            // there, not known as partner
    ask("[2]"); CHECK(jk[0] == &j && kids[0] == &a && sent[1] == 690.1f && sent_action == 0x86466347 && said("for the other character")); // one rack known: nothing to add
    // a rack for both characters: Jason's line there has its own prompt type, and it is a section Jason can buy from
    const uint64_t g3 = rack(1851, 690, 4.6f, LUCIA, RULES, 0x28ABCF3B, {1, 2}, "T-SHIRTS"); line(g3, 0xB0000000, JASON, RULESJ, 0xBC41C7C2, {9}, "JASON'S EYEWEAR");
    ticks(510); CHECK(two(2, JASONS, 1, "LUCIA'S CLOTHING", 0xB0000000) && said("second line has prompt type B0000000"));
    ask("[2]"); CHECK(jk[0] != &j && jk[0]->ne == 2 && jk[0]->ents[0].item == 6 && jk[0]->ents[1].item == 9 && kids[0] == &a && sent[1] == 690.1f && sent_action == 0x86466347);
    CHECK(words_now[0x1E2BAB94] == "JASON'S CLOTHING"); // his own rack is used, though the shared one is nearer
    ask("[1]"); CHECK(jk[0] == &j && kids[0] != &a && kids[0]->ents[0].item == 2 && words_now.size() == 1);
    call(UNGROUP, {g3}); ticks(510);
    // 6: playing Jason it is the other way round, also in somebody else's body; Jason keeps Triangle
    ask("[9]"); ticks(1); played = 0x072B3FF4; ticks(510); CHECK(two(1, "JASON'S CLOTHING", 2, "LUCIA'S CLOTHING", 0xB0000000)); played = 0xD058819F;
    played = 0x072B3FF4; people[1].model = 0x1545B75D; people[5].model = 0x3F959856; ask("[1]"); CHECK(jk[0] != &j && kids[0] == &a);
    people[1].model = 0x9999; ask("[1]"); CHECK(jk[0] != &j && kids[0] == &a); ask("[2]"); CHECK(jk[0] == &j && kids[0] != &a);
    people[1].model = 0x3F959856; played = 0; ask("[1]"); CHECK(kids[0] != &a && jk[0] == &j); played = 0xD058819F; people.erase(5); partner_id = 0;
    // 7: who is the clerk
    people.erase(7);
    people[2] = {0xC1, 1851, 690, 4.6f, 1.4f, false, false, true};  // a shopper walking past
    people[3] = {0xC2, 1850, 690.5f, 4.6f, 0, true, true, true};    // dead
    people[4] = {0xC3, 1850, 690.5f, 4.6f, 0, true, false, false};  // an animal
    people[6] = {0x56DEADC4, 1850, 700, 4.6f, 0, true, false, true};      // staff, far away
    ticks(510); CHECK(state("clerk") == "");
    // customers and other shops' staff who stand right there, for long: never the clerk. All seen as "clerks" by 0.7.1.
    people.erase(2); { uint64_t id = 30; for (uint32_t kind : {0xB567AAB7u, 0xB16A085Eu, 0x97F41210u, 0x4FA2199Eu, 0x052ADE88u, 0x07E2F9A3u, 0x04C8BF4Fu, 0x0E619966u}) people[id++] = {kind, 1850.5f, 690, 4.6f, 0, id % 2 == 0, false, true}; }
    for (int i = 0; i < 6; ++i) { ticks(510); CHECK(state("clerk") == ""); } CHECK(said("person B567AAB7 0.5 m away, works here: no"));
    people[8] = {0xEF28B002, 1852, 690, 4.6f, 0, false, false, true};  // the real one comes to the counter, further away than the customers
    ticks(510); CHECK(state("clerk") == ""); for (int i = 0; i < 4; ++i) ticks(510);
    CHECK(state("clerk").substr(0, 2) == "08" && said("person EF28B002 2.0 m away, works here: yes")); for (uint64_t id = 30; id < 38; ++id) people.erase(id);
    // every kind of staff, one at a time
    for (uint32_t kind : {0x95B81ACAu, 0xDD48829Du, 0x3777D901u, 0x56DEADC4u, 0x35C9757Bu, 0xD13FE2B0u, 0x1277EC66u, 0x9A2B3B85u, 0x76A829D0u, 0xB1D61380u, 0xA0FE9FC9u, 0x5FEA8E1Eu, 0xB13947AAu, 0x96546703u, 0xC1864120u, 0xDBE180FDu, 0xAF0D7473u, 0xEF28B002u}) { people[8].model = kind; ticks(210); CHECK(state("clerk").substr(0, 2) == "08"); }
    // 7b: somebody who stood there while the player walked up is the clerk at once; one who just stopped, or walks, is not
    people[8].x = 1856; ticks(510); CHECK(state("clerk") == ""); for (int i = 0; i < 6; ++i) ticks(210); // six metres away: watched, no prompt
    { auto& me = people[1]; const float was = me.x; me.x = was + 4; ticks(210); CHECK(state("clerk").substr(0, 2) == "08"); me.x = was; }
    people[9] = {0x1277EC66, 1851, 690, 4.6f, 1.4f, false, false, true}; ticks(210); CHECK(state("clerk") == ""); people[9].speed = 0; ticks(210); CHECK(state("clerk") == "");
    for (int i = 0; i < 4; ++i) { people[9].x += i % 2 ? 0.8f : -0.8f; ticks(400); } CHECK(state("clerk") == ""); // keeps moving about
    people.erase(9); people[8].x = 1852; ticks(210); CHECK(state("clerk") == ""); for (int i = 0; i < 6; ++i) ticks(210); CHECK(state("clerk").substr(0, 2) == "08");
    // 8: a shop with nothing for her: his line alone, greyed out (not here)
    call(UNGROUP, {g1}); ticks(510); CHECK(one(2, JASONS, false));
    // 9: the kind of store: clothing and shoes only, by what the game itself reports
    auto open_here = [] { ask("[2]"); return results.back() == "\"opening\"" || results.back() == "\"opening one section\""; };
    for (uint32_t t : {0xC2286F01u, 0xB68E74BDu, 0x2D628655u, 0x5FEF989Bu, 0xDD94C23Eu, 0x12345678u}) { call(VISIT, {t, 0, 0}); ticks(510); CHECK(one(2, JASONS, false) && open_here()); }
    for (uint32_t t : {0x6DDC7642u, 0x3F50F40Fu}) { call(VISIT, {t, 0, 0}); ticks(510); CHECK(state("clerk") == "" && !open_here() && results.back() == "\"not here\""); }
    CHECK(said("store type 6DDC7642 (souvenir), no clerk here"));
    for (auto& [id, q] : people) q.y += 40; const uint64_t g4 = rack(1850.2f, 730.1f, 4.6f, JASON, RULESJ, 0x1E2BAB94, {6}); ticks(510); for (int i = 0; i < 6; ++i) ticks(210); CHECK(one(2, "JASON'S CLOTHING", false)); // the store next door
    call(UNGROUP, {g4}); for (auto& [id, q] : people) q.y -= 40; call(VISIT, {0xC2286F01u, 0, 0});
    { ticks(510); const auto n = state("racks"); const uint64_t g5 = rack(1850, 690, 4.6f, 0x77777777, RULES, 0x28ABCF3B, {2}); ticks(510); CHECK(state("racks") == "1" && n == "1"); // racks of other goods do not count
      played = 0; const uint32_t was = people[1].model; people[1].model = 0x9999; call(UNGROUP, {g2}); ticks(510); CHECK(state("racks") == "0" && state("clerk") == ""); ask("[1]"); CHECK(results.back() == "\"no rack\"");
      played = 0xD058819F; people[1].model = was; call(UNGROUP, {g5}); }
    // 9b: leaving the shop
    call(UNGROUP, {g2}); ticks(510); CHECK(state("racks") == "0" && state("clerk") == ""); ask("[1]"); CHECK(results.back() == "\"no rack\"" && kids[0] == &a && jk[0] == &j);
    // 10: bad pointers, the engine's own name requests, and many racks
    uint64_t o{}; reinterpret_cast<Make*>(hooks[MAKE])(&o, 0xAF7C55A7, reinterpret_cast<const float*>(0x7FFF00000000ull), nullptr, 0, 0, 0, 0, 0, 0);
    { Ctx q{nullptr, nullptr, -1, 0}; hook(LABEL)(&q); hook(UNGROUP)(&q); }
    rack(1850, 690, 4.6f, JASON, RULESJ, 0x3AAA6AC8, {7}, reinterpret_cast<const char*>(0x7FFF00000000ull)); { static const std::string big(4000, 'x'); rack(1850, 690, 4.6f, JASON, RULESJ, 0x1E2BAB94, {6}, big.c_str()); }
    ticks(510); CHECK(one(2, "JASON'S CLOTHING", false)); // unreadable or endless text: plain words
    for (int i = 0; i < 1000; ++i) rack(float(i), 1, 2, LUCIA, RULES, 0x28ABCF3B, {1, 2});
    ticks(510);
    { std::FILE* f = nullptr; std::string all; char row[200]; if (!fopen_s(&f, file.c_str(), "rb") && f) { while (std::fgets(row, sizeof(row), f)) all += row; std::fclose(f); }
      const char* want = "9D28EA9C 99FE0B46 FAF3C3BD 1853.0 693.0\n"; CHECK(all.find(want) != std::string::npos && all.find(want) == all.rfind(want) && all.find("39C5D33F 1BD6BD4D BC41C7C2 1851.0 690.0\n") != std::string::npos && all.find("11111111") == std::string::npos); } // kept for the next visit, once each
    // 10b: a store never visited before: the clerk sells from racks the player has not been near, from the store's own file
    { for (int i = 0; i < 40; ++i) ticks(1); played = 0xD058819F; people.clear(); people[1] = {0x3F959856, 5000, 5000, 4.6f, 0, true, false, true};
      static FakeFile other, mine, plain; static uint8_t* list[3]; static uint64_t manager[3]{};
      other.add(0x28ABCF3B, 4000, 5000, 4); mine.add(0x28ABCF3B, 5000, 5001, 4.6f); mine.add(0xFAF3C3BD, 5012, 5009, 4.6f); mine.add(0x958ED071, 5011, 5009, 4.6f, 0x294A7B74); mine.add(0x1E2BAB94, 5001, 5001, 4.6f, 0x294A7B74); mine.add(0x11111111, 5002, 5001, 4.6f, 0xB7272037);
      plain.values.push_back({0x40B9A168, 5, 0, 2, 1, 0}); plain.items.push_back({0xD3B360C4, 2, 0xFFFF, 0xFFFF, 0xFFFF, 0, 1, 0});
      list[0] = plain.finish(0x501); list[1] = other.finish(0x502); list[2] = mine.finish(0x503, false);
      manager[1] = reinterpret_cast<uint64_t>(list); manager[2] = 3; const uint64_t gl = rack(5000, 5001, 4.6f, LUCIA, RULES, 0x28ABCF3B, {1, 2}), gj = rack(5001, 5001, 4.6f, JASON, RULESJ, 0x1E2BAB94, {6});
      call(DATAGET, {0x503, 0x15906666, 0, 3}); ask("[1]"); CHECK(results.back() == "\"opening one section\"" && said("no rack list found for this store")); // no list of files in the game yet: as before
      uint64_t* pm = manager; std::memcpy(image + 0x0AAD45A0, &pm, 8);
      call(DATAGET, {0x501, 0x15906666, 0, 3}); call(DATAGET, {0x502, 0x15906666, 0, 3}); call(DATAGET, {0x503, 0x15906666, 0, 3}); // the last one is still loading
      ask("[1]"); CHECK(results.back() == "\"opening one section\"" && kids[0] == &a);                                          // the other store's file is not used
      mine.file[0x2D] = 1; call(DATAUNLOAD, {0x503}); ask("[1]");
      CHECK(results.back() == "\"opening\"" && kids[0] != &a && kids[0]->ne == 2 && kids[0]->ents[0].item == 2 && kids[0]->ents[1].item == 3 && said("has 5 racks, 2 for the other character only; 3 sections for this one") && said("known only from the store's own list"));
      CHECK(call(SOURCE, {4, LUCIA, RULES, 0x28ABCF3B, 0}) == 0); // a rack for Jason only is not hers
      { SetEnvironmentVariableA("EXTENDEDSHOPS_API", "1F00"); names[0xFAF3C3BD] = "Jewelry"; people[8] = {0xEF28B002, 5001, 5000, 4.6f, 0, false, false, true}; ask("[1]"); for (int i = 0; i < 8; ++i) ticks(210);
        CHECK(shown().size() == 2 && shown()[0].text == "T-SHIRTS 1/2" && shown()[1].who == 3); press("[1]"); CHECK(shown()[0].text == "JEWELRY 2/2"); // a rack never seen is offered, not Jason's, and not one that sells nothing
        ask("[1]"); CHECK(kids[0] != &a && kids[0]->ents == eb); people.erase(8); names.erase(0xFAF3C3BD);
        SetEnvironmentVariableA("EXTENDEDSHOPS_API", nullptr); ask("[1]"); CHECK(kids[0]->nk == 0 && kids[0]->ne == 2); }
      ticks(510); ticks(510); CHECK(said("read a store's rack list: 00000503, 00000077, 5 racks, the first at 5000.0 5001.0 4.6"));
      static FakeFile bad; bad.add(0x28ABCF3B, 1, 1, 1); list[0] = bad.finish(0x504); const uint32_t huge = 60000; std::memcpy(bad.data + 0x44, &huge, 4); const uint64_t junk = 0x7FFF00000000; std::memcpy(bad.data + 0x48, &junk, 8);
      call(DATAGET, {0x504, 1, 0, 1}); call(DATACLOSE, {0x999}); { Ctx q{nullptr, nullptr, -1, 0}; hook(DATAGET)(&q); hook(DATACLOSE)(&q); hook(DATAUNLOAD)(&q); }
      std::memcpy(image + 0x0AAD45A0, &junk, 8); call(DATAGET, {0x505, 1, 0, 1}); ask("[1]"); CHECK(results.back() == "\"opening\"" && kids[0]->ne == 2); // broken data changes nothing
      { uint64_t args[4]{0x503, 1, 0, 1}, r[4]{}; Ctx q{args, r, 4, 0}; auto* f = hook(DATAGET); const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 1000000; ++i) f(&q);
        const auto ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 1e6; std::printf("reading a data value costs %.1f ns more\n", ns); CHECK(ns < 200); }
      call(UNGROUP, {gl}); call(UNGROUP, {gj}); rack(5000, 5001, 4.6f, LUCIA, RULES, 0x28ABCF3B, {1, 2}); }
    // 11: cost of listening while no rack is being set up and no menu is open
    ask("[1]"); stop(&h); CHECK(kids[0] == &a && jk[0] == &j);
    { uint64_t args[5]{1, LUCIA, RULES, 5, 0}, r[4]{}; Ctx q{args, r, 5, 0}; auto* f = hook(LABEL); const auto t0 = std::chrono::steady_clock::now(); for (int i = 0; i < 1000000; ++i) f(&q);
      const auto ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - t0).count() / 1e6; std::printf("listening costs %.1f ns a call\n", ns); CHECK(ns < 50); }
    CHECK(asked_placed == 0);
    std::printf(fails ? "%d plugin checks failed\n" : "all plugin checks passed\n", fails); return fails != 0;
}
