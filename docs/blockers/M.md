# BLOCKERS — area M (shared / engine)

> **Area M is the old "lane M"** (domain label). The project is now a single lane
> (see `docs/WORKSTREAMS.md`); the A/B/M letters survive as area labels so the
> history stays transparent. Area M also owns the shared/serial code.

Add new entries here. The **mutable fields — `Status`,
`Priority`, `Dependencies` — are cross-editable**: anyone may edit them (and the
summary row) in *any* area's file; only an entry's *body* (title, description, ID)
is area-owned. Convention, ID rules and the priority/field definitions are in the
hub: [`../BLOCKERS.md`](../BLOCKERS.md). IDs are `BLK-M<nnn>`, numbered from
`001`.

Area M covers the shared, serial code (`src/*` emulator, `port/lof.cpp`,
`port/gfx.*`, `port/font.*`, `port/data.*`, `port/screens.*`) and any cross-area
work.

## Summary

| ID | Blocked lane | Responsible | Priority | Status | Depends on |
|----|--------------|-------------|----------|--------|------------|
| BLK-M001 | M (maintainer) | Maintainer | Medium | Resolved | — |
| BLK-M002 | M (maintainer) | Maintainer | Low | **Open — maintainer research, NOT external**: both residues (status-block value drawer; which `+0x18` value selects the gender-variant profession table) are derivable by further disassembly/oracle work | — |
| BLK-M003 | M (maintainer) | Maintainer | Medium | **Open — maintainer research**: the producer of `es:[0x259]` (encounter-group index) and the NSC0n selection roll are not located statically; needs a runtime `LOF_WATCH` trace | — |

---

## BLK-M001 — Engine font glyphs are an unidentified bold/double-struck transform

- **Blocked lane:** M (maintainer)
- **Responsible:** Maintainer
- **Priority:** Medium
- **Status:** Resolved
- **Dependencies:** —

**Description (original premise).** The menu/town/panel glyphs the engine blits
were believed not to byte-match the `CHR1`/`CHR2` strip cells — a residual when
sliding a rendered `(P)ick-pocket` against the oracle, and a "bold,
double-struck" greeting glyph with no exact match in `CHR1`, `CHR2`, `MENU`,
`MSCR`, `LOF.EXE` or `VOR.EXE` — implying the engine applied an extra
weighting/duplication step.

**Resolution — the premise was wrong; there is no transform.** The engine blits
the `EGA/UP/CHR1`/`CHR2` cells **directly** (left 6 columns, 6-px advance), and
the drop-in already does exactly that. Verified by pixel-matching the DOSBox
oracle: every glyph of `Welcome, hardy` / `adventurers!` / `(P)ick-pocket` … /
`(C)ontinue` equals the `CHR1` cell `glyph_cell()` selects (all 10 menu strings
exact), and the *analysis emulator's* glyph **shapes** are byte-identical to the
oracle capture (only its palette differs — the separate emulator-palette issue).
The "double-struck" appearance is simply CHR1's real 2-px stems (e.g. band-0
cell 22 `W` = `##.##` rows), not a transform.

The original residue came from the **wrong-palette era** (before `port/gfx.cpp`
used the standard EGA set, commit `7ca187c`): with the wrong palette the
anti-aliased-looking diff read as a font mismatch. With the correct palette the
port's menu text is pixel-exact and the play-screen status/panel text is exact.

**Guard.** `tests/port_menu_test.py` now pins the greeting / option-list /
`(C)ontinue` regions to zero diff, so a real font regression (mapping or advance)
fails the test. `AGENTS.md`'s "Known font-rendering gap" section is rewritten as
resolved.

---

## BLK-M002 — Character-sheet detail residue (status-block dashes, gender profession table)

- **Blocked lane:** M (maintainer)
- **Responsible:** Maintainer
- **Priority:** Low
- **Status:** Open
- **Dependencies:** —

The `lof --charsheet` screen (`port/lof.cpp`, `compose_charsheet_screen`) now
matches `ref/oracle/charsheet.png` at **0.9960** whole-screen with the class
portrait and the **entire 3x2 party grid pixel-exact**
(`tests/port_charsheet_test.py`). Two small residues remain, neither affecting
gameplay:

