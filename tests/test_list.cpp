#include "../src/shop_list.hpp"
#include "../src/store_file.hpp"
#include <cstdio>
#include <set>
using namespace clerk;
static int fails = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL line %d: %s\n", __LINE__, #c); ++fails; } } while (0)
struct Entry { uint32_t item, tag; uint64_t z[2]; };
static_assert(sizeof(Entry) == entry_size);
struct Node { uint32_t key, label, flags, x; uint64_t b; Node** kids; uint16_t nk, ck; uint32_t p; Entry* ents; uint16_t ne, ce; uint32_t p2; };
static_assert(sizeof(Node) == node_size);
struct Rec { uint32_t set, p; Node** roots; uint16_t n, c; uint32_t p2; void* e; uint16_t ne, ce; uint32_t p3; };
static_assert(sizeof(Rec) == record_stride);
struct Db { uint64_t a, b; Rec* recs; uint16_t n, c; uint32_t p; };
static Node leaf(uint32_t k, Entry* e, uint16_t n) { Node v{}; v.key = k; v.label = k + 1; v.flags = 2; v.ents = e; v.ne = v.ce = n; return v; }
static Node branch(uint32_t k, Node** kids, uint16_t n) { Node v{}; v.key = k; v.flags = 9; v.b = 1; v.kids = kids; v.nk = v.ck = n; return v; }
static bool sold(void* user, uint32_t item, uint32_t section) { return static_cast<std::set<uint64_t>*>(user)->count(uint64_t{section} << 32 | item) != 0; }
// how the game finds a section by key: first match, depth first
static Node* lookup(Node* n, uint32_t key) { if (n->key == key) return n; for (int i = 0; i < n->nk; ++i) if (Node* h = lookup(n->kids[i], key)) return h; return nullptr; }
int main()
{
    static Entry ea[2]{{100}, {101, 0xD3B360C4, {5, 77}}}, eb[4]{{202}, {201}, {200}, {202}}, ec[1]{{300}}, ed[1]{{400}}, ew[1]{{900}};
    Node a = leaf(10, ea, 2), b = leaf(20, eb, 4), c = leaf(30, ec, 1), e = leaf(50, ed, 1), empty = leaf(60, nullptr, 0), dup = leaf(10, ea, 2);
    Node* pk[] = {&b, &c, &dup}; Node par = branch(40, pk, 3);
    Node* rk[] = {&a, &par, &e, &empty}; Node root = branch(0x44C6B5A1, rk, 4);
    Node wl = leaf(20, ew, 1); Node* wk[] = {&wl}; Node ward = branch(wardrobe_root, wk, 1);
    Node other = leaf(20, eb, 4); Node* ok[] = {&other}; Node oroot = branch(0x44C6B5A1, ok, 1);
    Node *l1[] = {&ward, &root}, *l2[] = {&oroot};
    Rec recs[2]{}; recs[0].set = 7; recs[0].roots = l1; recs[0].n = 2; recs[1].set = 8; recs[1].roots = l2; recs[1].n = 1;
    Db db{}; db.recs = recs; db.n = 2; auto* d = reinterpret_cast<uint8_t*>(&db);
    std::set<uint64_t> shop{uint64_t{10} << 32 | 101, uint64_t{20} << 32 | 202, uint64_t{20} << 32 | 200, uint64_t{30} << 32 | 300}; // section 50 sells nothing here
    const Node b0 = b, par0 = par, root0 = root;
    auto same = [](const Node& p, const Node& q) { return std::memcmp(&p, &q, sizeof(Node)) == 0; };
    static ShopList t;
    for (int round = 0; round < 3; ++round) {
        auto r = t.open(d, 7, 20, sold, &shop); // a section two levels down
        CHECK(r.result == SwapResult::ok && r.items == 4 && r.own == 2 && r.sections == 3 && r.leaves == 6 && t.active());
        Node* f = pk[0];
        CHECK(f != &b && f->key == 20 && f->label == 21 && f->flags == 2 && f->b == 0); // still a plain list like the rack's own
        CHECK(f->kids == nullptr && f->nk == 0 && f->ents != eb && f->ne == 4 && f->ce == 4);
        CHECK(f->ents[0].item == 202 && f->ents[1].item == 200 && f->ents[2].item == 101 && f->ents[3].item == 300); // own first, unsold and doubles left out
        CHECK(std::memcmp(&f->ents[2], &ea[1], sizeof(Entry)) == 0 && f->ents[2].tag == 0xD3B360C4 && f->ents[2].z[1] == 77); // whole entries
        CHECK(t.lists(7, 20, 101) && t.lists(7, 20, 300) && !t.lists(7, 20, 100) && !t.lists(7, 20, 400) && !t.lists(8, 20, 101) && !t.lists(7, 30, 300));
        CHECK(lookup(&root, 20)->ents == f->ents && lookup(&root, 30) == &c && lookup(&root, 10) == &a);
        CHECK(wk[0] == &wl && ok[0] == &other);                                // wardrobe and the other character untouched
        CHECK(same(b, b0) && same(par, par0) && same(root, root0));
        CHECK(t.open(d, 7, 10, sold, &shop).result != SwapResult::ok);         // no second swap on top
        CHECK(t.close(d) && !t.active() && pk[0] == &b && !t.close(d) && !t.lists(7, 20, 101));
    }
    CHECK(t.open(d, 7, 99, sold, &shop).result == SwapResult::no_section);
    CHECK(t.open(d, 9, 20, sold, &shop).result == SwapResult::no_menu);
    CHECK(t.open(d, 7, 40, sold, &shop).result == SwapResult::has_tabs);
    CHECK(t.open(d, 8, 20, sold, &shop).result == SwapResult::nothing_else);
    CHECK(t.open(nullptr, 7, 20, sold, &shop).result == SwapResult::no_database && t.open(d, 7, 0, sold, &shop).result == SwapResult::no_database);
    CHECK(!t.active() && pk[0] == &b);
    t.open(d, 7, 20, sold, &shop); pk[0] = &c; CHECK(!t.close(d) && pk[0] == &c && !t.active()); pk[0] = &b; // the game replaced it meanwhile
    t.open(d, 7, 20, sold, &shop); { Node* f = pk[0]; Db db2 = db; db2.n = 1; // the database was reloaded
    CHECK(!t.close(reinterpret_cast<uint8_t*>(&db2)) && pk[0] == f && !t.active()); pk[0] = &b; }
    { // more than fits: cut off, never past the end
        static Entry many[14000], more[14000]; for (uint32_t i = 0; i < 14000; ++i) { many[i].item = 90000 - i; more[i].item = 1 + i; }
        c.ents = many; c.ne = 14000; e.ents = more; e.ne = 14000;
        auto r = t.open(d, 7, 20, [](void*, uint32_t, uint32_t) { return true; }, nullptr);
        CHECK(r.result == SwapResult::ok && r.cut == 2 && r.own == 3 && r.items <= few_items && r.items >= few_items - 1 && pk[0]->ne == r.items);
        CHECK(t.lists(7, 20, 90000) && t.lists(7, 20, 1) && !t.lists(7, 20, 4000) && !t.lists(7, 20, 91) && !t.lists(7, 20, 90000 - 91)); // both big ones, not one of them only
        for (uint16_t i = 0; i < pk[0]->ne; ++i) CHECK(pk[0]->ents[i].item != 0 && t.lists(7, 20, pk[0]->ents[i].item)); // shown is what the shop agrees to sell
        CHECK(pk[0]->ents[0].item == 202 && t.lists(7, 20, 100) && t.lists(7, 20, 101)); t.close(d); // small sections stay whole, the nearest first
        for (uint16_t n : {uint16_t{72}, uint16_t{73}}) { // 5 small ones + twice n: as many as are left alone, then one too many
            c.ne = e.ne = n; r = t.open(d, 7, 20, [](void*, uint32_t, uint32_t) { return true; }, nullptr);
            CHECK(r.result == SwapResult::ok && (n == 72 ? r.items == 149 && r.cut == 0 : r.items <= few_items && r.cut == 2)); t.close(d); } // the first ones of both, not only of the nearest
    }
    { // one section at a time: the rack shows another one, whole
        static Entry all[14000]; for (uint32_t i = 0; i < 14000; ++i) all[i].item = 5000 + i;
        c.ents = all; c.ne = 14000; c.label = 77; const Node ka = a, kb = b, kc = c, kp = par;
        const auto racks = [](void*, uint32_t item, uint32_t k) { return item != 0 && (k == 10 || k == 20 || k == 30); };
        ShopList::Sections out{}; CHECK(t.sections(d, 7, 20, racks, nullptr, out) == 3 && out[0] == 10 && out[1] == 20 && out[2] == 30 && !t.active()); // in the game's order, once each, 50 and 60 sell nothing
        CHECK(t.sections(d, 7, 999, racks, nullptr, out) == 0 && t.sections(nullptr, 7, 20, racks, nullptr, out) == 0 && t.sections(d, 9, 20, racks, nullptr, out) == 0);
        CHECK(t.count(d, 7, 20, 30) == 14000 && t.count(d, 7, 20, 60) == 0 && t.count(d, 7, 20, 999) == 0 && t.count(d, 7, 999, 20) == 0 && t.count(nullptr, 7, 20, 30) == 0);
        for (int round = 0; round < 3; ++round) {
            CHECK(t.open_as(d, 7, 20, 30).result == SwapResult::ok && t.active()); Node* f = pk[0];
            CHECK(f != &b && f->key == 20 && f->label == 77 && f->ents == all && f->ne == 14000 && f->nk == 0 && pk[1] == &c); // under the rack's own key
            CHECK(t.real_section(7, 20) == 30 && t.real_section(8, 20) == 20 && t.real_section(7, 10) == 10 && t.real_section(7, 30) == 30 && !t.lists(7, 20, 5000));
            CHECK(t.open_as(d, 7, 20, 10).result != SwapResult::ok && t.sections(d, 7, 20, racks, nullptr, out) == 0); // no second one on top
            CHECK(t.close(d) && pk[0] == &b && t.real_section(7, 20) == 20 && !t.active() && !t.close(d));
        }
        CHECK(t.open_as(d, 7, 20, 20).result == SwapResult::nothing_else && t.open_as(d, 7, 20, 40).result == SwapResult::nothing_else && t.open_as(d, 7, 20, 999).result == SwapResult::nothing_else && t.open_as(d, 7, 999, 20).result == SwapResult::no_section);
        CHECK(!t.active() && pk[0] == &b && same(ka, a) && same(kb, b) && same(kc, c) && same(kp, par)); // the game's own are never written to
        t.open_as(d, 7, 20, 30); pk[0] = &c; CHECK(!t.close(d) && pk[0] == &c && t.real_section(7, 20) == 20); pk[0] = &b; // the game replaced it meanwhile
        static std::vector<Node> lots; static std::vector<Node*> lk; static Entry sh[1]{{1}}; lots.reserve(300); for (uint32_t i = 0; i < 300; ++i) { lots.push_back(leaf(1000 + i, sh, 1)); lk.push_back(&lots[i]); }
        Node big = branch(0x44C6B5A1, lk.data(), 300); Node* bl[] = {&big}; Rec gr{}; gr.set = 7; gr.roots = bl; gr.n = 1; Db gd{}; gd.recs = &gr; gd.n = 1;
        CHECK(t.sections(reinterpret_cast<uint8_t*>(&gd), 7, 1005, [](void*, uint32_t, uint32_t) { return true; }, nullptr, out) == max_sections && out[127] == 1127); // never past the end
    }
    { // section keys and their codes, as found in a real store's file
        const uint32_t real[][2]{{0x094587F2, 0xF8A062F6}, {0xF9E28A3D, 0x0C25FAFE}, {0x66547044, 0x4FAD48D0}, {0xB305720F, 0x3F14BFA3}, {0x90A649B8, 0x1BC8FE8B}, {0x10F17E2E, 0x2CDBD64E},
                                 {0xF1261BDC, 0x160EAD75}, {0xDF8CC082, 0x007F8F96}, {0x22461C43, 0x841F09DA}, {0x864E09AF, 0x5FBF8D8E}, {0x48C6D7C5, 0x57BFCCCA}, {0x0CBF2FF6, 0x38212201}};
        for (const auto& r : real) CHECK(section_code(r[0]) == r[1]);
        // which file is this store's
        const auto file = [](uint32_t id, std::vector<RackPoint> r) { StoreFile f; f.id = id; for (auto& p : r) p.code = section_code(p.code); f.racks = std::move(r); return f; };
        std::vector<StoreFile> files{file(1, {{10, 0, 100, 100, 1, true}, {11, 0, 105, 100, 1, true}}), file(2, {{10, 0, 130, 100, 1, true}, {12, for_women, 131, 100, 1, true}}),
                                     file(3, {{20, 0, 1, 1, 1, true}, {21, 0, 2, 1, 1, true}, {22, 0, 0, 0, 0, false}})};
        CHECK(find_store(files, {10, 130.5f, 100}, {})->id == 2 && find_store(files, {10, 100, 100}, {})->id == 1); // next-door stores are told apart
        CHECK(!find_store(files, {11, 131, 100}, {}) && !find_store({}, {10, 1, 1}, {}));
        const std::vector<KnownRack> three{{20, 900, 900}, {21, 901, 900}, {22, 902, 900}}, two{three[0], three[1]};
        CHECK(find_store(files, three[0], three)->id == 3 && !find_store(files, two[0], two)); // other coordinates: by what is sold, only when sure
        files.push_back(files[2]); CHECK(!find_store(files, three[0], three));
    }
    std::printf(fails ? "%d checks failed\n" : "all checks passed\n", fails);
    return fails != 0;
}
