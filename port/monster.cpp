#include "monster.h"

namespace lofport {
namespace {

// The engine's flat cell deltas for directions 0..3 = N,E,S,W on the 36-wide
// grid (see the movement routine's `sub [bp-0x14],0x24` etc.).
constexpr int kDelta[4] = {-kDungeonW, 1, kDungeonW, -1};

}  // namespace

bool monster_can_spawn(const Dungeon& d, int x, int y) {
    // Placement tests the wall-plane tile only (`es:[bx+0x46d8] == 0`).
    return d.tile(x, y) == 0;
}

bool monster_can_enter(const Dungeon& d, int x, int y) {
    const uint8_t t = d.tile(x, y);
    if (dungeon_is_solid_tile(t)) return false;  // walls block the move
    if (t == 7 || t == 8) return false;          // door codes 7/8 block figures
    return true;
}

void spawn_monsters(const Dungeon& d, CombatRng& rng, int count,
                    std::vector<Monster>& out) {
    out.clear();
    const int cells = kDungeonW * kDungeonH;
    for (int i = 0; i < count; ++i) {
        // rand_range(1296) retry-until-open (0x320C5..0x320E4).  The retry bound
        // is a safety net; every shipped map has plenty of tile-0 cells.
        for (int tries = 0; tries < 1000000; ++tries) {
            const int cell = rng.below(cells);
            const int x = cell % kDungeonW;
            const int y = cell / kDungeonW;
            if (monster_can_spawn(d, x, y)) {
                Monster m;
                m.x = x;
                m.y = y;
                m.type = i;
                out.push_back(m);
                break;
            }
        }
    }
}

bool move_monster(const Dungeon& d, CombatRng& rng, Monster& m) {
    const int cells = kDungeonW * kDungeonH;
    const int cell = m.y * kDungeonW + m.x;
    // Up to 250 random directions; give up (stay put) if none is enterable.
    for (int tries = 0; tries < 250; ++tries) {
        const int dir = rng.below(4);
        const int nc = cell + kDelta[dir];
        if (nc < 0 || nc >= cells) continue;  // off-map: try again
        const int nx = nc % kDungeonW;
        const int ny = nc / kDungeonW;
        if (monster_can_enter(d, nx, ny)) {
            m.x = nx;
            m.y = ny;
            return true;
        }
    }
    return false;
}

}  // namespace lofport
