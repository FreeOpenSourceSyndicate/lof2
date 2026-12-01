// Wandering monsters on a dungeon map — the derived placement / movement model.
//
// Transcribed from the shipped LOF.EXE.  The engine keeps one 0x11a-byte spawn
// record per figure at 0x5C92:0x42CC (count es:[0x40da]); each record's active
// flag is +0x52 and its cell is +0xf8 (copied from +0x4a).  Placement (map
// load, routine 0x319FE / 0x320C5): pick `rand_range(1296)` and RETRY while the
// cell's tile (`es:[bx+0x46d8]`, the wall plane) is not 0 (open); store the
// first open cell.  The per-cell monster map is es:[0x468E:0x5615] (1 = a figure
// there).  Fixed-encounter cells (object code 3, cs 0x2F05) always carry one.
//
// Movement runs inside the party's per-step handler (0x3B3F4 == 0x3a8d:0xb24):
// after party processing (0x3a9d0) it calls the monster turn (0x313f:0xf3c) which
// moves every figure one cell.  The move (routine ~0x33000, store +0xf8 at
// 0x33195): pick `rand_range(4)` = 0..3 (N/E/S/W = flat delta -36/+1/+36/-1),
// reject the target if it is not reachable or is a door (tile 7/8), retry up to
// 250 random directions, then store the new cell.  So figures wander randomly,
// blocked by walls and closed doors, one cell per party step.
#ifndef LOF_PORT_MONSTER_H
#define LOF_PORT_MONSTER_H

#include <cstdint>
#include <vector>

#include "dungeon.h"
#include "combat.h"  // CombatRng (the MS-C LCG, the same generator the engine uses)

namespace lofport {

// One wandering figure.  `type` is a free slot for the caller (the spawn
// record index); the engine only stores the cell (+0xf8) here.
struct Monster {
    int x = 0;
    int y = 0;
    int type = 0;
};

// The engine spawns only on tile 0 (the open/void floor code): placement retries
// while `tile != 0` (0x320DC `cmp es:[bx+0x46d8],0`).
bool monster_can_spawn(const Dungeon& d, int x, int y);

// The engine moves into a cell only if it is walkable and not a door.  The move
// rejects tiles the map marks solid and the door codes 7/8 (0x33121/0x33123);
// the owner confirms figures cannot pass doors.
bool monster_can_enter(const Dungeon& d, int x, int y);

// Place `count` figures on uniformly-random open cells (rand_range(1296),
// retried until the cell spawns).  Deterministic for a given RNG state.
void spawn_monsters(const Dungeon& d, CombatRng& rng, int count,
                    std::vector<Monster>& out);

// Move one figure one cell: random direction, retried (<=250) until an
// enterable neighbour is found; leaves it in place if none.  Returns true on a
// move.  Mirrors the engine's per-turn wander.
bool move_monster(const Dungeon& d, CombatRng& rng, Monster& m);

}  // namespace lofport

#endif  // LOF_PORT_MONSTER_H
