# P-16 — resource-sourcing audit (maintenance lane M; 2026-11-26)

Owner directive 2026-11-25 (PLAN P-16): every value the port renders or applies
must come from its **true origin** — either EXE code/DGROUP (transcribed, with a
documented image offset) or a data file (loaded from that file).  A wrongly
sourced resource is a fidelity bug even when the screen looks right (e.g. an EXE
DGROUP table treated as file data).

Method: enumerate each table / constant in `port/`, classify its origin, confirm
it is sourced from that origin; file a blocker for anything whose origin is not
proven (rather than let it stand as a hardcoded guess).

## Verdict of the subsystems audited so far — all correctly sourced

| Table / constant | Where | True origin | Verdict |
|---|---|---|---|
| item table (185×32) | `port/char_items.inc` | EXE image `0x42cec` — no data file carries it | OK · EXE-transcribed · regen `tools/spec.py --emit-items` |
| spell table (141×36) | `port/char_spells.inc` | EXE image `0x44430` | OK · regen `--emit-spells` |
| magic-point table (12×16) | `port/char_magic.inc` | EXE image `0x42748` | OK · regen `--emit-mp` |
| generation names | `port/char_names.inc` | EXE `0x41e28/0x41e4a/0x41e98/0x41f28`, `0x41d52`, `0x41dbe` | OK · regen `--emit-names` |
| school-base `kBase`(7) | `port/char.cpp` | EXE DGROUP `[0xaf62]:0xc0e` (captured runtime) | OK |
| capacity class `kClass`(12) | `port/char.cpp` | EXE cs jump table image `0x2A778` | OK |
| capacity `kCap`(7) | `port/char.cpp` | EXE `ds:0xc0f`, image `0x3D42F` | OK |
| magic-max `kMagicMax`(12×16) | `port/char.cpp` | EXE DGROUP `[0xaf70]:0xa38` (captured) | OK |
| speed-per-level `kSpeedPerLevel` | `port/char.cpp` | EXE DGROUP `[0xaf72]:0xc00` | OK |
| base-stat-per-level `kBaseStatPerLevel` | `port/char.cpp` | EXE DGROUP `[0xaf74]:0xb6c` | OK |
| **`training_cost` `kCost`(12)** | `port/char.cpp` | says "Measured from DOSBox" — but `verified == EXE table [0xaf68]:0xb7a` | **doc-fix** (Finding 1) |
| xp-per-damage `kXpPerDamage` | `port/combat.cpp` | EXE DGROUP `[0xafc6]:0xf37` | OK |
| EGA palette `kEgaAttr`(16) | `port/gfx.cpp` | the engine's programmed standard attribute set (`INT 10h AH=10h AL=02h`) | OK |
| char-sheet palette `kCharSheetAttr`(16) | `port/lof.cpp` | recovered from the emulator's attribute-controller register dump | OK · values match the oracle |
| cursor sprite/mask `kCursor*` | `port/lof.cpp` | engine blit image `0x2758`, dumped byte-exact (`LOF_PXDUMP` at the blit) | OK · captured from the true source |
| party-grid positions `kColX`/`kRowY` | `port/lof.cpp` | the 3×2 grid layout, template-matched vs the oracle | OK · oracle-derived |
| town/building menu texts | `port/lof.cpp` | the engine's own strings, template-matched vs CHR1 cells in the town frame (some also transcribed with `ds` offsets) | OK · derived from the rendered engine text |
| `SYST/{SNSC,NSCn,TXTn}` readers | `port/data.cpp`, `port/char.cpp` | loaded from the files (`load_snsc`/`load_nsc`/`load_txt`) | OK · file-loaded |

## Findings

1. **`kCost` (training_cost)** — `port/char.cpp`. The comment says "Measured from
   DOSBox"; the values are in fact `verified == the EXE table [0xaf68]:0xb7a`
   (the XP-boost code at ~line 548 already compares them). **Doc-fix (area B):**
   re-document the comment as "= EXE table `[0xaf68]:0xb7a` (transcribed)" and,
   ideally, emit it into a `.inc` via a `--emit` tool like the other EXE tables.
   The **values are already correct**, so this is a sourcing-clarity fix, not a
   fidelity bug.  Owner: area-B agent (BLK-B / P-16 note).

## Remaining — only area A

* **Dungeon tables** (`port/dungeon.cpp`: the record→DP table, the drawer tables,
  the tile-id vocabulary) — **area A** (the dungeon agent) — the BLK-A005 work is
  already deriving these from the decompilation; audit there.
* `port/screens.cpp`, `port/font.cpp`, `port/data.cpp` contain **no** hardcoded data
  tables (they are loaders / blit helpers that take data from files or callers).
  The `port/lof.cpp` compose layouts are oracle/template-derived and pinned by the
  port tests; no guessed coordinates or unexplained constants were found.  **The
  M-area audit is therefore complete** — the only outstanding P-16 item is the
  dungeon (area A).