1. **Spirits/Rations value dashes (char-sheet-specific, ~135 px).** The
   character sheet's location/status box (green, index 8) draws the
   `Spirits  `/`Rations  ` labels but the *values* are not reproduced. The
   oracle shows a handful of index-4 (dark-red) 2-px specks at y≈182
   (x≈74,84–87,108–109,124–129) that do **not** form a readable string and are
   in a palette index (4) the sheet uses nowhere else for text — most likely
   DOSBox-capture noise (compare the index-6 specks in the stat panel below),
   not an engine draw. The status-block value drawer for the char-sheet's
   "placeholder" branch has not been decoded; the specks are omitted rather than
   guessed.

2. **Gender-variant profession table — premise corrected 2026-11-24.** The
   `record[+0x18]` field is the **class flag (1 = PC, 2 = big monster)**
   (`char.h kSnsClass4c = 0x4c`), NOT a sex selector — so the earlier
   "gender table indexed by +0x18" claim is wrong. The char sheet copies the
   whole record (`0x2676e`, `repne movsw 0xcd` words) and the profession-string
   selector is the real **sex** field (the port has `sex_names()` /
   `gender_profession_names()` already, unused on the sheet). Which sex value
   keys the gender-variant table is still unverified; the port draws the plain
   `profession_names()` (matches the male Decker oracle and the party grid). Do
   NOT wire a guessed selector — needs a female-character oracle to confirm.

**Resolved (2026-11-24) — party-grid proportional gauges.** The earlier report
that the grid carried a ~480 px mismatch is fixed. `draw_party_grid` now draws
the engine's **two** gauges under the "HT"/"HP" labels, both colour 15 (pale
green under the sheet palette):
  * the **upper** bar (rows `y+18..20`) fills `hp_cur*50/hp_max` px — a full-HP
    slot is 50 px, a 9/11-HP slot 40 px (= `9*50/11`, integer division);
  * the **lower** bar (rows `y+22..24`) fills `mp_cur*50/mp_max` px and is drawn
    **only when the character has magic** (`+0x68` max > 0).
Both gauges are derived from `ref/oracle/charsheet.png`: the six slots match
**0 diff**, and the shared `ref/oracle/house.png` grid stays pixel-exact
(`tests/port_building_test.py`). This also corrects the town/building grids.

The remaining stat-panel residue (~74 px) is sparse index-6 (brown) specks in
the DOSBox capture on a few label glyphs — the port's green label colour is
consistent with the rest of each glyph, so these are capture noise, not an
engine draw.

The dynamic time-of-day line also differs (the GAME2 save says "Evening", the
oracle was captured at "Midnight!") — that is correct save-derived behaviour, not
a blocker (same as the play screen).

## BLK-M003 — Outdoor wandering-encounter spawn producer not located

- **Blocked lane:** M (maintainer)
- **Responsible:** Maintainer
- **Priority:** Medium
- **Status:** Open
- **Dependencies:** —

**Description.** P-4's only remaining item is the outdoor random encounter: as
the party walks the wilderness the engine advances the map clock and (per
`docs/notes-clock.md`) spawns wandering groups from `SYST\NSC0%ld` (image
`0x44e73`, ds `0x8653`).  The consumer reads the group index from
`es:[bx+0x259]` (notes-clock.md, update 2026-11-26), but the **producer** — the
code that writes `es:[0x259]` (the RNG-seeded "which group, when" roll) — and the
NSC0n selection roll have **not been located**.  The `SYST\NSC0%ld` format string
has no direct `mov ax,<ds>`/`push` reference (it is likely computed at run time),
so static string-ref navigation does not reach the routine.

**What would unblock it.** A runtime trace: drive the emulator into the
wilderness (the slot-2 save is `DNGS/DNG10`) and move; `LOF_WATCH` on the cell
`[0x259]` (or its segment) to catch the writing `cs:ip`, then transcribe the roll
(`rand` seed from the INT 1Ah clock, the per-step/per-tick chance, the NSC0n
index selection).  The clock tick itself is modelled (`world_tick()`); only the
spawn roll is missing.  Because the seed is the BIOS timer the encounter is
non-deterministic, so the port can reproduce the *mechanism*, not a fixed
sequence.  (Town-exit + overworld movement themselves are DONE — `--walk` moves
the party in `DNGS/DNG10`.)

