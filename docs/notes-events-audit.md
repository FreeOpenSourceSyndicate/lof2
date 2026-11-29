# Event-trigger audit (2026-11-29, maintenance lane M)

Owner directive: "There are several places in the game where events are
triggered. Make sure those events are all caught and not skipped due to
superficial analysis."

The cell-event path is `fire_cell_event()` (`port/lof.cpp`, mirroring the engine's
post-move handler `0x2E664` -> SPEC dispatcher `0x1F31E`).  A cell raises an event
when its tile byte is `3` and its object word exceeds `0x0a`; the word is resolved
to a **SPEC record index** through the level's distinct-key table (row-major,
capped at 70), and that index selects `SYST/SPEC<ones-digit-of-map-number>`.

## The superficial claim this corrects

`docs/notes-a.md` (Per-type effects) concluded "only type 11 (SPEC7 idx 12,13) and
the recruit (type 1, idx 1) are placed" and therefore the map-mutation types
(12/18/19/20/21/22) are unreachable.  That is **wrong**: a map references SPEC
indices `0 .. (distinct-event-keys - 1)` — every distinct event word sits in at
least one cell, so *every* such index is reachable.  Scanning all 29 shipped maps
by their actual distinct-key count (not the global "max index 48") gives:

| map | keys | SPEC(ones) | reachable types | unimplemented & reachable |
|-----|------|-----------|-----------------|---------------------------|
| DNG17 | 17 | SPEC7[0..16] | 0,2,7,8,11 | **8** |
| DNG27 | 25 | SPEC7[0..24] | 0,2,7,8,11,15,16 | **8, 15, 16** |
| DNG03/13/23/33/43/53 | — | SPEC3[0..] | 0,25 | **25** |
| (all others) | — | — | 0,1,2,3,5,7,11 | none |

So **types 8, 15, 16 and 25 ARE reachable** in shipped maps, and the port's
`fire_cell_event()` currently stubs them ("event type N: effect not implemented")
or only partly handles them (type 16 prints the coffin line; type 25 prints the
text but not the re-prompt loop).  These are the "skipped events".

## Status of every reachable type

| type | reachable | port today |
|------|-----------|-----------|
| 0..6 | yes (text) | fully reproduced |
| 1 (recruit) | yes (SPEC0[1], SPEC7[1]) | prompt + "joins the companionship." printed, but the member is **not created** (G-018, blocked on where `present`/HP are set) |
| 7 (door) | yes | implemented (`door_target` + `dungeon_follow_door`) |
| 8 | yes (DNG17, DNG27) | text-only — no per-type effect in the chain (`0x20ACF..`); port already shows the text |
| 11 (teleport) | yes | implemented (`dungeon_teleport_cell`) |
| 15 | yes (DNG27) | text-only (as type 8) |
| 16 | yes (DNG27) | coffin-latch visit handled; text-only otherwise |
| 25 | yes (6 maps) | **FIXED 2026-11-29** — displays the `index_c9` block at the second site `0x1F76D`; the port had wrongly skipped it (`type_skips_block` included 25) |

Unreachable cut content (decode done, low priority): 12, 18, 19, 20, 21, 22 (and
9, 10, 13, 14, 17, 23 — none placed at a reachable index in the shipped data).

## Outcome (2026-11-29)

* The effect **dispatch chain** (`0x20ACF..0x20F60`) only gives per-type effects
  to **7, 10, 11, 12, 18, 19, 20, 21, 22**.  Types **8, 9, 13, 14, 15, 16, 17,
  23** fall through to the shared tail (`0x1F5EC` = text + once-only + coffin +
  latch), so they are **text-only** — the port already reproduces them (it also
  printed a now-harmless "effect not implemented" note).
* **Type 25 FIXED:** it does display the `index_c9` block, at the *second* site
  `0x1F76D` (`cmp type,0x19; jne 0x1F7D3` falls through to `0x1F77B`).  The port
  had listed 25 in `type_skips_block` and so dropped the long text of a reachable
  type; now removed.  `make test`, the event tests and `port_walk` stay green.
* Remaining reachable gap: the **recruit join** (type 1) — the member is not
  created (G-018: where `present`/HP are set is undecoded).  Blocked, not guessed.
* Unreachable cut content (decode in notes-a.md, low priority): 10, 12, 19, 20,
  21, 22.
