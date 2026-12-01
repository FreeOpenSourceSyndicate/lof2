// Tests for the wandering-monster model (port/monster.{h,cpp}).
//
// Synthetic map + (optionally) a real DNGS level.  Pins the decoded rules:
//  * spawn places only on tile 0 (open) cells;
//  * a figure never moves onto a wall (solid tile) or a door (tile 7/8);
//  * a fully-enclosed figure cannot move (stays put);
//  * placement/movement are deterministic for a given RNG seed.
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

#include "monster.h"

using namespace lofport;

static int g_fail = 0;
static void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++g_fail;
    }
}

static Dungeon make_map() {
    Dungeon d;
    d.tiles.assign((size_t)kDungeonW * kDungeonH, 0);
    d.objects.assign((size_t)kDungeonW * kDungeonH, 0);
    // Border walls (tile 6, solid).
    for (int x = 0; x < kDungeonW; ++x) {
        d.tiles[0 * kDungeonW + x] = 6;
        d.tiles[(kDungeonH - 1) * kDungeonW + x] = 6;
    }
    for (int y = 0; y < kDungeonH; ++y) {
        d.tiles[y * kDungeonW + 0] = 6;
        d.tiles[y * kDungeonW + (kDungeonW - 1)] = 6;
    }
    // A door (tile 7) and a solid block (tile 6).
    d.tiles[5 * kDungeonW + 5] = 7;
    for (int y = 10; y < 14; ++y)
        for (int x = 10; x < 14; ++x) d.tiles[y * kDungeonW + x] = 6;
    // A fully-enclosed cell at (20,20): neighbours all walls.
    for (int y = 19; y <= 21; ++y)
        for (int x = 19; x <= 21; ++x) d.tiles[y * kDungeonW + x] = 6;
    d.tiles[20 * kDungeonW + 20] = 0;
    return d;
}

static void test_spawn() {
    Dungeon d = make_map();
    CombatRng rng;
    rng.seed = 0x1234;
    std::vector<Monster> ms;
    spawn_monsters(d, rng, 60, ms);
    check((int)ms.size() == 60, "spawn produced the requested count");
    bool all_open = true;
    for (auto& m : ms)
        if (d.tile(m.x, m.y) != 0) all_open = false;
    check(all_open, "every spawned figure is on a tile-0 (open) cell");

    // Determinism: same seed -> identical placement.
    CombatRng rng2;
    rng2.seed = 0x1234;
    std::vector<Monster> ms2;
    spawn_monsters(d, rng2, 60, ms2);
    bool same = ms.size() == ms2.size();
    for (size_t i = 0; same && i < ms.size(); ++i)
        same = (ms[i].x == ms2[i].x && ms[i].y == ms2[i].y);
    check(same, "spawn is deterministic for a fixed seed");
}

static void test_move() {
    Dungeon d = make_map();
    // Wander an open figure many times; it must never enter a wall or a door.
    CombatRng rng;
    rng.seed = 0x99;
    Monster a;
    a.x = 18;
    a.y = 18;
    bool ok = true;
    int moved = 0;
    for (int i = 0; i < 2000; ++i) {
        Monster before = a;
        if (move_monster(d, rng, a)) {
            ++moved;
            if (a.x != before.x || a.y != before.y) { /* moved */ }
        }
        uint8_t t = d.tile(a.x, a.y);
        if (t == 6 || t == 7 || t == 8) ok = false;
    }
    check(ok, "a wandering figure never stands on a wall or a door");
    check(moved > 0, "an open figure moves at least once");

    // A figure in a fully-enclosed cell cannot move and stays put.
    Monster c;
    c.x = 20;
    c.y = 20;
    bool stayed = true;
    for (int i = 0; i < 50; ++i) {
        if (move_monster(d, rng, c)) stayed = false;
        if (c.x != 20 || c.y != 20) stayed = false;
    }
    check(stayed, "an enclosed figure cannot move");
}

static void test_real_level(const char* dnGS_dir) {
    std::string path = std::string(dnGS_dir) + "/DNG10";
    Dungeon d;
    std::string err;
    if (!load_dungeon(path, d, &err)) {
        std::printf("SKIP real-level check (%s)\n", err.c_str());
        return;
    }
    CombatRng rng;
    rng.seed = 0x2020;
    std::vector<Monster> ms;
    spawn_monsters(d, rng, 25, ms);
    check((int)ms.size() == 25, "real level: spawned 25 figures");
    bool all_open = true;
    for (auto& m : ms)
        if (d.tile(m.x, m.y) != 0) all_open = false;
    check(all_open, "real level: all figures on tile-0 cells");
}

int main(int argc, char** argv) {
    test_spawn();
    test_move();
    if (argc > 1) test_real_level(argv[1]);
    if (g_fail) {
        std::printf("monster_test: %d failure(s)\n", g_fail);
        return 1;
    }
    std::printf("monster_test: OK\n");
    return 0;
}