**Progress 2026-11-30 (runtime trace DONE).** `ds`=**0x4C92** (DGROUP, constant).
The data-segment globals `[0xaf4a]/[0xaf4e]/[0xb032]/[0xb036]/[0xb038]` all hold
**0x468E** (the runtime-allocated data segment). The encounter-slot table is at
**`0x468E:0x259`**, 3 records × 0x48 (the consumer `0x1D383`/`0x1D428` does
`bx=slot*0x48; al=es:[bx+0x259]` = the group index). A `LOF_WATCH` on
`0x46B39..0x46C11` during a walk caught the **fill routine at runtime cs 0x313F,
image ≈ `0x27980`** — it writes group→`+0` (`es:[si+0x259]=al` at image
`0x27A6A`), count→`+0x04`, a derived byte (`100*hp/(src+0x2c<<3)`)→`+0x03`, an
HP word→`+0x09`, etc., reading group indices from a stack array built from a
caller-supplied monster table (`[bp+di-0x31]`, 18×6), filling only slots
`< es:[0x4615]`. **Still open:** whether this fill is the *random* spawn or a
map-fixed encounter (it ran once in the walk), the INT-1Ah-seeded roll that
decides *when*, and the NSC0n selection — i.e. the **caller** of this fill
routine (its `push bp;mov bp,sp` prologue is not in `[0x27700,0x27A40]`, so it
starts earlier or is a far entry). The distributed *pacing* confirmation stays
OT-006 (owner-deferred).

**Progress 2026-11-30 (deeper decode — encounter machinery mapped).** Using the
1 MB `LOF_DUMP` (image↔linear is NOT one offset — multi-segment EXE; disassemble
at *linear* addresses) plus `LOF_I21`:
- **Encounter table** = `0x468E:0x259`, 3 records × 0x48 (group `+0`, count
  `+0x04`, a derived byte `+0x03`, HP word `+0x09`, …).
- **Fill routine** entry = `cs 0x313F, ip 0x63DA` (linear `0x377CA`): allocs 0x140
  stack, inits an 18-entry table to `0xFF`, fills slots 0..2 from a caller table.
- **Three direct callers** (`lcall 0x313f,0x63da`): **A** @ linear `0x28061`
  (arg 0; gates on `es:[bx+0x1b]==4` (profession), `es:[bx+0x1f]<=3`,
  `es:[bx+0x17]>=2` (level), `es:[0xafc4]:[0x258]!=0`); **B** @ `0x2A0BC` (arg 1;
  per-member `0x2b93:0x46`+`0x313f:0xde2`, then fill, then `0x313f:0x6c24`);
  **C** @ `0x2A2DC` (arg 1; matches `es:[0xafc8]:[0x4612]` against a dword table
  `es:[bx+0x3dea]/[0x3dec]` in `[0xafe6]`, clearing hits to `0xFFFF`, then fill).
- **The spawn reads `SYST\NSC00`** at instr **6,850,039** (`LOF_I21`), building the
  name in buffer `0x468e:0x408a` and opening via `119D:2BF5`; `SYST\SNSC` (the
  class table) is read at instr 13,606.
- **Message formatter** `cs 0x313F, ip 0x7860` (linear `0x38C50`) formats the
  encounter text into `0x468e:0x408a` (via `0x3f1e:0x1bde`) and prints it (via
  `0x119d:0x16a8`).
- **Tooling note:** `LOF_WATCH` reports `ip` *after* the instruction (the group
  write shows `313F:677F` but is really `313F:677A`).

