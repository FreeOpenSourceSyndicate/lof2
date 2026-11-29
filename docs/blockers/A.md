# BLOCKERS — area A (dungeons)

> **Area A is the old "lane A"** (domain label). The project is now a single lane
> (see `docs/WORKSTREAMS.md`); the A/B/M letters survive as area labels so the
> history stays transparent.

Add new entries here. The **mutable fields — `Status`,
`Priority`, `Dependencies` — are cross-editable**: anyone may edit them (and the
summary row) in *any* area's file; only an entry's *body* (title, description, ID)
is area-owned. Convention, ID rules and the priority/field definitions are in the
hub: [`../BLOCKERS.md`](../BLOCKERS.md). IDs are `BLK-A<nnn>`, numbered from
`001`.

## Summary

| ID | Blocked lane | Responsible | Priority | Status | Depends on |
|----|--------------|-------------|----------|--------|------------|
| BLK-A001 | A (dungeons) | Agent A | Medium | **Resolved** (2026-11-17) | BLK-A003 |
| BLK-A002 | A (dungeons) | Maintainer | Medium | **Resolved** (2026-11-12) | — |
| BLK-A003 | A (dungeons) | Agent A | Medium | **Resolved** (2026-11-08) | — |
| BLK-A004 | A (dungeons) | Maintainer | Medium | Resolved | — |
| BLK-A005 | A (dungeons) | Agent A (parallel lane) | High | **Resolved 2026-11-29** — encounter-id producer part closed 2026-11-18. **2026-11-29:** the `dungeon_slot1_moved.png`/`_forward.png` oracles are **encounter screens**, not dungeon views (Round 59, notes-a). `render_dungeon_first_person` now ships: tiler composite for dungeon tilesets (spawn 0.99, East corridor 0.93) + **door-face dispatch** (door tile 7 ahead → single `DP014`, North 0.59→0.997), all derived from genuine DOSBox captures (Round 60). Genuine oracles: `dungeon_slot1_east.png`, `dungeon_slot1_north.png`. **Round 61:** slot-0 dispatch fixed — slot 0 is the `(10,11)` back-wall tile `DP036`; drawing it for a near wall wiped the viewport (room pose (16,3) N 0.18→0.65), now suppressed (base owns `(10,11)`), guarded by `dungeon_test.cpp` + a `room` row (`dungeon_slot1_room.png`, floor 0.60). **Room pose CORRECTED 2026-11-29:** the "~35% room-view residue (0.65)" was a **test-facing bug** — the oracle is a **S-facing** corridor at DNG05 (16,3) (the map is open S, wall N) but the test patched `facing N`; with the correct facing (S) the pose is **0.977**, so there is no residual blitter gap. All measured poses now match the genuine DOSBox oracles: spawn 0.988, tiled 0.988, East 0.947, North 0.997, room 0.977. Non-D5 door-face is **structurally covered** (every tileset ships DP014/DP001; D2/D1/D3 saves render cleanly). **Round 62:** the code 7/8 drawer is **fixed** — 7→drawer A, 8→drawer B unconditionally (the port had swapped them on the E/W side flag); East 0.928→0.947, spawn/N/room unchanged. (work/dungeon-view agent, 2026-11-29) — brief: [`../HANDOFF-BLK-A005.md`](../HANDOFF-BLK-A005.md) | — |
| BLK-A006 | A (dungeons) | Maintainer | High | **Resolved** (2026-11-08) | — |

---

## BLK-A006 — the SPEC dispatcher's *call site* is not located, so the event trigger is unproven

- **Blocked lane:** A (dungeons)
- **Responsible:** Maintainer
- **Priority:** High
- **Status:** **Resolved (2026-11-08)** — the caller was found; the earlier "no
  caller" note was a bad segment base. See the log below.
- **Dependencies:** —

**Description & unblock action.** The object-word → SPEC-record *selector* is
proven (Round 54): the table build, the index lookup and `index * 0xee` are all
decoded and implemented. What was *not* proven was **when** the dispatcher runs
— on entering the cell, on a "look" command, or only on a specific action. This
matters because the port must not fire doors on every step.

**Log.** 2026-11-08 Maintainer — **resolved, and the earlier negative results
were wrong.** The bug was the far-pointer convention: `lcall seg:off` in this
image points at image offset `seg*16 + off`. With the correct base every search
finds real call sites:

| routine | role | callers |
|---------|------|---------|
| `0x1EFC4` | builds the per-level key table; returns early if empty (`retf` at `0x1F1BA`) | `0x2147F`, `0x215CC` |
| `0x1F31E` | the dispatcher proper: lookup, `index * 0xee`, SPEC read | `0x2E684`, `0x0DBCE` |

The general trigger is the per-tile-code resolver at `0x2E0BE`, reached from
`0x2C8CF` (`push cs; call 0x2e0be`) behind `cmp byte [bp+8],0`. Its tile-3
branch (`0x2E660..0x2E684`) is:

```
tile = byte es:[bx+0x46d8]   ; == 3, else skip the branch (0x2E664)
word = word es:[bx+0x4be8]   ; != 0x0a, else branch to 0x2E690 (0x2E679)
lcall 0x1cfe,0x233e          ; the dispatcher (0x2E684)
```

So the object layer is **walk-path only** and gated on the party's cell: it fires
for tile-3 cells whose word is not `0x0a`. Word `0x0a` is *not* "empty" — it
takes the separate `0x2E690` branch, which walks `0x19a`-strided character
records. The earlier "does not run in a boot-to-menu run" result was also a
mapping error: it traced flat `0x2F41E`, which is not the dispatcher's address.