**Remaining (why "completion" is still open):** the per-tick chance / `rand`
seed use and the *timer* that invokes the encounter routines — callers B/C's
routine (`29E3:0008`) and A's (`2806:0001`) have **no direct/near call sites and
no static far-pointer table entry**, i.e. they are dispatched through a
**runtime-computed far call** that static dump analysis cannot follow; the
`LOF_TRACE_BT` frame chain at the fill was unreliable (return IP landed
mid-instruction). Closing needs a careful runtime stack trace at `29E3:0008`
(capture `ss:sp` at entry). Pacing stays OT-006.  A first such entry-stack trace (`LOF_TRACE_IP=0x29E38`) caught the chain in flight: the running routine returns to **`313F:1386`**, and the frame chain is `3A8D:0B49 ← 3F1E:00B4` — so the encounter driver is reached via `3F1E:00B4 → 3A8D:0B49 → 313F:1386 → (cs 0x1DAF encounter routine)`. Following `313F:1386` and `3A8D:0B49` upward is the concrete next step to reach the per-tick roll/timer.  **UPDATE 2026-11-30 (trigger decoded — it is NOT RNG).**  The encounter trigger is the flag **`es:[0xb084]:0x79f4`** (states 1 = encounter pending, 2 = next state; companion word `0x79f6`).  Writers: `0x1DF39` and `0x39CDE` set `=1`, gated on a **tile event code `[bp+8]==0x63` (99)** (writer 2 also gates on a profession bitmask `es:[bx+0xfd8] & (1<<profession)`); `0x35B8C` sets `=2`; several `mov es:[0x79f4],ax` transitions (`0x2cb44/0x32257/0x33521/0x35cfb/0x36154`).  **None of these routines calls an RNG**, and the MS-C LCG constants (`0x343FD`/`0x269EC3`) are **absent from the whole walk dump** — so the encounter is **map-event / state-driven (tile codes + party gating)**, *not* a blind per-step `rand` roll (this corrects the earlier RNG hypothesis in `notes-clock.md`).  The driver `cs 0x313F start 0x3232C` (returns to `313F:1386`) reads `[0x79f4]==1/2` and dispatches the setup; writer-`=2`'s routine (`0x35B4C`) calls it directly (`0x3232C`).  **So the real remaining work is the DNG event-code vocabulary (`[bp+8]` values 99/68/…) and the `[0x79f4]` state machine — both decodable from the map data, not an opaque RNG.**

**Owner clarification 2026-11-30 (reframes scope).**  The wandering encounters are **grey figures placed on the map at load / on entering a new dungeon level** (wilderness = a dungeon), **not saved** (re-rolled on each save+load), placed **semi-randomly** with some **fixed-encounter areas**.  They then **move** (can't pass doors, obstacle-bound).  So the `[0x79f4]` flag decoded above is the **resolution** (party steps onto a figure -> encounter screen), **not** the spawn.  

**P-33 spawn progress 2026-11-30 (placement located).**  During a map **load** the MS-C RNG (**`cs 0x3F1E ip 0x1DEC`**, linear 0x40FCC; returns `(seed>>16)&0x7FFF`) is called **200×**, all through a seeded wrapper **`cs 0x3A8D ip 0x2F6A`** (linear 0x3D83A; `rand_range(seed)` = `lcall 0x3f1e:0x1dec` then `0x3f1e:0x1f32`).  The 8 load-time call sites are all in **cs 0x313F** (offsets 0x7F3..0xCE0; main = `313F:08B1`, 95 calls).  The map-load init routine (**linear 0x319FE, `313F:060E`**, alloc 0x74) first clears the **per-cell tables** for all **1296 (36×36) cells**: `[0xb07e]:0x40fe[cell]` (byte) and `[0xb080]:0x5614/[0x5615][cell*2]` (2 bytes/cell = the wandering-monster map), setting `[0x5614]=1` where the cell's object code `[0xb068]:0x46d8[cell]==2`.  Then the **placement loop** (linear 0x31C92..0x31CC0): for each monster record (size **0x11a**, count `es:[0xb07c]:0x40da`), seed = `record[+0x2c]`, `value = rand_range(record[+0x2c])+1` (via `3a8d:2f6a`), stored as a dword at **`record[+0x9e]/[+0xa0]`** (the semi-random per-figure placement).  **Next (P-33):** decode the record layout (`+0x2c` seed range, `+0x9e` position→cell), the record count source (`0x40da`), and how `+0x9e` becomes the map cell the figure occupies.  This is the semi-random placement the owner described, and it IS RNG-seeded.

**P-33 DECODED + VERIFIED 2026-11-30.**  The per-cell monster map is `[0x468E:0x5614/0x5615]` (2 bytes/cell, 1296 cells): `[0x5615]`=1 = a grey figure occupies the cell.  On DNG10 the dump shows **23 figures**.  The **spawn records**: **25 slots**, size **0x11a**, at segment `0x5C92` offset `0x42CC` (base from the far ptr `[0x468E:0x54]:[0x468E:0x52]`; count `[0x468E:0x40da]`=25).  Per record: `+0x2c` seed (1..8), `+0x52` spawn count (**0 = inactive**), `+0x4a` chosen candidate cell, `+0xf8` = active cell (=`+0x4a`), `+0xfc` = rand index, `+0x9e` sub-value (8..48).  **Cell choice — CORRECTED 2026-11-30:** the cell is a **uniform random OPEN cell**: `rand_range(1296)` then RETRY while `es:[0xb068]:0x46d8[cell] != 0` (object code 0 = open), stored into the record template `[bp-0x5a]+0x4a` = `[bp-0x10]` (`0x320C5..0x320E4`); the 0x4e-byte template is copied into the record by `repne movsw` (`0x32131`), so `record[+0x4a]` = the random open cell and `record[+0xf8]` = `record[+0x4a]`.  **Verified:** all 23 placed cells have object code 0.  The earlier `rand_range(4)`->`+0xfc` (`0x31FB0`) is a **separate per-record value**, not the cell.  Guards that skip the random pick: record count `[0x40da] >= 0x24` (36), record type byte (`template+0`) `== 0x2d`, or an explicit cell arg `[bp+0xa]/[bp+0xc] != 0` -> a fixed/provided cell is used instead.  **Placement** (`0x331E8`): each active record (`+0x52>0`) sets `[0x468E:0x5615][cell +0xf8] = 1`.  **Verified:** the 23 active records' `+0xf8` **exactly equal** the 23 monster cells; the 2 inactive records (`+0x52=0`) are the only non-matches.  **Fixed encounters** (`cs 0x2F05`, `0x2F07D`): every cell with object code `[0x468E:0x46d8]==3` always gets a figure (the owner's "always an encounter" spots; object code 2 -> `[0x5614]=1`).  **Readers** of `[0x5615]` (`cmp ...0x5615,0`) at `0x332FD/0x3AC48/0x3CBB0/0x3D0EA/0x3D47A` = the movement / collision / display / step-on resolution (P-34 / P-35 / the `[0x79f4]` resolution).  **Remaining P-33 detail:** how the 4 candidate cells (`+0x4a`) are pre-selected from open cells (the outer placement), and the exact `+0x2c`/`+0x9e` semantics.  Core placement is decoded and pinned to real data.

**Reader/writer classification 2026-11-30 (scopes P-34/P-35).**  The 5 `cmp [0x5615],0` readers: **R1** `0x332D` = step-on/resolution (checks the party cell `[0x90]:0x3824`); **R2** `0x3A9D` = view/facing check (`al==7` + cell `[0x380E]`); **R3/R4/R5** `cs 0x3C9E/0x3D0C/0x3D45` = **DISPLAY (P-35)**: they iterate the cell table `[0xb106]:[bx+4]` and call display routines `0x119d:0x29ba` / `0x119d:0x2868` with `(cell+3)` when `[0x5614]` (object) or `[0x5615]` (monster) is set (the grey figures drawn on the map).  The extra `+0xf8` writers (`0x32AB0`, `0x332AB`) are just more **placement passes** (`+0x4a`->`+0xf8` with range/flag guards), not movement.  So **P-34 movement** updates the position elsewhere — candidates are the `[0x5615]=0` clears at `0x310BC`/`0x3295A` (move = clear old cell) + a per-turn updater; still to decode.  P-35 (display) is largely scoped: figures = `0x119d:0x29ba/0x2868(cell+3)`.

**P-34 movement — located + decoded 2026-11-30.**  The movement routine is at `cs 0x3313` (linear ~0x33000..0x331A0; store `record[+0xf8]` at `0x33195`; caught by watching rec1's `+0xf8` move 1038->1074 = +36 south at `313F:1DAA` during the walk).  Per turn a monster picks a **random direction** `rand_range(4)` — `0`=N (-36), `1`=E (+1), `2`=S (+36), `3`=W (-1) on the 36-wide grid — and the new cell = current + delta.  **Collision:** the target cell must be **reachable** (`es:[0xb08c]:0x3828 != 0`); its object code `es:[0x468E:0x46d8]` is checked — **doors (code 7 or 8) are blocked** while the door/open table (`[0xb060]:[0x37fe] -> [0xb08e]:[bx-0x644d]`) is non-zero; any other code passes.  If blocked it **retries** (up to `0xfa`=250 random directions); on success it stores the new cell at `record[+0xf8]`.  This matches the owner: random wander, blocked by walls and closed doors.  (clrA `0x310B9` = step-on resolution: clears the party cell `[0x3824]` + prints a message; clrB `0x32957` = clears a record's cell.)  The per-record counter `+0x4e` is bumped each move (re-init pick when it equals 4).  **Timing DECODED 2026-11-30:** the monster turn runs inside the party's per-action handler.  The main key-dispatch calls the step handler `lcall 0x3a8d:0xb24` on each movement key (main loop `0x1139A` -> returns to `0x1139F`); and **`0x3a8d:0xb24` is the SAME address as linear `0x3B3F4`** (seg:off aliasing).  That handler (`0x3B3F4`) calls party processing `0x3a9d0`; if it returns 0 it runs the **monster turn** `lcall 0x313f:0xf3c` (linear `0x3232C`), which loops all monsters and moves each (random direction + collision + store `+0xf8`).  So **monsters move once per party step (movement key)** -- party-action-driven, not a free-running timer.  Verified: rec1 moved 1038->1074 during the party's walk.  Remaining minor detail: the `+0x4e` per-record gate (whether a given monster moves every turn or periodically) and the door-open table `[0xb060]:[0x37fe] -> [0xb08e]`.