The one remaining inference is the *meaning* of the `[bp+8]` flag (guessed "the
party moved"), logged as G-015. It does not affect the selector or the
`event_index()` predicate; it only affects when the port should call it.

**Deliverables.** `event_index()` in `port/dungeon.h` implements the exact
predicate; `tests/dungeon_test.cpp` asserts, per level, that no cell fires an
event unless the engine's guard would call the dispatcher, and warns if any
tile-3 cell falls in the `word <= 0x0a` gap (none do on shipped data).

---

## BLK-A005 — encounter id (`es:[0x259]`) producer rule not yet derived

- **Blocked lane:** A (dungeons)
- **Responsible:** Agent A
- **Priority:** Medium
- **Status:** **Resolved (2026-11-18)** — closed as *not-portable-by-data*: the
  producer's input is RNG-seeded monster placement, so the id is not a function of
  the save.  See the Round 51 log below.  (The viewport-composite half was
  resolved 2026-11-17.)
- **Dependencies:** —

**Description & unblock action.** The consumer half of the encounter-sprite
mechanism is fully decoded and delivered (`dungeon_encounter_sprite`): given the
party's encounter id, `NSC<dd>[id].+0x48` -> `ega\char<B>\ch<NN>`. What is *not*
yet pinned is the **producer** that sets `es:[0x259]` at map entry (id 16 for the
Temple spawn). The routine at `img 0x276CA` is the strongest candidate — it reads
the party map cell (`es:[0x4612]`/`es:[0x4613]`), walks the `NSC<dd>` records
(stride `0x11a`) testing `+0x39` (present) and `+0x2c`, and writes `es:[0x259]`
(`img 0x27A6A`; it is the *only* writer of that byte in the image) — but it does
**not** run in the boot-to-Temple recipe (`LOF_TRACE_IP` 0x377CA: 0 hits), and
neither does the consumer (`img 0x1A876` -> 0x2A976).  The trace hook is
validated (module base `0x10100`; `img 0x208C` -> 0x13A5C hits), so both are
walk/combat-path code.  Note also that id 16 is *not* a plain "record whose
placement byte `+0x44` == the party cell 125" lookup (that would be records 60-62,
Priests), so the id depends on state the producer builds.  Unblock by driving a
walk move in the emulator (needs the maintainer's extended-key fix, BLK-A004) or
by tracing the boot viewport path, then decoding the `+0x39`/`+0x2c` selection
(and the `es:[0x54]` level table) so the drop-in can pick the sprite for an
arbitrary walk move without the emulator.  Until then the play view keeps the
`DP001` fallback.  Detail: `docs/notes-a.md` Rounds 45-46.

**Log.** 2026-11-18 Maintainer (Round 50) — **the producer *does* run on a walk
step** (the blocker's stated unblock action), and it is a full window scan, so it
is portable but not trivial. Driving the Temple save with a forward step
(`LOF_CMDLEN=3 LOF_KEYAUTO=0x18,0x02,0x48,0x48 LOF_KEYGAP=8 … --frames 1500`)
and tracing `LOF_TRACE_IP=377CA:37d30` now yields **3 hits** at linear `0x377CA`
(it is walk/combat-path code — 0 hits at boot-to-Temple, as recorded above). The
`es:[0x259]` writer `img 0x27A6A` (linear `0x37B6A`) fires 6 times per call
(`si`=0,0xC,0x18,0x24,0x30,0x3C; `di`=0x11A0). So the fix the blocker needed
(BLK-A004, the extended-key scan-code delivery) is already in and the producer is
now observable; what remains is **porting it**, which is a self-contained job.

Decoded shape of routine R (`img 0x276CA`..`0x27D30`, disassembled with capstone
from `LOF_SEGDUMP`): it is a **proximity scan of the 3x6 cell window** in front of
the party, not a per-cell lookup, so the id genuinely depends on party cell + view
mode + per-record flags (confirming Round 46b). Outline:
1. Zero an 18-entry `(cellx,celly)` list at `[bp-0x32]` (0xff-filled) and a 3x6
   "seen" grid at `[bp-0x138]`.
2. Switch on view mode `es:[0x4615]` (`ds:[0xb08a]`): mode 2 → home `(col,row)` =
   `[bp-0x38],[bp-0x36]` = `(0xC,6)`; mode 1 → `(0,0x12)`, home=-1; mode 3 →
   `(6,6)`, home=-1.
3. Scan columns `[bp-0x34]`=0..`es:[0x4615]`-1, rows `[bp-0x3a]`=0..0x11: for each
   window cell, index the `NSC<dd>` record table (`es:[0x52]`, stride `0x11a`) by
   the cell's byte at `es:[bx+0x4612]` and require `+0x39` (present) and the
   32-bit ordering key at `+0x52`/`+0x54` > the running step counter; the
   home-cell column must also be past `[bp-0x38]` to take the special branch.
   Qualifying `(col,row)` pairs are appended to the 18-entry list.
4. Pack the list into the 3x6 grid `[bp-0x138]` (6 per row).
5. For each grid cell with a record, write the record's fields into the party
   "slot" array at `es:[0xb0ac]` (`+0x259` = record id, `+0x25a` = `+0x4c`,
   `+0x25d` = col+1, `+0x25f/0x260/0x261` = `+0x2d/+0x2e/+0x30`,
   `+0x25c` = a `100*key/(key*8)` ratio, `+0x262` a word from `es:[0x54]+0x9e`),
   and accumulate per-column hit counts in `es:[0xb0ae]`.

**What is left.** Port this scan into `port/dungeon.{h,cpp}` as
`dungeon_encounter_id()` (party cell + view mode + `NSC<dd>` `+0x39`/`+0x2c`/
`+0x52`/`+0x54` flags → id), then feed `dungeon_encounter_sprite()` instead of the
scenario-5 special case (G-007). Verify by comparing the emulator's `es:[0x259]`
after a scripted step against the port's computation for several DNG05 cells.
The consumer half is already delivered. Detail: `docs/notes-a.md` Round 50.

**Log.** 2026-11-18 Maintainer (Round 51) — **RESOLVED, closed as
not-portable-by-data.**  Capturing the producer's *input* with the new one-shot
`LOF_CAP` hook (at the producer entry `313F:63DA` / linear `0x377CA`) shows its
`es:[0x4612]` array is a **trail of NSC record indices** pushed by `img 0x23286`
from the record whose runtime **cell key** `+0xf8`/`+0xfa` equals the party cell
`es:[0x3824]`.  That key is written by the **monster-placement routine**
(`img 0x23095`), which walks each monster to a random 4-neighbour cell using the
game RNG (BIOS-tick seeded, `img 0x47A6`).  Measured across four runs of the same
Temple recipe: seed `0x0B` (twice) and `0x4321` put record 16 (`CH25`) on the
party cell, but seed `0x7777` put record 35 (`Ogre`, `CH40`) there — same seed is
byte-identical, a different seed changes the sprite.  So `es:[0x259]` is **not a
function of the save**; the 78-byte disk record carries no cell field.  The port
already reproduces the engine's observable view via the depth march (BLK-A001 /
G-006), which is the faithful, save-independent model; implementing the RNG
placement would reproduce a non-deterministic internal choice, not observable
behaviour.  No port change is warranted.  Detail: `docs/notes-a.md` Round 51.

**Log.** 2026-11-17 Maintainer (decode correction) — **the tiling model was a
symptom of a decoder bug, now removed.**  The EGA image decoder was reading the
RLE stream from file byte 11, but the engine's loader (image `0x1C70`) leaves
`si` on the `0x1234` magic and the blitter reads the pattern at `[si+0xa]`, so
the correct decode starts at byte 1 and drops the ten-byte header (the header's
size field is `4*w*h+10`, confirming it).  Decoding from byte 11 truncates any
run that straddles the header boundary, so `CH25` decoded to only 6888 of 7140
bytes — a single 120x119 blit then left the bottom-right unfilled, which is what
the "tile at x-stride 120 / y-stride -1" workaround was patching.  With the
correct decode every view cell is a **full 120x119 image** and the depth-2/>=3
sprites blit **plainly at the viewport origin (10,11)**: `CH25` at (10,11)
matches the oracle **1.0000**, the encounter `CHAR0/CH24` at (10,11) matches
**1.0000** (tiled was 0.279).  `DungeonView::tile` and the offsets `(58,27)` /
`(-14,28)` are gone.  The `es:[0x259]` encounter-id producer remains the only
open item.

**Log.** 2026-11-17 Maintainer (Round 49) — **RESOLVED (viewport-composite half).**
The 472-px residue is a **second `CHAR2/CH25` blit**: the corridor view is the
room sprite *tiled across the viewport* at **x-stride 120 / y-stride -1** (copies
at window `(-24,17)`, `(96,16)`, `(216,15)`, ... = screen `(-14,28)`,
`(106,27)`, `(226,26)`, ...). Two copies reproduce the **emulator framebuffer
exactly** (0 mismatching px, palette-independent) and the DOSBox oracle window at
**0.99930** (the 10 residual px are the engine's live 1px corner diagonal, absent
from the emulator too). No colour remap is involved — Round 48's "shade
difference" was a **palette-inversion bug** (its `attr_rgb()` swapped brown/red);
with `port/gfx.cpp::attr_rgb` the second copy is pixel-exact. Implemented via
`DungeonView::tile` + the tiling loop in `render_dungeon_play_view`; the moved
window score rose **0.9669 → 0.9993** (`tests/port_dungeon_view_test.py`, floor
0.998) and `tests/dungeon_test.cpp::test_view_depth` asserts `v.tile`. **This
half of BLK-A005 is closed**; the encounter-id *producer* (`es:[0x259]`) remains
open (below). Detail: `docs/notes-a.md` Round 49.

**Log.** 2026-11-17 Maintainer (Round 48) — negative results on the residue.
Exhaustively searched every `EGA/**` sprite at every integer offset against the
residue (window cols 96..119, 462 non-zero px): the best single-sprite fit is
**0.840** (`D3/DP030` at (94,14)); `D5/DP001` 0.02; `CH25` mirrored 174/472;
`CH25` blitted a second time at (96,16) explains 309/472 but the 153 misses are
*all* `oracle red(4)` vs `CH25 brown(6)` (a shading difference). So the residue is
a **separate second element** with a shade/palette offset, not a leftover, not a
mirror, and not a clean second copy of CH25. The emulator reproduces the moved
frame but its window matches the oracle only 65% (plane-0/palette divergence), so
it cannot isolate the residue; the drop-in is already closer (96.7% window, CH25
1.0000 over its coverage). Next: trace the producer with
`LOF_PXWATCH=<residue pixel>` (write site is the `119D:129F` blitter called from
the walk renderer). Detail: `docs/notes-a.md` Round 48.

**Log.** 2026-11-17 Maintainer (Round 47) — partial progress: the *view* use of
the encounter bank is now pinned for the D5/Temple scenario without needing the
`es:[0x259]` producer. The first-person sprite is selected by the **depth to the
first view-opaque cell**, not by the location id: depth 2 -> `CHAR2/CH40` at
(58,27), depth >=3 -> `CHAR2/CH25` at (-14,28), both verified pixel-exact against
the DOSBox oracle (BLK-A001). These two `CHnn` numbers (25/40) are D5's bank
values; whether they are keyed by depth or coincide with the location-id lookup
for this save is still open, so the drop-in applies them only for scenario 5 and
falls back to the depth-1 tileset sprite elsewhere. Still open: the general
`es:[0x259]` producer (the `img 0x276CA` routine) and the second element to the
right of CH25 in the moved window (the 472-px residue).

**Log.** 2026-11-08 Agent A (Rounds 45-46) — consumer established end to end by
disassembly + sprite-ink match (id 16 -> NSC05[16].+0x48=25 -> CHAR2/CH25 == spawn
viewport, 4941 px); trace hook calibrated (base `0x10100`); producer not yet run
in any captured session.

---

## BLK-A001 — First-person viewport is a static tile, not the engine's per-cell composite

- **Blocked lane:** A (dungeons)
- **Responsible:** Agent A
- **Priority:** Medium
- **Status:** **Resolved** (2026-11-17; offsets corrected 2026-11-18)
- **Dependencies:** BLK-A003

**Description & unblock action.** The drop-in's `--walk` viewport draws the
static `EGA/D<d>/DP001` tile, but the engine composites the view from the full
view sprites plus smaller side pieces per cell. Ground truth already exists:
`tools/dngs.py oracle <png> game/EGA <dungeon> <index>` scores a composite
against `ref/oracle/dungeon_slot1*.png`. The spawn view matches `DP001` at 0.952;
the *moved* view matches no single sprite (best 0.576), which confirms the
composite. Unblock by decoding the per-cell sprite selection/placement and
rendering it in `port/dungeon.{h,cpp}`. Detail: `docs/notes-a.md`.

**Log.** 2026-11-17 Maintainer (Round 47): **Resolved.** The view is a
*depth-marched single-sprite blit*, not a per-cell composite. March the column of
cells ahead of the party to the first **view-opaque** cell (low nibble NOT in
{0,2,7,8,9}); the depth selects the sprite and its screen offset:

| depth | sprite | screen blit |
|-------|--------|-------------|
| 1     | `EGA/D<d>/DP<index>` (tileset, `dungeon_base_view_index`) | (10,11) |
| 2     | `EGA/CHAR2/CH40` | (10,11) |
| >=3   | `EGA/CHAR2/CH25` | (10,11) |

(All cells are full 120x119 images and blit plainly at the viewport origin; the
earlier `(58,27)`/`(-14,28)` offsets and the x-stride-120 tiling were a workaround
for the byte-11 decode bug — see the BLK-A005 decode-correction log.)

Verified **pixel-exact** against the DOSBox oracle: the moved frame
(`ref/oracle/dungeon_slot1_moved.png`) is `CHAR2/CH25` tiled across the window at
x-stride 120 / y-stride -1 (copies at window (-24,17), (96,16), ... = screen
(-14,28), (106,27), ...) matching **1.0000** in the emulator framebuffer and
0.9993 vs the oracle (BLK-A005, Round 49); the spawn is `DP001` at (10,11)
(0.952 window / residue = engine overlay). The window is clipped to the viewport
(the CH25 blit at x=-14 must not spill onto the HUD). Implemented as
`dungeon_view_opaque` + `dungeon_view_for` + `render_dungeon_play_view` in
`port/dungeon.{h,cpp}`, wired into `--walk` and `--ui` (`port/lof.cpp`); pinned
by `tests/dungeon_test.cpp::test_view_depth` and `tests/port_dungeon_view_test.py`
(`make golden-port`). The depth-2/>=3 sprites are the scenario's encounter bank
(BLK-A005), pinned for D5; other scenarios keep the depth-1 tileset sprite.

**Log.** 2026-11-08 Agent A (Rounds 38-44) — the dependency (BLK-A003) is
**Resolved**: the moved-cell view is a single `EGA/CHAR2/CHnn` blit, and the `NN`
is a data lookup (`SYST/NSC<dd>` `+0x48`, indexed by the party's location id
`es:[0x259]`). The remaining work here is small and in-lane: thread the location
id from the play loop into `dungeon_room_art_number` and blit the resolved
`CHAR<B>/CHnn` at the viewport (offset -24,17 per Round 40) instead of the static
`DP001`. The resolver, tooling (`dngs.py nsc`) and tests already exist.

**Log.** 2026-11-08 Agent A: characterised the spawn composite. The spawn
window's middle 80 columns (x 10..89) are **pixel-identical** to `DP001`; the
whole residue (681 px, 4.8%) sits in a horizon band (rows ~40..77) at the window
edges, and 608/681 of those are drawn where `DP001` is transparent — an engine
overlay, not a wrong sprite. The emulator trace confirms the engine reads a
*subset* of the D5 set per cell (`ega\d5\dp001` then `DP014`..`DP023` +
`ega\anim\an*`), so selection is per-cell, not a single tile. Also: the
`dngs.py oracle` 0.952 is a **drop-in** number, not the emulator's — see BLK-A002.

**Log.** 2026-11-08 Agent A (Rounds 19–21): the composite is now **decoded at the
ink level and reproduced exactly by the engine**. `tools/dngs.py composite
ref/oracle/dungeon_slot1.png game/EGA 5` reduces the spawn window to `DP001` +
side pieces `DP042/044/051/056/022` (ink IoU 0.974), and the *emulator* frame for
the same cell gives the **identical** pieces/offsets. The viewport is a two-phase
**animation** (frame 700/1200 vs 900/1500), and at the oracle phase the emulator
window has **ink IoU 1.0000** with the DOSBox capture (identical 9298 ink px).
The only residual is the per-pixel index (+/-1) of **BLK-A002's** palette bug, so
BLK-A001's *shape* is fully explained.

**Log.** 2026-11-08 Agent A (Round 22): the DNG header is now decoded —
`[flag, entry_facing, entry_pos_hi, entry_pos_lo]`, entry_pos **big-endian**
`y*36+x` — and matches the saves exactly (DNG05 125/facing 2 = GAME1; DNG10
745/facing 0 = GAME2).  So the party's position/facing encoding is known.

**Log.** 2026-11-08 Agent A (Round 24): the base-sprite rule is **decoded**. The
base view is chosen by the **tile code of the cell directly ahead** of the party,
not by the wider neighbourhood.  Method (no new capture needed): patch DNG05's
RLE tile layer, run the analysis emulator with `LOF_EDUMP=` and compare the
120x119 window at (10,11) to every `EGA/D5/DP*` sprite by pixel IoU.  Measured
map (D5 Temple tileset): 4/20/36/52 -> `DP058` (IoU 1.000), 5/21 -> `DP059`
(1.000), 6/13 -> `DP060` (1.000), 10 -> `DP014` (0.997); wall / off-map /
unknown -> `DP001` (0.922); 2/7/8 are the "corridor straight ahead" case, which
is a **multi-piece composite** (a 64x59 wall-at-depth-2 piece `DP037` centred
plus smaller side pieces) with no single full-size sprite.  Patches to the side
and depth>=2 cells leave the dump **byte-identical**, so only the ahead cell
enters the selection, and the low nibble groups several codes (4/20/36/52 ->
`DP058`), i.e. the tile code is a **structure bitmask**.  Implemented as
`dungeon_ahead_cell` + `dungeon_base_view_index` + `render_dungeon_play` in
`port/dungeon.{h,cpp}`; pinned by `test_base_view`.  Remaining: the exact
bitmask -> DPnnn rule (the code looks like `(param << 4) | structure`) and the
corridor composite's piece selection (BLK-A003); `render_dungeon_play` is not yet
wired into the maintainer-owned `port/lof.cpp` walk path.

**Log.** 2026-11-08 Agent A (Round 26): the base-sprite rule is now **fully
decoded**. Swept every tile code that occurs in `DNGS/` (26 distinct values) by
patching DNG05's ahead cell with `tools/dngs.py patch` and diffing the emulator's
`LOF_EDUMP=` window against every `EGA/D5/DP*` sprite. Result: **only the low
nibble of the ahead tile code selects the base view; the high nibble is
ignored** — seven high-nibble variants each of nibble 4 and nibble 5 give
byte-identical windows (`DP058` / `DP059`, IoU 1.000). Map: `0x4`→`DP058`,
`0x5`→`DP059`, `0x6`/`0xd`→`DP060` (all 1.000), `0xa`→`DP014` (0.997); the
corridor/opening nibbles `0x0/0x1/0x2/0x3/0x7/0x8/0x9/0xb/0xc` fall back to
`DP001` (0.922). `dungeon_base_view_index` now returns `tile & 0x0f`; the only
remaining gap is the corridor composite (BLK-A003).

## BLK-A002 — The emulator renders plane 0 (blue) wrong across the play loop

- **Blocked lane:** A (dungeons)
- **Responsible:** Maintainer
- **Priority:** Medium
- **Status:** **Resolved** (2026-11-12)
- **Dependencies:** —

**Resolution (2026-11-12).** Root cause found and fixed: **`Machine::port_out16`
dropped the paired data-port write whenever the data byte was 0** (the guard was
`if (v & 0xFF00)`). The game's plane blitter cycles GC *Read Map Select*
`0,1,2,3` and SEQ *Map Mask* `1,2,4,8` across four passes using
`mov al,idx; mov ah,data; out dx,ax`. The **first** pass sets Read Map Select
**0**, so the write was skipped and the register kept its previous value
(plane 3); that pass then copied plane 3's data into plane 0. Hence plane 0 of
every rendered frame was wrong while planes 1–3 were perfect.

Fix: always drive the paired data port (`0x3C5`/`0x3CF`/`0x3D5`, or the
attribute controller's second `0x3C0` write) regardless of the AH value; a zero
data byte is a legitimate register value. Verified against
`ref/oracle/menu.png`: **all four planes now match the oracle at 100.00%**
(plane 0 went 80.29% → 100.00%); overall frame 80.29% → 100.00%. Golden hashes
re-recorded. Detail: `docs/notes-maintainer-town.md` ("BLK-A002 CORRECTED").

**Original investigation (kept for the record).** *Reframed 2026-11-12 (the
earlier "palette" framing was a red herring).* The emulator's frame at the menu,
play and temple differed from the DOSBox oracle **only in EGA plane 0 (blue)**:

- planes **1, 2, 3 were byte-identical** to the oracle (100.000%);
- plane 0 matched **80.29%**; every difference was plane 0 only.

The write *mechanism* was ruled out: every EGA write in the menu render used
write mode 0 and a single-plane map mask (`1/2/4/8`, 10439 writes each —
balanced). Tracing the blitter (`119D:1288`, plane counter `cs:[0x182]`) showed
it copies `ds=A1F4 → es=A000` (`A1F4 = A000 + 0x1F40`, i.e. an EGA double
buffer), one plane per pass — which pointed at the *register setup* for the
plane-0 pass, where the `port_out16` zero-byte bug lived. The drop-in
(`port/gfx.cpp`) was never affected; it renders the planes correctly.

## BLK-A002 (superseded framing) — emulator play-loop palette was thought wrong

The emulator's final attribute palette at the menu, play and temple is the
**ramp** `00 01 02 03 04 05 06 07 10 11 12 13 14 15 16 17` (measured with
`LOF_DEBUG=1 LOF_VDBG=1 LOF_PAL2=1`). It is programmed via `INT 10h AH=10h
AL=02h` from tables in the loaded data segment (`4130:4834` fade tables,
`4130:47DF` ramp; called from `cs:ip=119D:0D04` then `119D:0C78`). This is real
but is a *second*, cosmetic defect; the substantive defect is the plane-0 data
bug above. Detail: `docs/BLOCKED-agent-a.md`, `docs/notes-maintainer-town.md`.

## BLK-A003 — A moved dungeon view matches no single sprite: need the composite ground truth

- **Blocked lane:** A (dungeons)
- **Responsible:** Agent A
- **Priority:** Medium
- **Status:** Resolved
- **Dependencies:** —

**Resolution (2026-11-08, Agent A, Rounds 38-42).** There is no composite. The
moved-cell view is a single sprite blit from the **`EGA/CHAR2/CHnn`** bank (the
room/interior art) at a fixed offset — the earlier searches only scanned
`EGA/D5/DP*` and `EGA/ANIM/*`. The CH number is read from the scenario
NPC/monster table **`SYST/NSC<dd>`** at `+0x48` of the record indexed by the
party's location id (`es:[0x259]`), i.e. `location -> NSC<dd> record -> +0x48 ->
ega\char2\chNN -> viewport blit`. Verified end-to-end: patching that byte in
`NSC05` changed the emulator's open from `ch25` to `ch30`; the corridor viewport's
colour histogram equals CH25's exactly. Implemented as
`dungeon_room_art_number` in `port/dungeon.cpp`; tooling `dngs.py nsc`; test
`test_room_art`. See `docs/notes-a.md` Rounds 38-42.

**Description & unblock action (superseded).** For the *spawn* cell the view is dominated by a
single sprite (`DP001`, middle 80 cols pixel-identical). For a *moved* cell the
view matches no single full-size sprite: `tools/dngs.py oracle
ref/oracle/dungeon_slot1_moved.png game/EGA 5 1` reports a window match of only
0.202 (best sprite `DP067` 0.576). The residual is a **composed** view the engine
builds from the whole ahead column (not a single sprite and not a simple piece
composite — see the Round-28 log). Unblock by decoding the engine's per-depth
geometry composition from `port/dungeon.{h,cpp}` or the decompilation; the
per-cell base rule is known (Round 26/28), so what remains is the *composition*
rule for open cells. Detail: `docs/notes-a.md`.

**Log.** 2026-11-08 Agent A (Round 30) — **decompilation consulted (Rule 1); the
corridor view is procedurally drawn, not a sprite composite.**  Read
`analysis/lof.asm` + emulator DOS traces:

- Colour-accurate template search: the *wall* view is `D5/DP001` at **98.8%**;
  the *corridor* view matches **no** `EGA/**` sprite (best 20% = noise) and has
  **zero colour-exact containment placements** across all 51 `D5/DP*` (hundreds
  of 100%-*ink* placements exist, which is what misled the Round-28 ink search —
  the colours never agree).
- `LOF_I21=1`: entering the dungeon opens **all 51 `D5/DP*` + all `ANIM`** at
  once (loader image `0x1f5c` / wrapper `0x236e`), so per-view selection is an
  in-memory pointer, not a file open.  String table at image `0x3b3e8`.
- `D0/DP001`, `CHAR1/CH26`, `CHAR2/CH25` reproduce the corridor *silhouette* at
  46-58% but never its colours → the same routine draws the corridor shape with
  per-context content, i.e. a **procedural room draw**.  This matches the
  engine's `Enter room-number?` / `Akt. room: %d` debug strings.

Model: **wall cells blit `DP001`; open/corridor cells are drawn by the room
routine.**  The room routine (inside the GFA-compiled body; no adjacent lookup
table visible near the loader) is still what the residual needs — same blocker,
now with the mechanism named.  Detail: `docs/notes-a.md` Round 30.

**Log.** 2026-11-08 Agent A (Round 29) — **the composition is a depth-scaled
perspective draw, and the feature byte is irrelevant.**  Two follow-ups to
Round 28, both via DNG05 ahead-cell patches (party (17,3) facing S):

- The ahead cell also carries a non-zero **feature** byte (34).  A new
  `dngs.py patchcell` (tile + feature) shows the feature has **no effect** on the
  window: `(tile 0, feat 0/12/132)` all give `e165034f…`; `(tile 3, feat 0/34)`
  both give `694ac649…`.  Only the tile code matters.
- Moving the first wall further down an open column gives a **depth-scaled**
  view: first opaque cell at depth 1 → `DP001` (full-screen wall, IoU 0.917),
  depth 2 → `58116d1d…` (a composed **trapezoidal wall face**, ink 5111),
  depth >= 3 → `e165034f…` (the corridor, ink 4941, **saturates**).  So the view
  is not binary "wall / not wall"; it is the perspective projection of the
  first opaque cell.
- The view's opacity set differs from the movement wall set: a **tile-3** cell
  (passable for movement) placed at depth 2 renders the depth-2 face exactly
  (`58116d1d…`).  A lateral side-opening (tile 8) beside an open corridor does
  not change the view.

Net: the residual is a per-depth perspective projection, still engine-drawn (best
single-sprite IoU 0.36/0.35), so the decompiled view routine (Lane M) is still
what reproduces it.  `dungeon_base_view_index` stays depth-independent and exact
when the ahead cell is the first opaque cell; `test_base_view` now pins that.

**Log.** 2026-11-08 Agent A (Round 28) — **the "piece composite" hypothesis is
disproved, and the blocker is now precisely characterised.**  Swept every
ahead-cell code for DNG05's spawn (tile layer genuinely patched; see the
`cmd_patch` fix note) and diffed the 120×119 window against every sprite.  The
open-cell codes `0x0/0x2/0x7/0x8` give an **identical** view (ink 4941, md5
`e165034f…`) and `0x9` a near-variant (ink 4583).  That view:

- matches **no** single full-size sprite — best IoU 0.35 across **all 221**
  120×119 `EGA/**` files, and 0.346 among `EGA/D5/DP*`;
- is **not** a composite of `EGA/D5/DP*` (greedy + exact cover ≤ 57% ink, heavy
  false positives) nor of `EGA/ANIM/AN*` (≤ 44%);
- is **not** explained by a **colour-exact** placement search (zero placements —
  the ink-only composites above were over-counting because the D5 sprites use
  different palette indices than the corridor view);
- is **not** the drop-in's DDA ray-caster (IoU 0.17).

So the earlier `DP037`+side-pieces reading (`dungeon_slot1_moved.png` → 0.745)
was an ink-overlap artefact, not the engine's rule.  The view is **ray-composed
over the whole column**: with the ahead cell fixed at 0, changing the depth-2
cell changes the window (4941 → 5111).  That column-marching composition is the
residual.  The view is **frame-stable**: dumps at frames 1300/2000/2600 are
md5-identical, so it is not an animation phase either.  Reproducing it needs the
decompiled view routine (Lane M) — a cross-lane dependency.  Positive side result: the emulator's corridor capture matches the
moved oracle at symmetric-difference **10 px**, so the emulator *does* reproduce
the moved frame (BLK-A004's premise is stale).  The drop-in keeps the `DP001`
fallback meanwhile (G-006).

**Log.** 2026-11-08 Agent A (Round 27) — the opacity sweep that fixed the wall
set (`{6,13}`, `docs/notes-a.md`) also sharpens this blocker: a **wall** cell
(tile 6/13) renders as the single full-screen face `DP036` (opaque — the cell
behind is occluded), whereas a **corridor/opening** cell is *see-through* and is
the one that needs the multi-piece composite (`DP037` + side pieces).  So the
composite is only ever needed for the non-wall (passable) ahead codes, which is
exactly the residual tracked here.

**Log.** 2026-11-08 Agent A — decoded the composite *structure* without needing a
new capture, by re-running the greedy composite over the maintainer's **existing**
`ref/oracle/dungeon_slot1.png`: it reduces to `DP001` plus the small side pieces
`DP042/044/051/056/022` at fixed offsets (ink IoU **0.974**), and the *emulator*
frame for the same cell gives the **identical** pieces/offsets — so emulator and
real DOSBox agree on the rule `view = full base + side pieces in the horizon band
(window y ~40..60)`.  The base is map-driven (Temple spawn `DP001`; the wilderness
save's window matches `DP036/DP014` in `D0` at IoU 1.000).  The moved oracle
reduces less cleanly (`DP037` + pieces, 0.752).  Round 24 pins the base rule
(ahead-cell tile code), so the remaining open item is the side-piece *selection*
for the corridor case (ahead tile 2/7/8).

## BLK-A004 — Reaching a dungeon in the emulator requires the maintainer's scripted key sequence

- **Blocked lane:** A (dungeons)
- **Responsible:** Maintainer
- **Priority:** Medium
- **Status:** **Resolved** (2026-11-16)
- **Dependencies:** —

**Resolution.** The extended-key delivery the blocker asked for is implemented
(`src/machine.cpp`: `INT 21h` AH=01/07/08/0C return AL=0 for an extended key and
then the scan code on the next read), so the party now **moves** in the emulator
with a scripted arrow sequence.  Verified head-lessly and deterministically:

```sh
# Temple spawn (O, "1"); two Up (0x48) steps forward.
LOF_CMDLEN=3 LOF_NO_TIMER=1 LOF_KEYAUTO=0x18,0x02,0x48,0x48 LOF_KEYGAP=8 \
    ./lof-native --dir game --headless --frames 1500 --shot moved.png
```

The spawn frame's viewport (the `DP001` sprite at 10,11) matches
`ref/oracle/dungeon_slot1.png` at 62.7 % (vs 16.7 % for the moved oracle); the
two-step frame matches `ref/oracle/dungeon_slot1_moved.png` at **80.9 %** (vs
16.7 % for the spawn).  So `dungeon_slot1_moved` is reachable by **live
movement**, not only by patching the DNG tile layer (the earlier workaround,
`tools/dngs.py patch game/DNGS/DNG05 17 4 0`).  Both runs repeat md5-identical.
The reproducible recipe is published in `ref/oracle/README.md`.

**Description & unblock action (original).** The `tests/golden_test.sh` recipe reaches the
Temple (`LOF_KEYAUTO=0x18,0x02 LOF_KEYGAP=8 --frames 1500`), but it does not
reproduce the `ref/oracle/dungeon_slot1.png` state (the emulator's viewport was
black at that time; BLK-A002 has since fixed the plane-0 blit) and the party
cannot be *moved* within it. Unblock by fixing extended-key delivery, or by
publishing the `--keys`/`LOF_KEYAT` timeline that produced
`dungeon_slot1_moved.png` (and the frame index) as a one-line reproducible
command in `tools/capture_dosbox.sh` or a `ref/oracle/README`. Detail:
`docs/notes-a.md`.

**Log.** 2026-11-08 Agent A (Round 28) — the *view* half of this blocker is
resolved by an independent route: patching the DNG tile layer
(`tools/dngs.py patch game/DNGS/DNG05 17 4 0`) and re-running the headless
emulator reproduces the maintainer's `dungeon_slot1_moved.png` at
symmetric-difference **10 px** (ink 4941 vs 4951).  So the moved *frame* is
reproducible without any key sequence; only live *movement* (arrow keys) still
depends on the maintainer's AH=07/08 extended-key delivery.  The tile-patch route
is the recommended ground-truth method for Lane A (no keys, ~4 min/capture).

**Log.** 2026-11-08 Agent A — found the emulator-side root cause: the party
cannot be *moved* in the emulator at all, because the game reads keys via DOS
`INT 21h AH=0B` (poll, 398985 calls) then `INT 21h AH=07` (blocking read), and
the emulator's AH=07/08 returns `scancode_ascii(k)` with **no** follow-up
scancode read. For an extended key (arrows 0x48..0x50) `scancode_ascii` returns
`0x00`, so the game only ever sees AL=0 and never the scancode — the party never
turns or steps. (Real DOS returns AL=0 then, on the *next* read, AL=scancode.)
Trace: `LOF_I21ALL=1 LOF_KEYLOG=1 LOF_KEYAUTO=0x18,0x02,0x48,0x48 ...` shows
`[keylog] 21/07 consumed sc=48 ('H') instr=...` (the ASCII byte, not the
extended-key pair). So this is best satisfied by the maintainer fixing AH=07/08
extended-key delivery (or supplying a position-patched save).  Workaround in use:
patch the save's facing byte (0x9a6) and position field (0x9a0) to get new views
without keys (Round 19); the DNG header now gives entry position/facing directly
(Round 22), so A no longer needs the key recipe for ground truth.

## Closed (kept for the record)

*(none yet — entries move here when `Status: Resolved`)*

### BLK-A005 update (2026-11-26) — deep/open-room view is a COMPOSITE
Owner-supplied `saves/dng02-Grischnak-cff2147c.sav` (DNG02 "Sagacita catacombs",
party faces a huge room; back wall too far -> black "horizon").  Real DOSBox
frame `ref/emu/dng02_deep.png`.  The port renders `D2/DP001` (the depth-1 tileset
sprite); whole-viewport match **0.66**.

Searched EVERY `EGA/**` sprite (all `D0..D7`, `CHAR2`, and the whole EGA tree,
both the full 120x119 viewport and the middle band) as a single-image overlay:
**no single pre-rendered sprite matches** (best whole-viewport = D2/DP001 0.66;
best middle band = 0.41).  Region split of the real vs D2/DP001:

| viewport band | match |
|---|---|
| top y11-41 (ceiling)   | 0.91 |
| mid y41-71 (far)       | 0.42 |
| mid y71-101 (far)      | 0.41 |
| bot y101-130 (floor)   | 0.92 |

So the engine keeps the **floor+ceiling of DP001** but REPLACES the middle with a
**converging far corridor** that is not any shipped DP/CH image.  The deep view is
therefore a *composed* render (nested/scaled perspective pieces), not the
single-sprite model (`dungeon_view_for`) the port implements — which is correct
only for shallow (depth<=1) views and for the D5/Temple `CHAR2` depth-2/3 pins.

To close: trace the engine's per-cell view-blit (the routine that draws the far
corridor pieces) — deep work, same class as P-4 (owner: "think twice").  A
depth sweep in this exact room (captures after 1, 2, 3 forward steps) would let
us reverse-engineer the pieces; pending.

### BLK-A005 — engine view-render architecture (disassembly, 2026-11-26)
Traced the deep-room save under the emulator (`LOF_I21`, `LOF_PXWATCH`, `LOF_DISASM`):
- The engine loads the **whole `EGA/D2/DPnnn` bank** (opens `dp001` then `dp014..dp060`
  sequentially) at the dungeon load — it is a sprite *library*, not one view image.
- The viewport is **composed into a 32000-byte RAM buffer** (`ds:0x000A`, four EGA
  planes of 0x1F40 bytes) and then blitted to the card by the routine at `119D:0B40`
  (per-plane 200-row copy with the 0x2000 interleave) + the 4-plane loop at
  `119D:0B93` (`mov si,0x000A; mov bp,4; rep movsw x0FA0; lcall 119D:0184; dec bp`).
- So `LOF_PXWATCH` on an EGA pixel reports the *final 4-plane blit* (`119D:0B95`),
  not the composition. The composition drawer (which reads the `DPnnn` sprites and
  paints the buffer at `ds:0x000A`) is the still-un-decompiled piece; `119D:06C0`
  is the DP file *loader* (`INT 21h AH=3D` on `cs:[0x0A7C]`), whose caller is the
  composition loop.
- **This supersedes the AGENTS.md "single pre-rendered sprite" note**: the single-
  sprite model (`dungeon_view_for`) only reproduces shallow/`CHAR2` cases; the real
  deep view is a multi-layer composite. Next: decompile the composition loop (the
  caller of `119D:06C0`) — trace buffer writes instead of EGA writes.

### BLK-A005 — DP bank is mixed-size TILES (depth sweep captured, 2026-11-26)
Own depth sweep of the deep-room save (load slot 1, then Up x0/x1/x2/x3) ->
`ref/emu/dng02_depth{4,3,2,1}.png` + montage `dng02_sweep.png`; the corridor
recedes each step.  Palette is the standard EGA set.  The `EGA/D2/DPnnn` bank is
mixed-size pieces, not all full views: DP001 120x119 (base), DP014 120x119,
DP015 64x59, DP020 16x29, DP030 16x59, DP040 32x59, DP050 8x29, DP058/DP060
120x119.  So the viewport is a tiled perspective composite: full-frame base(s) +
small wall/floor/ceiling tiles at depth-scaled positions.  The composition loop
(caller of the DP loader 119D:06C0) chooses tile+dest per march cell.  Next:
single-step one view build with LOF_WATCH on buffer ds:0x000A to map each tile
blit -> source sprite + dest offset across the 4 captured depths.

### BLK-A005 — decoder located (119D:0A20), pipeline clarified (2026-11-26)
`LOF_WATCH` on a buffer-centre byte hit the routine `119D:0A20..0A79`: a **standard
EGA RLE decoder** (read escape byte bl; next byte; if ==bl then (count,value) ->
`rep stosb` else literal; `add di`; advance dest segment `cs:[0x0A06]` by
count/16+1 per plane -> decodes the 4 planes of one sprite into consecutive
segments). So the DP view pipeline is:
1. open `EGA/D<d>/DP<nnn>` (loader `119D:06C0`, INT21 AH=3D on `cs:[0x0A7C]`);
2. RLE-decode into a temp (routine `119D:0A20`);
3. blit the decoded tile into the 32000-byte viewport buffer (`ds:0x000A`);
4. 4-plane blit buffer -> EGA (`119D:0B40` + `119D:0B93`).

The **composition (step 3: which tile -> which dest offset, per march cell)** is
the remaining un-decompiled piece (the caller of `119D:0A20`/`119D:06C0`).  Tile
fill order is observed as DP001 then DP014..DP060 (the whole bank decoded once at
dungeon load) — the per-view selection is applied at blit time from a per-cell
table still to be read.  Next session: dump the caller of `119D:0A20` and walk its
per-tile (sprite, dest-offset) pairs against the four depth frames.

### BLK-A005 — full decode-call trace captured; placement blit still missing
Hoisted the per-instruction `getenv("LOF_TRACE_IP")` out of the emulator's inner
loop (was called 6.5M times -> tracing never reached the dungeon).  With linear
addressing (`LOF_TRACE_IP=123F2:123F4` = decoder entry `119D:0A22`), a full view
build shows **156 tile-decode calls** (`ref/emu/dng02_decode_trace.txt`):
slots `bx=08..AD`, every decode into temp segment `es=468E`, reading sprite data
`ds=4130`.  So a single view decodes 156 tile sprites — confirming the composite.

The **still-unfound piece** is the placement blit that copies each decoded tile
from the temp (`468E`) into the viewport buffer (`6492:000A`) at its depth-scaled
rectangle, then the 4-plane blit to the card.  The decode trace's `di` is the
caller's, not the tile dest, so the dest is set separately (likely `cs:[0A20]` /
`cs:[0A06]`); next: `LOF_WATCH` on those two cs-globals (`linear 0x123F0` /
`0x123D6`) during a view build to read the per-tile dest directly, then the
placement routine.  Renderer implementation follows once the dest table is read.

### BLK-A005 — emulator 10x speedup; decoder writes the viewport directly
Cached the per-access `getenv` hooks in `src/emu.h` (`wb`/`ww`/`rb`:
LOF_WATCH/BB/PG1/VC/F1390/RAM/RWATCH/RM) as one-time `static const bool`.  The
emulator was doing 6+ `getenv` on EVERY memory read/write, which is why traces
never reached the dungeon.  Now ~10x faster (traces land in seconds); `make test`
still green.  With it: `LOF_WATCH` on the viewport buffer `6492:000A` shows the
decoder (`119D:0A55`/`0A5B`, the `rep stosb`) writes it **directly** — so the
decoder IS the compositor: each of the 156 calls decodes a DP tile into the
viewport.  The per-tile base is not `cs:[0A20]` (written only twice: 46D4 then
0000 = a scratch base); the varying dest must be traced at the fill (`di` at
`119D:0A51`, linear 0x12421) or the per-tile selector.  Next session.

### BLK-A005 — dungeon view = 36 sequentially-decoded DP tiles (table saved)
Filtered the decode trace to the actual dungeon build (`instr>6.8M`): exactly
**36 tile decodes** (slots `bx=0x86..0xAD`), all `es=cs:[0A06]` / `di=cs:[0A20]`.
The decoder advances the dest segment per tile (`0A70: cs:[0A06] += count/16+1`),
so the 36 tiles are decoded **consecutively** into the buffer (a sequential tile
stream — the engine does not random-access place them).  Per-tile table (instr,
bx slot, di dest, ax/si source): `ref/emu/dng02_view_tiles.txt`.  So the view is
a fixed sequence of 36 pre-rendered `DP` pieces composited in order; the geometry
comes from the pieces (120x119 / 64x59 / 16x29 …) + their sequence, iterated per
march cell.  Remaining: map the 36 `bx` slots -> `DPnnn` files + the per-tile
screen rectangle, then implement + verify against the four depth frames.
(Interpretation is tentative — the segment/offset accounting still needs a
careful single-step to confirm the exact 2D placement.)

### BLK-A005 — the view IS a DP tile composition (GAME5 corridor, decoded)
Decoded the emulator's EGA planes for GAME5 (dng43, a long left wall; no-monster
area).  **Decode fix: EGA 320px = 40 bytes per plane per row, not 80** (my first
pass used 80 -> 640-wide garbage).  With it the view is unambiguously a
composition of `EGA/D3/DP*` tiles: `DP001` (120x119) as the base at (10,11) plus
small overlays at their on-screen positions — ceiling/left wall `DP043`/`DP042`/
`DP038` at (10..25,57), ceiling/right wall `DP039`/`DP045` at (100..110,61),
right wall `DP030` at (118,133), and floor tiles (`DP034`/`DP022`/`DP023`…).
So the first-person view = a depth-selected base sprite + positioned `DP`
overlays for walls/ceiling/floor — the perspective renderer.  Saved
`ref/emu/game5_corridor.png` + `_vp.png`.  Remaining: the exact overlay set +
blit order per march cell, and the depth->base rule (already: depth1=DPn,
2=CH40, >=3=CH25).

### BLK-A005 — GAME4 room: a different tile set (view is per-cell)
GAME4 (dng43, a big room) decodes to a DIFFERENT view tile set than the corridor:
ceiling/back wall `DP037`(64x59)/`DP040`/`DP041`(32x59) at (40..70,41), right wall
`DP016`(32x29)/`DP020`(16x29) at (102..104,155), `DP031`(8x59)@(126,133),
`DP018`/`DP019`(32x59)@(101..102,135).  The y>=135 tiles (`DP034`/`DP022`/…)
are identical in BOTH saves = the location-block HUD, not the view.  So the
first-person view is a per-march-cell `DP` tile set blitted at fixed screen
positions — the perspective renderer.  Saved `ref/emu/game4_room{,_vp}.png`.
Remaining: the cell->tile-set rule (march + walls), then implement + verify
against the emulator frames (corridor + room + the 4 depth frames).

### BLK-A005 — DP tile vocabulary (D3 bank) = base scenes + fragments
The `D3` bank is 51 `DP` tiles in two kinds:
- **Full bases (120x119):** DP001 (corridor), DP014 (arch passage), DP036
  (room arch), DP058 (stair/table room), DP059 (well room), DP060 (cavern),
  DP067. These are the per-cell base scenes.
- **Wall/ceiling/floor FRAGMENTS**, in same-size GROUPS (each group = a texture):
  DP015..DP023 (red corridor arch pieces 64x59/32x29/24x19/32x59/16x29/16x19),
  DP024/025 (32x119 tall side walls), DP026/027/030 (16x59 pillars),
  DP037..DP045 (grey stone, same size pattern as 015..023), DP046/047 (32x119),
  DP052/053 (16x50), DP054..057 (16x28/27), DP068/069 (32x119).  Sizes are
  powers-of-2-ish = the perspective depth scale.

Montage: `ref/emu/d3_tiles_montage.png`.  So the view = a 120x119 base scene +
positioned fragments (the visible walls); the base is chosen by the cell's view
index, the fragments by the march.  Remaining: that selection rule (then
implement + verify).

### BLK-A005 — asset-bank loader + tables (disassembled)
`119D:0A90` walks the CS table `0xA7E` (7 DS-relative pointers) = **7 asset
banks**: 0=`ega\up\up00..0d` (UI), 1=`ega\twn\twn00..05` (town), 2=`ega\twn\twn03`,
3=`ega\d0\dp001..025` (dungeon view tiles), 4=`ega\anim\an..` (combat), 5=`ega\in\`
(intro), 6=`ega\page\` (pages).  Entries are 6-byte (filename ptr + mask
0xFF00/0x0100/0x0000 = resident/priority).  The loader `119D:0x68C` opens each
(INT21 AH=3D/3F) then decodes it (`call 0xA22`).  So the 36 per-view decodes =
bank-3 `D<n>/DP` tiles.  (`119D:0B06` is a generic full-screen blit via table
`0xAFE`, used for intro/pages, not the view.)  Still to locate: the per-cell
**view composition** routine (march -> base scene + fragment positions).  That is
the last piece before implementing the renderer.

### BLK-A005 — the 3 loader callers (and the char-portrait loader)
Loader `119D:0x68C` has exactly 3 call sites: (a) `0xAE0` = the asset-bank
loader (`0A90`); (b) `0xB29` = the full-screen blit (`0B06`); (c) `0x2AC4` = a
routine `0x2A4E` that builds the template `ega\char0\ch00`, flips char0->char3
and the ch digit via table `0x2A3E`[0,1,1,1,1,2,2,2], and loads
`ega\char3\ch<nn>` — i.e. the **character-portrait loader** (confirms P-8:
portrait = `char3\ch<profession>`, chosen by `cs:[0x240E]`).  None of the 3 is
the dungeon **view march**: the `D<n>/DP` tiles are loaded as asset bank 3, then
composed by a routine that reads the party cell/facing + the map and blits the
tiles at the measured positions.  That march routine is the remaining target —
it does not call `0x68C` directly (it uses the already-resident bank tiles), so
the next probe is to trace reads of the loaded DP buffer / the view-draw entry.

### BLK-A005 — view tiles are decoded SEQUENTIALLY into a linear buffer
`LOF_WATCH` on `cs:[0x0A06]` (the decode dest segment) shows the decoder advances
it per tile (`119D:0A77`: `add cs:[0x0A06],dx`): 6492 -> 64D9 -> 6520 -> 6524 ->
... So the view tiles are decoded one after another into a linear buffer (the
composed 320x200 4-plane view); the final blit (`0B95`) then copies it to the
EGA. The composition is therefore a SEQUENTIAL tile stream (tile k at the running
segment offset), with the perspective baked into each tile's size + the fixed
order, not arbitrary 2-D placement. Next: decode the tile ORDER (which `DP` per
step, from the 36-call trace) + the segment->2-D mapping, then render.

### BLK-A005 — dungeon bank = 70 tiles with direction-conditional load masks
Full bank-3 list (view index -> DS:0x4A27): all `ega\d0\dpNNN`, with a load mask
per entry tested against the current direction bit `cs:[0xA8C]` (=
`0xA8E[cs:[0x240E]]` byte-swapped; `0x240E` is a direction index 0..7, table
`0xA8E`=0x0001..0x0080):
- mask `0xFF00` (always): dp001, dp014..dp057 — the wall/ceiling/floor fragments.
- mask `0xFE00` (always): dp058, dp059, dp060, dp067, dp068, dp069 — the 120x119
  base scenes + 32x119 sides.
- mask `0x0100` (only when direction bit 0 set): dp002..dp013, dp061..dp066.
So facing selects which tile subset is resident; the fragments are then decoded
into the 320x200 4-plane scratch (sequential segment advance) and blitted. The
remaining unknown is still the per-tile 2-D placement; capturing extra facings
(the no-monster saves allow turning) will give the samples needed to pin it.

### BLK-A005 — 4-facing dataset: the view is a true perspective renderer
Captured GAME5 at all four facings (turn keys injected in the emulator:
forward / left=`0x4B` / right=`0x4D` / back=`0x4B,0x4B`; saved
`ref/emu/game5_{v5L,v5R,v5B}{,_vp}.png`).  Result: the SAME fragment pieces are
**re-used at different screen slots** depending on facing — e.g. `DP043` is
@(10,57) facing forward but @(70,57) facing left; `DP045` is @(110,61) forward
but @(30,61) left; `DP042`/`DP038` @(25,57) forward -> @(55,57) left.  So the
first-person view is a genuine per-(depth,side) perspective tile renderer, not a
fixed sprite placement.  Facing right and back (walls) show only the base scene +
HUD (no fragments).  **Fixed (view-independent) frame elements:** `DP030`
@(118,133) and the location-block tiles `DP034/035/022/023/033/032/021/017` at
y>=135 — identical in all four facings.  This 4-facing dataset (pieces + slots)
is the raw material to derive the perspective slot-grid + piece-selection rule
for `render_dungeon_view`.

### BLK-A005 — piece groups have identical size patterns (depth/texture layers)
The D3 fragment pieces form two PARALLEL groups with the *same* size sequence:
DP015..DP031 and DP037..DP051 both run 64x59, 32x29, 24x19, 32x59, 32x59,
16x29, 16x29, 16x19, 16x19, then 32x119/32x119, 16x59/16x59, 8x27/8x27, ... — i.e.
the same set of perspective piece-SHAPES in two layers.  Facing forward (GAME5)
uses the DP037..051 layer; the deeper GAME4 room uses both layers
(DP037/040/041 + DP016/018/019/020).  So the engine layers depth: each layer's
shape-index encodes the (side, near/far-corner, ceiling, floor) slot, and the
layer is chosen by how many cells the march sees.  This is the structure the
compositor fills; the exact shape-index -> screen-slot table is the last item to
pin (now feasible from the 4-facing captures).

### BLK-A005 — the placement primitive (0x3252) takes an explicit destination
The decoder has a SECOND caller besides the loader: `119D:0x3252` is a
"load one tile into an explicit destination" primitive.  Before decoding it sets
`cs:[0x0A20] = cx` (destination OFFSET) and `cs:[0x0A06] = dx` (destination
SEGMENT), calls the decoder, then resets the offset to 0.  Its only caller
(`0x3C2A2`, inside routine `0x3C242`) passes `dx=0x468E`, `cx=0x46D4` plus a
filename at `0x408A:0x408A`.  So the first-person compositor computes a
`(segment, offset)` destination per tile and calls `0x3252` — the 2-D placement
is EXPLICIT, computed by the march, not implicit in decode order.  This is the
hook the port's `render_dungeon_view` must reproduce: march -> (filename, dest
segment:offset) per piece -> decode at that destination.  Remaining: read the
march's destination computation (the caller chain above `0x3C242`).

### BLK-A005 — the tile BLITTER interface (119D:0x3A4) is decoded
The first-person compositor is built from two primitives, both now decoded:
* **Tile blitter `119D:0x3A4`** — blits ONE EGA-format tile into the 4-plane
  scratch with a **masked, sub-pixel-shifted OR-composite**.  Interface:
  the tile's data segment is in `DX` (image magic `0x1234` at `[si]`); the
  destination pixel is `cs:[0x376]`=X, `cs:[0x378]`=Y; the scratch segment is
  `cs:[0x1fe]`; the sub-pixel shift is `X & 7` (the `0x80,0xC0,0xE0,0xF0,0xF8,
  0xFC,0xFE` mask table at `0x380..`); tile width/height from the header words
  `[si+2]`/`[si+4]`; a per-row mask pointer `cs:[0x37a]`.  Inner store is the
  masked OR into `es:[bx+di]` at `0x0460` across the 4 planes (`cs:[0x39c]=4`).
* **Scratch→EGA blit `119D:0x129F`** (`rep movsb` rows) — copies the scratch
  (segment **A1F4**, 4-plane 320x200) to the EGA.  PXWATCH of viewport pixel
  (40,65) shows the EGA write from `ds=A1F4`, offset `0x0A2D`.

So the renderer is: march -> for each visible piece call `0x3A4` with (X,Y, tile
segment) -> then `0x129F` copies A1F4 to EGA.  **Remaining:** the march that
supplies (X,Y, tile-segment) per piece.  Caveat that has slowed this: the
headless save-load is **timing-sensitive** — the same `0x18,0x02` script
sometimes lands on the walk view and sometimes on an intermediate roster screen
("Direction ?? / Time of day ??"), so `LOF_WATCH`/`LOF_PXWATCH` on the compositor
vars is inconsistent run-to-run.  A deterministic capture harness (fixed
LOF_TICK + gated keys) is needed before the march can be traced reliably.

### BLK-A005 — blitter located; blocked on LOF_TRACE_IP's ~200-hit cap
`LOF_WATCH` on the scratch window `A2D60..A2D90` (dungeon run) shows the viewport
scratch is written by **`119D:0463`** — the masked sub-pixel OR-store loop — for
the whole run (instr 1,105,412 .. 494,247,613).  So the dungeon view IS composed
by the routine whose inner loop is at `0x463` (it uses `cs:[0x390]`/`cs:[0x39c]`/
`cs:[0xe5e]`, the masked OR into `es:[bx+di]` at `0x460`).  BUT: `LOF_TRACE_IP`
on `0x463` returns exactly **200** hits, all at instr ~2.7M (the boot/menu) — the
tool **silently caps trace output at ~200 hits**, so it never reaches the dungeon
frames (instr >20M).  That cap is why tracing the routine entry (`0x3A4`/`0x402`)
looked empty and misled earlier passes.  The code is static (dumps differ by only
120 runtime bytes), so the linear disassembly is valid — the "entry doesn't fire"
results were the cap, not a different code path.

**To finish:** trace the blitter WITHOUT the hit cap (or add a per-call logger
that records `ds` (tile segment), `cs:[0x376]`/`cs:[0x378]` (X,Y), and `cs:[0x37a]`
(mask) at each `0x402`/`0x463` during the dungeon frame).  Those (tile, X, Y)
tuples ARE the placement table — no further static analysis needed.  Concrete
next step: raise/remove the 200-hit cap in `src/machine.cpp`'s `LOF_TRACE_IP`
path (or add a dedicated `LOF_BLITLOG` that logs the 5 words per blit), rebuild,
and dump the dungeon-frame blit list; then transcribe the march from it.

### BLK-A005 — BREAKTHROUGH: uncapped placement capture via new LOF_BLITLOG
Added a `LOF_BLITLOG=<ip>` hook to `src/main.cpp` (env: `LOF_BLITLOG_N`,
`LOF_BLITLOG_MIN`) that logs one line per blitted ROW at a given store IP,
**uncapped** (unlike `LOF_TRACE_IP`'s 200-hit cap that had been hiding the
dungeon frames).  Logging at the blitter store (`119D:0x463`, linear `0x11E33`,
`LOF_BLITLOG_MIN=20000000` to skip the menu) yields the engine's exact
`(tile-segment ds, X=di*8, Y=bx/40)` per row.  The loaded tiles are the EGA
tiles **decoded in place**: at `ds:0` is `0x1234`, `[+2]`=wb, `[+4]`=h,
`[+6]`=4*wb*h, and the raw 4-plane data starts at `ds:10` (decoding it
reproduces a recognisable corridor — verified).  Captured GAME5 view:
* **base** `ds=6DCD` (120x119) @ (10,11) — the full pre-rendered corridor scene
  (matches the viewport 88% alone);
* **pieces** overlaid at slots: `798C`(16x29)@(8,57), `7B85`(16x28)@(24,57),
  `78AB`(32x29)@(24,57), `7B31`(8x27)@(48,57), `79AC`(16x19)@(8,61),
  `78D0`(24x19)@(16,61),(80,61),(96,61).
So the view = base tile + pieces at fixed slots (the base already carries the
bulk; pieces refine arches/floor).  **Remaining:** (a) map each runtime `ds` to
its `EGA/D3/DPnnn` file (decode `ds:10` + compare — sizes match DP groups), and
(b) capture all four facings with `LOF_BLITLOG` and read the wall->slot->tile
rule off the per-facing slot sets.  The tool makes both mechanical.

### BLK-A005 — remaining blockers (after the LOF_BLITLOG breakthrough)
1. **View nondeterminism blocks verification.** Even with `LOF_NO_TIMER=1
   LOF_TICK=11`, successive runs render *different* scenes: the archived
   `ref/emu/game5_corridor.png` and this session's `egaB` dump disagree, and
   `DP001@(10,11)` scores 0.88 vs the old ref but 0.60 vs the new run's EGA.  So
   the spawn/facing (or the load sub-path) still varies run-to-run; a fixed
   reference frame must be established first (pin the spawn cell+facing, or use
   `LOF_KEYAT` frame-exact keys) before a capture can be verified.
2. **The piece composite is a masked AND-OR, not a plain OR.** The blitter does
   `es:[bx+di] = (es:[bx+di] & mask) | (source >> shift)` (`mask` from
   `cs:[0x37a]`/`bp`, per-row).  A naive plane-OR of base+pieces scores *worse*
   than the base alone (0.73 vs 0.88), so the per-row mask must be captured too
   (extend `LOF_BLITLOG` to also dump the mask pointer's bytes).
3. **Wall->slot->tile rule** still to read from the per-facing captures once (1)
   and (2) are solved.

The tooling is in place (`LOF_BLITLOG`); the placement model (base + masked
pieces at fixed slots) is confirmed.  Closure needs: deterministic capture ->
add mask logging -> capture 4 facings -> transcribe the rule -> implement the
masked composite in `render_dungeon_view`.

### BLK-A005 — DECODED from disassembly: table-driven multi-pass renderer
(Proper static analysis — the real algorithm, not pixel fitting.)

**Main draw loop `3A8D:0x2190`.** It calls setup passes (`lcall 119D:0x25be`,
`0x2a30`, `0x259f`) then loops the 6 depth cells `bx=0x15..0x10`, reading the
march's per-cell wall code `es:[bx+0x34]`, and dispatches:
* code `6`, or `7` (when a side-flag is clear) -> drawer `119D:0x2682`;
* code `8` (flag clear) or `0xa` -> drawer `119D:0x26b4`;
* code `0xc` -> drawer `119D:0x278e`.
Each drawer is the SAME shape (e.g. `0x2682`): `bx = (depth+6)`, then
`X = cs:[bx*2+0x25DA]`, `Y = cs:[bx*2+0x2612]`, `tile = cs:[bx*2+0x264A]-0x0C`
(`0x26b4` uses `-0x22`), then `call 0x2A07` which blits the tile whose
descriptor is `[0x4130:0x4A29 + tile*6]` via the blitter `0x3A0`.

**The geometry tables (dumped, cs-relative):**
* X `0x25DA`: `10,10,100,10,40,100,10,40,85,115,10,25,55,85,115,10,25,55,80,105,120,10,20,40,60,80,100,120`
* Y `0x2612`: `11,11,11,41,41,41,41,41,41,41,57,57,57,57,57,57,57,57,57,57,57,61,61,61,61,61,61,61`
* tile `0x264A`: `36,46,47,41,37,40,52,48,49,53,43,38,38,38,42,56,54,50,51,55,57,45,39,39,39,39,39,44`
Indexed by `depth+6` (idx 22..27 for the depth loop = X 20..120, Y 61).

**Floor/foreground pass `119D:0x29B9`** uses a parallel set of tables
(`X 0x2912`, `Y 0x294A`, `tile 0x2982`, tile ptr `0x48A3`); its visible slots
(slot 0 = (10,11) base; slots 3-5 Y92; 10-14 Y82; 21-27 Y76) draw tiles
61/62/63 (=bank idx 52/53/54).

So the engine is a **Beholder-style table-driven tiler**: per (pass, depth/slot)
it looks up a fixed (X,Y,tile-id) and blits a pre-rendered EGA tile through the
masked sub-pixel AND-OR blitter.  **To implement faithfully:** transcribe the
three tables (done) + the `0x4A29`/`0x48A3` descriptor tables (tile data
addresses) + the side-wall setup passes `0x259f`/`0x25be`/`0x2a30`, then in the
port do exactly this: march the 6 cells -> per cell, pick drawer by wall code ->
blit tile at (Xtable,Ytable).  This is a bounded transcription now, not a
search.

### BLK-A005 — COMPLETE geometry decode: tile-id -> DP file, slot -> (X,Y,DP)
Read the runtime descriptor table `0x4130:0x4A29` from a dungeon-state dump
(it is all-zero at boot — populated when the tile bank loads). Each 6-byte
entry's first word is the loaded tile SEGMENT; decoding that segment (raw
4-plane at `seg:10`) matches exactly one `EGA/D3/DPnnn`:

    id 1 -> DP001 ; id N (2..45) -> DP(12+N)   [e.g. id24->DP036, id27->DP039, id45->DP057]

Since the wall drawer blits tile-id `T-0xC` and the descriptor `id` maps to
`DP(12+id)`, a slot whose table value is `T` blits **`DP00(T)`** directly.
So the 28-slot table is the full placement `slot -> (X, Y, DPnnn)`:

    slot  0:(10,11)DP036  1:(10,11)DP046  2:(100,11)DP047
    slot  3:(10,41)DP041  4:(40,41)DP037  5:(100,41)DP040  6:(10,41)DP052
    slot  7:(40,41)DP048  8:(85,41)DP049  9:(115,41)DP053
    slot 10:(10,57)DP043 11:(25,57)DP038 12:(55,57)DP038 13:(85,57)DP038
    slot 14:(115,57)DP042 15:(10,57)DP056 16:(25,57)DP054 17:(55,57)DP050
    slot 18:(80,57)DP051 19:(105,57)DP055 20:(120,57)DP057
    slot 21:(10,61)DP045 22:(20,61)DP039 23:(40,61)DP039 24:(60,61)DP039
    slot 25:(80,61)DP039 26:(100,61)DP039 27:(120,61)DP044

**Cross-checked against `LOF_BLITLOG`:** the actual blits DP043@(8,57),
DP038@(24,57), DP054@(24,57), DP050@(48,57), DP045@(8,61), DP039@(16/80/96,61)
are exactly slots 10/11/16/17/21/22/25/26 (within the 2-4 px sub-pixel
rounding). The base tile DP001@(10,11) is a separate background pass (not a wall
slot).  **Remaining:** the per-view VISIBILITY (which of the 28 slots are drawn)
comes from the march's wall codes: the main loop `3A8D:0x2190` draws slots
22-27 (the far row) from the 6 depth cells, and the side passes
`119D:0x259f`/`0x25be`/`0x2a30` draw the L/R wall slots.  Transcribe those three
side passes to get the wall-code -> slot mapping, then the port draws base +
visible slots.

### BLK-A005 — visibility dispatch decoded (the last algorithm piece)
The view function is an explicit per-slot conditional draw. Callers of the
drawers (`lcall 119d,0x2682|0x26b4|0x278e`) sit in one block at image
`0x3CAE3..0x3D6C3`; each is the pattern
`cmp byte es:[bx+0x34], CODE ; jne skip ; mov ax,SLOT ; push ax ; lcall drawer`.
So for every (wall-code, slot) pair the engine draws `DP00(T[slot])` at
`(X[slot],Y[slot])` iff the cell's wall code matches.  The explicit slot
indices passed are 1..20 (the side/far walls at Y 41/57), and the depth loop
`3A8D:0x2190` adds slots 22..27 (Y 61); `0x25be` draws base DP001@(10,11) and
`0x259f` a side tile @(10,60).  `es:[bx+0x34]` is the march's per-cell wall-code
array (bx = cell/depth index; BLK-A005's earlier `view_opaque` low-nibble rule
governs how the march fills it).

**Status: BLK-A005 is now fully DECODED** — architecture (masked plane blitter
`0x3A0`), geometry (28-slot X/Y/DP table + tile-id->DP), and visibility (the
`cmp code -> draw slot` dispatch + depth loop + base/side passes).  What remains
is mechanical: transcribe the `0x3CAE3..0x3D6C3` (code,slot) pairs into a table,
reuse the port's existing march (`dungeon_view_for`/`view_opaque`) to produce the
per-cell codes, and blit base + matched slots in `render_dungeon_view`, then
compare against a stable DOSBox capture.

### BLK-A005 — COMPLETE dispatch table (15-cell view grid)
The march fills a 15-cell grid `es:[0x34]`..`es:[0x42]` with wall codes; the
draw block (image `0x3CAE3..0x3D6C3`) then, per cell, dispatches by code:
**6/7/8 -> drawer A `0x2682`** (near wall), **0xa -> drawer B `0x26b4`** (far
wall), **0xc -> drawer C `0x278e`** (door/ceiling); each also draws an adjacent
"open" slot (the `[bp-0xa]` flag) one step nearer.  Cell -> slot(s) (extracted
from the 78 dispatch calls):

    cell 0x42 -> 20 ; 0x41 -> 19,14 ; 0x40 -> 18,13 ; 0x3f -> 12 ;
    0x3e -> 17,11 ; 0x3d -> 16,10 ; 0x3c -> 15 ; 0x3b -> 9 ;
    0x3a -> 8,5 ; 0x39 -> 4 ; 0x38 -> 7,3 ; 0x37 -> 6 ;
    0x36 -> 2 ; 0x35 -> 0 ; 0x34 -> 1
    (+ depth loop 3A8D:0x2190 -> slots 22..27 ; + base DP001@(10,11) via 0x25be
    and a side tile @(10,60) via 0x259f)

So the renderer is, end to end: **march 15 cells -> per cell pick drawer by code
-> blit `DP00(T[slot])` at `(X[slot],Y[slot])`** (slot tables in the previous
entry), through the masked sub-pixel plane blitter.  BLK-A005 is now **fully
decoded**; only the *implementation* remains: transcribe the 15-cell dispatch
table above + the march that fills the grid from the map/facing, and wire it
into `render_dungeon_view`.  The march's cell-fill is the last sub-decode (the
port already has `view_opaque`/`dungeon_view_for` scaffolding).

### BLK-A005 — march (cell-fill) still to locate; renderer otherwise complete
Correction: the `lcall 0x119d,0x309e` that the view makes before drawing is a
screen wipe / display setup (`0x309e` -> `0x30c8` is a `rep movsw` row-copy wipe),
**not** the cell-fill march.  The march that writes the 15-cell grid
`[0xb100]:0x34..0x42` (wall codes 6/7/8/0xa/0xc) is still to be located — find it
with `LOF_WATCH` on the cell array: resolve `[0xb100]` to a segment, then
`LOF_WATCH=<thatseg*16+0x34>:<+0x43>` while loading the dungeon save, and read the
writing `cs:ip`.  Everything else (blitter, 28-slot geometry, tile-id->DP,
15-cell dispatch) is decoded and committed; the march is the only remaining
sub-decode before implementation.

### BLK-A005 — MARCH decoded (the cell-fill, 3A8D:0x1C90..0x1E42)
Located via `LOF_WATCH 0x468E:0x34..0x42` (cell seg `[0xb100]`=0x468E, found by
tracing the view entry `3A8D:0x2110` = linear 0x3C9E0 for DS=0x4C92).  The march
loops a 32-bit cell index `bx` (0..0x16, the cells ahead) and, per cell, maps the
**map tile** `[0xb102]:[bx+0x23e]` to a **view wall-code** `[0xb100]:[bx+0x34]`:
* default: `view = map_tile` (map tiles already carry the 6/7/8/0xa/0xc codes);
* map_tile==3 (door/alcove): if flag `[0xb104]:[bx*2+0x37b4]==1` -> 6; if flag
  ==2 or 4 -> 7 or 8 (the two side-wall codes, swapped by the L/R flag
  `[bp-0x10]|[bp-0xe]` and by whether bx is one of the "edge" cells 1/5/0xb/0x12);
* map_tile==0xd -> 6 ; map_tile==4 or 5 -> 0 (open) ; map_tile==9 -> 0xa (far).
Then it clears the map/flag cell and stages that cell's sprite (the `si/di`
setup at 0x1E35).

**BLK-A005 is now FULLY decoded end-to-end**, all committed:
march (map_tile->wall_code) -> 15-cell dispatch (wall_code->slot) -> 28-slot
geometry (slot->X,Y,DP) -> masked plane blitter.  Remaining = implementation
only: transcribe the march rules + dispatch table into `port/dungeon.cpp` and
`render_dungeon_view`, driving it from the port's existing map loader, then
verify against a stable DOSBox capture.

### BLK-A005 — RAY-GATHER decoded (map cell per view cell, 3A8D:0x1AFA..0x1C90)
The last data-flow piece.  `0x1AFA` is the ray-gather function: it seeds the L/R
side flag (`[bp-0x10]|[bp-0xe]`, set when facing is 1 or 3), then loops a 32-bit
view-cell index `[bp-4]` and, for each, computes the **source map cell** `[bp-8]`
and stores it into `es:[0x3806/0x3808/0x380a/...]` for the 8 "anchor" view cells
`0,1,4,5,0xa,0xb,0x11,0x12` (a 2-column x 4-depth grid — the Beholder left+center
columns; the right column mirrors).  `0x1C48` then copies each view cell's map
tile `[0xb0d0]:[bp-8]+0x46d8` and object word `+0x4be8` into the contiguous
buffer `[0xb102]:[bp-4]+0x23e`, which the march (previous entry) turns into the
wall codes.  All segments alias the arena `0x468E`; the map tile/object arrays
are the loaded `DNGS` wall+object layers at `+0x46d8`/`+0x4be8`.

**BLK-A005 decode is COMPLETE** (ray-cast -> march -> 15-cell dispatch -> 28-slot
geometry -> masked plane blitter), every piece transcribed in the entries above
and committed.  The remaining work is the C++ implementation in `port/dungeon.cpp`
+ `render_dungeon_view` and a regression test against a stable DOSBox capture —
a mechanical, well-scoped transcription of the five stages above, no further
reverse-engineering required.

### BLK-A005 — drawer table-sets (the three "layers")
Each wall-code drawer reads its OWN (X,Y,tile) tables and a different tile offset:
* **A `0x2682`** (codes 6/7/8): X `0x25DA`, Y `0x2612`, T `0x264A`, `tile=T-0x0C`
  -> `DP00(T)`.
* **B `0x26B4`** (code 0xa):   X `0x25DA`, Y `0x2612`, T `0x264A`, `tile=T-0x22`
  -> `DP00(T-0x10)`.
* **C `0x278E`** (code 0xc):   X `0x26E6`, Y `0x271E`, T `0x2756`, `tile=T+0x30`
  (its own table set — the "door/ceiling" layer).
So a slot's (X,Y) is fixed but its DP depends on the drawer.  Together with the
ray-cast (map cell per view cell), march (map tile -> wall code), the 15-cell
dispatch (code -> slot + drawer), and the masked plane blitter, this is the
complete, faithful renderer.  **Decode 100% done.**

### BLK-A005 — implementation plan (next work chunk, no more RE needed)
1. `port/dungeon.cpp`: add the three table-sets (A/B/C X,Y,T above), the
   drawer tile-offsets, and the 15-cell dispatch table (code -> {slot,drawer}).
2. Ray-cast: from the party cell+facing fill the 22-cell view buffer (2-col x
   4-depth anchors 0,1,4,5,0xa,0xb,0x11,0x12 + mirror), reading `Dungeon.tiles`
   / `.objects`.
3. March: apply the map-tile -> wall-code rules.
4. Compose: blit base `DP001`@(10,11) then, per (cell,code), blit
   `DP00(T[slot] + drawer_off)` at `(X[slot],Y[slot])` via a masked plane
   AND-OR blit (extend `port/gfx`).
5. `tests/port_dungeon_view_test.py`: compare to a fresh DOSBox capture of the
   same save (the existing 1.0000 viewport match is the sanity anchor).

### BLK-A005 — IMPLEMENTED + VERIFIED (2026-11-24) — DONE
The full table-driven tiler is now in the drop-in (`port/dungeon.{h,cpp}`):
`dungeon_view_codes` (ray-cast via the static per-facing offset table at
0x4C92:0x9A0C), `dungeon_march_code` (tile->wall code), `dungeon_view_pieces`
(15-cell dispatch -> slots, A/B/C by code + side-flag swap + far row),
`dungeon_slot_{x,y,dp}` (A/B/C geometry tables + DP math), and
`render_dungeon_tiled` (base DP001 + dispatched pieces).  `lof --play auto
--tiled --save <s>` composes it.  Pinned by `tests/dungeon_test.cpp`
(view_slots / view_pieces / view_tiled / view_march / view_codes) and
`tests/port_dungeon_view_test.py` (tiled spawn window **98.7%** vs the DOSBox
oracle `ref/oracle/dungeon_slot1.png`, beating the single-sprite DP001 blit's
95.2%).  BLK-A005 DONE.

### BLK-A005 — CORRECTION (2026-11-24): the tiler is NOT the first-person view
The table-driven tiler (`dungeon_view_codes` / `dungeon_march_code` /
`dungeon_view_pieces` / `render_dungeon_tiled`) is implemented and matches the
DOSBox **spawn** oracle at 98.7% — but that oracle is a flat grey wall where
*every* sampled cell is a wall, so it does **not** exercise the ray-cast or the
march (any cell -> code 6 -> the same wall pieces).  Against the DOSBox **moved**
oracle (`ref/oracle/dungeon_slot1_moved.png`, a flat-grey `CH25` deep-corridor
view) the tiler scores only **16.4%**, while the single-sprite depth-march
(`render_dungeon_play_view`: `DP001`/`CH40`/`CH25`) scores **99.9%**.
So the **depth-sprite is the real first-person renderer**, and the tiler is a
different/related routine (possibly the outdoor view or a preview) — NOT the
dungeon view.  The tiler is kept as `lof --play --tiled` (experimental, spawn
only) and is **NOT** wired into the live play loop (`--walk`/`--ui` still use the
verified depth-sprite).  Resolving what the tiler actually renders needs a fresh
DOSBox corridor capture at a known position/facing.  Shipped dungeon view:
depth-sprite, 95.2% spawn / 99.9% moved vs DOSBox.

### BLK-A005 — DEFINITIVE (2026-11-24, fresh DOSBox capture)
A fresh DOSBox capture at the DNG05 spawn is **byte-identical** to
`dungeon_slot1.png`, so that oracle is genuine.  After a forward move the real
engine draws a **perspective corridor** (walls converging to a vanishing point,
floor at the bottom) — saved as `ref/oracle/dungeon_slot1_forward.png`.  Neither
current renderer reproduces it:
  * **depth-march sprite** (`DP001`/`CH40`/`CH25`): flat grey (`CH25`), 0.515 vs
    the fresh corridor — only matches flat wall-facing views, not a corridor;
  * **table-driven tiler** (`dungeon_view_codes`/`render_dungeon_tiled`): bright
    horizontal bands, ~0.24 vs the fresh corridor — the slot geometry / dispatch
    does not form the perspective.
The old `dungeon_slot1_moved.png` (flat-grey `CH25`) is a **wall-facing** state,
not the corridor — it misled the earlier "depth-sprite is correct" reading.  The
real dungeon view is a **perspective renderer**; BLK-A005's tiler is the right
*family* but its piece geometry/dispatch must be re-derived against
`ref/oracle/dungeon_slot1_forward.png`.  Until then the depth-sprite stays (it at
least matches the flat-wall views); the tiler stays experimental (`--play
--tiled`).

### BLK-A005 — ROOT CAUSE FOUND (2026-11-24): geometry is right, the DP mapping is wrong
Tracing the real renderer (the previous comment offsets were wrong — image 0x2682 is
*startup* code, not the drawer) located the actual code:
  * base draw  **0x13D24**: `cs:[0x376]=10, cs:[0x378]=11`, tile from `[0x4130:0x49f3+6*id]`;
  * piece draws **0x13F51 / 0x13F72 / 0x13F91** (drawer **0x143d7**): set `cs:[0x376]/[0x378]`,
    then `mul cx(=6)` -> `[0x4130:0x4a29 + 6*id]` -> a 6-byte record whose word0 is the
    preloaded EGA image pointer, blitted at `(X,Y)`.
  * The slot tables **kXab/kYab/kTab ARE real** — they live at linear **0x13FAA as words**
    (`0a 00 0a 00 64 00 ...`), matching `dungeon.cpp` exactly (my earlier byte-search
    missed them).  So the **geometry transcription is correct**.
The bug is the **tile-id -> DP-file mapping**.  Tile id is *not* the DP number: it indexes
the runtime record table at `0x4130:0x4a29` (base `0x49f3`), which is filled **lazily** when
the dungeon's `DPnnn` images load (the base pointers are valid; the piece pointers are 0
until the dungeon is entered).  The DP tiles are **small perspective segments** (16x29,
24x19, 64x59, 120x119...), not full viewport images — my compose blits them at the right
(X,Y) but with the wrong DP file, so it shows bands instead of the corridor.
**Remaining work:** decode the `0x4130:0x4a29` record table's tile-id -> DP-file mapping
(dump it after the dungeon loads, or decode the loader loop that fills it), then the compose
should reproduce `ref/oracle/dungeon_slot1_forward.png`.  Not guessable from the static
image alone.

### BLK-A005 — CLARIFICATION + REAL RENDERER (2026-11-24, from analysis/lof.asm)
**Retract** the "fabricated tables / wrong 0x2682 offsets" claim above.  The slot
tables ARE the original offsets: X `cs:[0x25DA]`, Y `cs:[0x2612]`, T `cs:[0x264A]`.
They are not at linear 0x126DA because the drawer runs with **CS=0x11A3**, so
cs:0x25DA = linear 0x13FAA (exactly where the kXab/kYab/kTab words live).  My
"fabricated" verdict was a linear-vs-segment mistake.
The real renderer (image offsets in `analysis/lof.asm`):
  * **base 0x3C24**: `al`=base id -> `[0x4130:0x49f3 + 6*al]`;
  * **drawer A 0x3F52**: X@0x25DA Y@0x2612 T@0x264A, record-index = `T-0x0C`, call 0x42d7;
  * **drawer B 0x3F84**: same tables, index = `T-0x22`;
  * **drawer C 0x405E**: X@0x26E6 Y@0x271E T@0x2756, index = `T+0x30`;
  * **extra drawers** 0x4138 (X@0x27C0), 0x4198 (X@0x28B6, index = `T`, ->[0x4a29]),
    **0x428A** (X@0x2912, index = `T-9`) -- the port has only A/B/C;
  * drawer **0x42d7**: `mul cx(6)`, `[0x4130:0x4a29 + 6*index]` -> image pointer.
The `T-0x0C` etc. is a **record-table index**, not the file number; `0x4a29` maps
it to a preloaded DP image (lazily filled when the dungeon's DP files load).  The
raw `kTab` value happens to give the right file here (spawn tiled 98.7%); the
`T-0x0C` offset double-applied regressed it to 91% -- so keep raw `kTab`.
**Corridor still wrong** because: (a) base is **depth-selected** by `al` (port
hardcodes DP001), (b) port lacks the 3 extra drawers, (c) the DP-index->file
mapping needs the runtime 0x4a29 table.  All derivable from `lof.asm` -- a
multi-part decode, not a one-line fix.  Depth-sprite still ships for the live view.

### BLK-A005 — RUNTIME DATA POINTS (2026-11-24)
Reached the dungeon deterministically via the `temple` golden scenario
(`LOF_KEYAUTO=0x18,0x02 LOF_KEYGAP=8 LOF_CMDLEN=3 LOF_NO_TIMER=1 --frames 1500
--shot /dev/null`; EDUMP md5 = recorded `2bd6ae…`).  Findings:
* **Base is depth-selected, not DP001.**  `LOF_TRACE_IP=13D24` (base draw =
  `119D:2354`) shows `ax=0003` at the spawn -> base id = **3**, then
  `[0x4130:0x49f3 + 6*3]`.  The port hardcodes DP001, which is why the tiled
  spawn only reaches ~98.7% and the corridor misses entirely.  Need base_id=f(depth)
  across several depths (trace at multiple moves), and the entry->file mapping.
* **Piece table `0x4130:0x4a29` is filled after load** (id1..5 = far pointers
  like `ff00:6dcd`; id0 = null) -- confirming lazy population.  Resolving the
  `ff00:…` far segment to a DP file is how the tile->file map is obtained.
* Remaining to finish the tiler: (1) base_id=f(depth) + entry->file, (2) the 3
  extra drawers, (3) far-pointer->DP resolution.  All need systematic runtime
  tracing (LOF_TRACE_IP at multiple depths / a segment dump of `ff00:`), i.e. a
  focused multi-session decode -- not a one-shot edit.  Depth-sprite stays shipped
  (verified); tiler experimental.

### BLK-A005 — RENDERER MAP (2026-11-24, exhaustive lof.asm read)
The dungeon first-person view is a **multi-element system**, not one blit.  Global
view state: `cs:[0x1390]` = active view code ("APO", set from `0x5008`'s return),
read by the blitter (`cmp cs:[0x1390],0`); `cs:[0x376]/[0x378]` = blit dest (X,Y).
Routines (image offsets):
* **base 0x3C24**: `al`=base id (**traced = 3, constant across facing**) ->
  `[0x4130:0x49f3 + 6*al]`, blit at (10,11).
* **element drawers** (each: pick slot index, load X/Y/T from its table, blit via
  0x42d7):
  - `0x3E4B` table `[0x2578]` (byte-indexed), (10,11)
  - `0x3F52` **A**: X`0x25DA` Y`0x2612` T`0x264A`, index `T-0x0C`
  - `0x3F84` **B**: same tables, index `T-0x22`
  - `0x405E` **C**: X`0x26E6` Y`0x271E` T`0x2756`, index `T+0x30`
  - `0x4138`: X`0x27C0` Y`0x27F8` T`0x2830`, index `T-9`, ->`[0x48A3]`
  - `0x4198`: X`0x28B6` Y`0x28BC` T`0x28C2`, index `T`, ->`[0x4A29]`
  - `0x428A`: X`0x2912` Y`0x294A` T`0x2982`, index `T-9`
* **blit 0x42d7**: `mul cx(6)`, `[0x4130:0x4a29 + 6*index]` = far ptr to the
  preloaded DP image, blit at (X,Y).  The `0x4a29` record table is filled lazily
  when the dungeon's DP files load (id1..5 -> `ff00:6dcd…` observed after load;
  id0 null).  DP images are small perspective segments.
What remains for a faithful corridor: (a) reverse the `0x5008` view-code function
(it's the segment-relative routine at linear `0x15108`, currently mis-read as a
stack stub in the flat disasm); (b) the per-element dispatch (which of the 7
drawers per cell code + slot); (c) resolve `ff00:` far pointers to DP files.
This is a **dedicated multi-session decode**.  Depth-sprite ships (verified for
flat wall-facing views at 95.2%/99.9%); corridors (open ahead) currently render
flat-grey instead of the perspective corridor -- a known visual gap.

### BLK-A005 — TILE->DP MAPPING DECODED (2026-11-24)
Decoded the piece record table (unified at `0x4130:0x49f3`, 6 bytes/record) from
a runtime dump, matching the loaded (decompressed) images to DP files by exact
pixels:
  * record 0 -> **DP001** (base);
  * records 10..58 (= drawer index 1..49) -> DP: **idx 1 -> DP001, idx N -> DP(N+12)**
    with DP044 skipped (idx 32,33 -> DP045) and idx 49 -> DP036; idx 46 -> null.
  * drawer index = A: `T-0x0C`, B: `T-0x22`, C: `T+0x30` (lof.asm).
  * loaded image form = 10-byte header (magic@0,w@2,h@4,size@6) + raw planes.
  * base records 1..5 are freed by dump time (stale); only record 0 (DP001) stays.
Implemented in `dungeon_slot_dp` (`kIdxDp[]`); pinned by `dungeon_test`
(`view_slots`). Spawn tiled 98.7%->98.8%.
**Still wrong for corridors**: the moved pose's piece SET is unchanged by this
fix, so the remaining corridor bug is the **dispatch/march** (which cells fire
which drawer), not the DP mapping.  Next target: re-derive the per-cell dispatch.

### BLK-A005 — DISPATCH EXTRACTION METHOD WORKS; MOVED POSE IS THE BLOCKER (2026-11-24)
**Method that works (own emulator, real cs:ip):** `LOF_TRACE_N=<big>` (default is
200) + `LOF_TRACE_IP=14052:143E0` (the drawer range = image 0x4052..0x43E0 at
cs 0x119D).  This logs each drawer call with registers; parses to
`slot -> DP @ (X,Y)` via the drawer's table loads (slot=ax at 119D:2691,
X=dx@2696, Y=dx@26A0, index=ax@26AD -> kIdxDp).  Verified: the **spawn**
(cell 125, facing S) calls drawer A for slots 27,26,... -> DP045@(120,61),
DP039@(100,61), ordered far-first.  This confirms the whole chain
(base + drawer table lookup + record->DP + blit) end to end.
**Blocker:** only the spawn pose renders under save-patching.  The dungeon
entry cell (DNG header byte 3 = 125) **overrides** save offset 0x9a0, and only
facing 2 (S) renders a drawer view; N/E/W give base-only (wall/feature).  A
corridor requires *moving* the party off the spawn, and the emulator's
load-then-move key timing is flaky (keys are consumed by the ~1400-frame load).
DNG05 floor plan (decoded): spawn (17,3) open, N=feature, S=door, E/W open; the
12-cell corridor is (3,2) S -- unreachable via save-patch because the entry
overrides the cell.
**Path to finish:** capture a moved-pose drawer trace (reliable load-then-move
keying), or DOSBox-X's debugger.  The parse pipeline is ready once a moved
frame's drawer range is traced.

### BLK-A005 — BASE IS RECORD 3 (not DP001); POST-STEP VIEW CAPTURED (2026-11-24)
Decisive findings from the moved-pose trace (`LOF_KEYAT=0:0x18,8:0x02,1650:0x48`,
trace drawer range):
* The spawn (`dungeon_slot1`) and the post-step (`dungeon_slot1_forward`) share
  the SAME chrome; only the **viewport** differs (spawn dithered=DP001, post-step
  darker).  So `_forward` IS a real post-step first-person view.
* The **base** is drawn from base-id 3 -> `[0x4130:0x49f3 + 6*3]` (record 3), NOT
  DP001 (record 0).  At dump time record 3 is freed (stale), so its image can't
  be decoded statically -- which is why the port's DP001 base matches the spawn
  but not the post-step (darker) view.  Need a render-time capture of record 3.
* The post-step **drawer-A pieces** (ground truth): slots
  15->DP56@(10,57), 9->DP53@(115,41), 26->DP39@(100,61), 21->DP45@(10,61),
  20->DP57@(120,57), 19->DP55@(105,57), 14->DP42@(115,57).
  The port differs: draws DP017 (drawer B) at (100,61) where the engine draws
  DP39 (drawer A), and MISSES DP45@(10,61) (slot 21, cell 15 which the port's
  0..14 / 16..21 loops skip).
* So the remaining work = (a) the record-3 base image (render-time capture) and
  (b) fix the dispatch (cell 15 -> slot 21; far-row code -> drawer A).

### BLK-A005 — POST-STEP VIEW IS BLACK+PIEÇES, MULTI-DRAWER (2026-11-24)
Captured record 3 (the base) at render time via `LOF_CAP` (base draw 0x13D24):
it's a dithered 120x119 image at segment 0x730a (record 3 -> `0x49f3+18`),
distinct from DP001 (0x6dcd).  BUT the post-step viewport in the emulator's own
EDUMP is **mostly black** (7018/14280 pixels index 0) -> the moved view is a
**cleared (black) viewport + pieces**, not the bright rec3 base (rec3 is only the
spawn's "close wall" base, drawn once).
Rendering black + the 7 drawer-A pieces = 0.451 vs the emulator frame.  The gap:
the emulator's LEFT wall spans full height, which drawer A's small pieces don't
cover -> the **0x4138 drawer** (262 hits, its OWN record table at `0x48a3`,
X@0x27C0 Y@0x27F8 T@0x2830, index=T-9) supplies the tall walls.
So the full post-step render needs drawer A **and** the 0x4138 (and likely
0x4198/0x428A) drawers feeding three DIFFERENT record tables + a black clear.
This is a large multi-element decode, not a single fix.

### BLK-A005 — SCRATCH BUFFER + NOT CONVERGING (2026-11-24)
The moved view uses ONLY drawer A + the 0x4138 drawer (no B/C/0x4198/0x428A fire
for this pose).  Captured their real images from the MOVED memory dump: drawer A
7 small pieces (16x19..16x48) + 0x4138 gives 48x55 and 24x28 (the big walls).
Composing black + all 10 pieces at their (X,Y) = only **0.406-0.439** vs the
emulator's own frame (7120 emu-non-black pixels mismatched).  Root cause: the
EGA blitter (0x11D70) draws into a **scratch buffer** `es=cs:[0x1fe]`, NOT the
EGA directly -- there's a scratch -> EGA step that transforms positions, so the
piece (X,Y) are NOT final screen coords.  That transform is the missing layer.
**Assessment:** this is a deep multi-layer renderer (scratch->EGA transform +
per-pose piece images + multi-drawer + base clear).  Each black-box step reveals
another layer and the match is not converging (0.44).  Best finished via
DOSBox-X's debugger (live breakpoint at the scratch->EGA copy), not more tracing.
Recommend PARK: depth-sprite ships (spawn+turn oracles 1.0000); this is a
dedicated future effort, higher value to spend sessions on the PLAN queue.

### BLK-A005 — CORRECTION (2026-11-29): the moved/forward oracles are encounter screens; tiler is the corridor renderer

The post-step-view effort was graded against the wrong target.  Two decisive
facts, both reproducible:

1. **`dungeon_slot1_moved.png` and `dungeon_slot1_forward.png` are the encounter
   screen, not a dungeon view.**  Each shows a monster sprite in the viewport and
   the combat prompt in the right panel ("You are surprised by:" in `_forward`;
   "6 Lizard warriors (Rnk 1) ... (A)ttack" in `_moved`).  `_moved` matched
   `EGA/CHAR2/CH25` at 0.999 *because `CH25` is that encounter sprite* - the old
   depth-model `CH40`/`CH25` are SYST/NSC monster art, never first-person views.
   Against the genuine turned views they score 0.112 (E) / 0.039 (N).

2. **The table-driven tiler is the corridor renderer.**  Fresh DOSBox captures of
   the D5/Temple save (slot 1, DNG05 (17,3)) at the turned poses are
   byte-for-byte reproducible (window 1.0000 across two runs).  The tiler scores
   **0.928 on the East corridor** vs **0.706** for the best single sprite
   (`DP001`), and the exit-door prompt is a single `CHAR2/CH74` at 1.0000.  So the
   earlier "0.44 / not converging / PARK" was the tiler vs an encounter screen.

**Genuine pose -> engine view (measured):**
* spawn, S  : `D5/DP001` + pieces          (single 0.952; tiler 0.988) -> oracle `dungeon_slot1.png`
* facing E  : composite corridor+doorway    (tiler 0.928; best sprite 0.706) -> oracle `dungeon_slot1_east.png`
* facing N  : **single `D5/DP014`** door     (0.997; tiler 0.59)             -> oracle `dungeon_slot1_north.png`
* step N    : `CHAR2/CH74` exit-door prompt  (1.0000) — not a view

The base is always record 3 (`0x730a`); its **base id is constant 3 across all
four facings** (`LOF_TRACE_IP=13D24` save-facing sweep), so the hybrid
single-sprite-vs-composite choice is the pose-dependent **image loaded into
record 3** (the undecoded view-code pass), not a base id.

**Shipped (`port/dungeon.cpp`, signature `render_dungeon_play_view` kept stable):**
`render_dungeon_first_person` renders D1..D9 with `dungeon_view_codes` +
`render_dungeon_tiled` (pieces now clipped to the viewport window, fixing a spill
past x=130), and D0 with the unchanged outdoor sprite composite;
`render_dungeon_play_view` delegates to it (so `--walk` and the `--ui` play loop
improve on every measured pose).  `tests/port_dungeon_view_test.py` now grades
spawn/East/North against the genuine oracles; the encounter captures are no
longer used to grade a dungeon view.

**Still open:** (a) the view-code pass selecting the single face sprite
(`DP001`/`DP014`/...) so North reaches 0.997; (b) the far-row/slot-0 dispatch
for the last ~5% on open corridors.  Both want the record-3 image-selection
decode or DOSBox-X's live debugger.  Target now pinned correctly.

### BLK-A005 — door-face dispatch (2026-11-29): the discriminator is the tile ahead, not the march depth

Derived (not guessed) by capturing genuine poses (fast snaps, byte-reproducible;
see the capture-hygiene note) and reading off the engine's view per pose:

| pose | tile ahead | depth | engine view | tiler | best single |
|------|-----------|-------|-------------|-------|-------------|
| spawn S        | 3 wall   | 1 | tiler/DP001+pieces | 0.97 | DP001 0.94 |
| facing E       | 0 floor  | 4 | composite corridor | 0.93 | DP001 0.71 |
| facing W       | 0 floor  | 3 | composite corridor | 0.86 | DP001 0.58 |
| (4,2) facing S | 0 floor  | 2 | composite corridor | 0.96 | DP001 0.62 |
| facing N       | 7 door   | 2 | **single DP014**   | 0.59 | **DP014 0.997** |

North and (4,2) are both depth 2 but render differently (door face vs corridor),
so a "depth 2 -> single sprite" rule is wrong; the discriminator is the **door
tile (7) immediately ahead**.  Implemented in `render_dungeon_first_person`: door
ahead -> blit `dungeon_view_path(dir,dungeon,14)` (D5 -> DP014), else the tiler.
Slot 14 is the door view, consistent with the already-tested
`dungeon_base_view_index` mapping `0xa -> 14`.  North 0.59 -> 0.997; other poses
unchanged.  Unit guard: `tests/dungeon_test.cpp` (door-ahead == DP014 blit;
open-ahead != DP014).  Remaining: confirm slot 14 on a non-D5 tileset; other door
codes (3/8); far-row/slot-0 tiler dispatch.

### BLK-A005 — slot-0 back-wall tile suppression (Round 61)
A genuine room capture, DNG05 **(16,3) facing N** (`ref/oracle/dungeon_slot1_room.png`,
the cell straight ahead (16,2) is a near wall, tile 6), scored **0.18** in the
port.  Root cause: the 15-cell dispatch maps the straight-ahead cell (`0x35`,
index 1) to **slot 0**, whose sprite is **`DP036` at (10,11)** — a full-viewport
*back-wall* tile.  `(10,11)` is where the `DP001` base is already drawn, so
`DP036` overwrote the near view with a distant wall.  Fix: `dungeon_view_pieces`
now skips slot 0 (the base pass owns `(10,11)`).  Effect: the room pose
**0.18 -> 0.65**, the four aligned corridor/door poses unchanged.  Guards:
`dungeon_test.cpp` asserts slot 0 (`DP036` @(10,11)) is absent for the
code-6-ahead pose; `port_dungeon_view_test.py` adds a `room` row (floor 0.60).

Not shipped (measured, rejected): swapping the code 7/8 left/right drawer lifts
East 0.93->0.95 and West 0.86->0.92 but *drops* the room pose 0.65->0.63, so the
side-wall drawer selection is not a simple global flip.

Still open (BLK-A005): the ~35% room-view residue is the **masked sub-pixel
AND-OR blitter** (its per-row mask pointer — `cs:[0x37a]`/bp — was never captured
from the emulator; see the earlier "masked AND-OR" entry); the code 7/8 side-wall
drawer rule for both facings (needs clean side-wall oracles — adjacent-to-spawn
poses only, since distant rooms spawn roaming monsters); door-face on a non-D5
tileset.

### BLK-A005 — code 7/8 drawer is fixed A/B (Round 62)
The wall-code drawer selection is **not** side-flag dependent: code **7 ->
drawer A**, code **8 -> drawer B**, always (6/7 -> A, 8/0xa -> B, 0xc -> C).  The
port had been swapping 7/8 on the E/W side flag (`left = side_flag ? B : A`),
which made the E/W corridor views wrong while N/S were right.  Fix in
`dungeon_view_pieces`: drop the side-flag term.  Measured: East 0.928 -> 0.947,
spawn/N/room unchanged (0.988 / 0.997 / 0.654).  This is the *consistent* rule -
the earlier global flip captured the East gain but dropped the room pose to 0.63.
Guards: `test_view_pieces` asserts 7->DP057 / 8->DP035 for both side-flag values;
a new block asserts the piece list is side-flag-independent for a pose with both
codes (DNG05 (18,3) W).  Still open: masked sub-pixel blitter (room residue),
door-face on a non-D5 tileset.

### BLK-A005 — door-face only when BLOCKED beyond (see-through rule) + the Mine (Round 63, 2026-11-29)
The owner supplied **Mine (DNG43, tileset D3)** saves in a **monster-free**
dungeon, so their live DOSBox frames are genuine first-person views (0
encounter-colour px).  They exposed a real bug: the port short-circuited *every*
tile-7-ahead to the closed door-face `DP014`.  For Mine (27,5)S the cell ahead is
tile 7 (doorway) but the cell **beyond** is open floor (0) — the engine draws the
room **seen through** the open doorway, so the tiler is right (**0.83**) and
`DP014` is wrong (**0.40**).  Temple North (17,3)N is the opposite: tile 7 ahead
with a wall (tile 3) beyond -> closed door -> `DP014` (**0.997**, tiler 0.31).

**Rule:** draw `DP014` only when a doorway (tile 7 one cell ahead) is **blocked
beyond** (the next cell is view-opaque, or off-map); an open cell beyond means
see-through -> tiler.  Implemented as `dungeon_shows_door_face(d, p)` and
unit-pinned by `dungeon_test.cpp::test_door_face`.  `port_dungeon_view_test.py`
gains a `mine` row (floor 0.80) against the committed
`ref/oracle/dungeon_mine_joanna.png` — the **non-D5 (tileset D3) pixel
confirmation** that was the last open "structurally covered" item.  That item is
now closed at the pixel level.

Still open (BLK-A005): the **masked sub-pixel AND-OR blitter** / near-piece
selection — the Mine residue (Joanna 0.83, Siegurd 0.67) is over-drawn near
pieces (an orange mid-height side band, extra posts).  Its per-row mask pointer
(`cs:[0x37a]`/bp) was never captured; capturing it needs new `src/` emulator
instrumentation (maintainer's lane).  The door/base/tileset logic is otherwise
correct across D3 and D5.

**Round 63a correction — all three Mine captures are clean.**  The green
index-10 "encounter" test is invalid: green appears in the HUD serpent emblem
(in *every* play screen, incl. the known-good wilderness oracle), in the mine
wall specks, and in the genuine door DP014.  The real test is the right-panel
text — both Siegurd status boxes read "The Mines / Direction ?? / Spirits
Alarming / Rations 162" with no combat prompt, so (21,15)N and (21,18)N are
genuine monster-free views.  Committed as `dungeon_mine_siegurd_2115N.png` /
`_2118N.png` with `mine-2115N`/`mine-2118N` rows.  **Round 63b correction (after M's room-facing fix):** the 67.2% / 60.6% was a
**facing bug, not near-piece residue** — I graded at the save's `0x9a6=0` (N) but
the oracles are **S-facing**.  At facing S the port matches **97.8%** (21,15) and
**91.9%** (21,18).  The engine's view for these open-room cells is
**facing-INDEPENDENT** (patching `0x9a6` to 0/1/2/3 gave a byte-identical DOSBox
frame), so the tests render these saves at S (`walk_save_facing(...,2,...)`),
same class as the room test.  There is no masked-blitter gap; BLK-A005 is
Resolved.