**P-35 display — DECODED 2026-11-30.**  The wandering figures (and map objects) are 8x8 EGA sprites **`EGA/UP/UP00..UP0A`**, a bank pointed to by records at `ds:0x48a1` (stride 6: `[0]`=filename offset, `[2]`=loaded segment `0x6492..0x6540`, `[4]`=mask), loaded by `0x119d:0x68c` (INT 21h open + read).  **`UP03` is the grey figure** (palette 7/8 grey + white); UP05/UP0A are coloured icons, UP02 a cyan dithered tile, UP00/UP01 are 64x28.  **Draw path:** R3/R4/R5 iterate the cell list `[0xb106]:[bx+4]` and call `0x119d:0x2868` / `0x119d:0x29ba(cell+3)`; each sets screen coords `cs:[0x376]`(X) / `cs:[0x378]`(Y) from the per-cell tables `cs:[0x27c0]`/`cs:[0x27f8]`, picks a sprite from `cs:[0x2830]` (index `(val-9)` -> UP00..UP0A), and blits via `0x119d:0x3a0` (EGA magic `0x1234`).  The blit computes EGA offset `Y*40 + (X>>3)` -> a **2D map/automap draw at pixel (X,Y)**, NOT the 3D viewport.  The `cell+3` argument selects the per-cell sprite value + screen position (via `0x15108` + the cs tables).  So the grey figures appear on the map/automap as 8x8 UPxx icons at their cell positions.

**Implementation 2026-11-30 — `port/monster.{h,cpp}`.**  The decoded spawn + movement model is now implemented as a self-contained module using `CombatRng` and the `Dungeon` tile map: `monster_can_spawn` (tile==0), `monster_can_enter` (walkable and not a door 7/8), `spawn_monsters` (uniform random tile-0 cell, retry-until-open), `move_monster` (random direction N/E/S/W via flat delta -36/+1/+36/-1, blocked by solid tiles and doors, retry <=250, store the new cell).  Pinned by `tests/monster_test.cpp` (wired into `make test`): every figure spawns on a tile-0 cell, a wandering figure never stands on a wall/door, an enclosed figure cannot move, and placement/movement are deterministic per seed; a real-DNG10 check spawns 25 figures on open cells.  **Still needed for full in-game integration:** (a) the spawn-record source (how the 25 records at `0x5C92:0x42CC` are built from `SYST/NSC0n`), and (b) the automap / 2D map view (P-19) where the UPxx figures are drawn (`0x119d:0x2868`/`0x29ba`).The spawn (semi-random placement at load) is now **P-33**, movement is **P-34**, display (grey figures) is **P-35**.  Decode the spawn by tracing a map **load** (not a walk): the placement uses the RNG the walk path does not.
