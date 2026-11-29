# HANDOFF — Area B: characters / items / combat (parallel lane, area B)

> **Task handoff for a second parallel agent working area B** alongside the
> maintainer (area M) and the dungeon agent (area A). Read `docs/RULES.md` first
> (it wins), then this brief, then `docs/AGENT-PROMPT-ADDENDUM.md`,
> `docs/WORKSTREAMS.md`, and `docs/notes-b.md`.

## 0. TL;DR

Own area **B** (`port/char.*`, `port/combat.*` and their tests). Work the
remaining char/item/combat items, **in this priority order**:

1. **Level-up rework** (the headline; see §5 — the current `level_up()` is a
   simplification and a 2026-11-24 note about it is *wrong*).
2. **P-5** — spell slot/target choice beyond slot 0.
3. **P-3** — the *reachable* monster-attack case.
4. **P-11** — `P`/`B` round flags (document if genuinely unreachable).

Each item's ground truth is in `docs/PLAN.md` §2 (the P-3/P-5/P-6/P-7/P-11 rows)
and `docs/notes-b.md`; reuse it, do not re-derive.

## 1. Hard rules

- **NEVER guess** (Rule 1). The **decompilation** (`analysis/lof.asm`, regenerated
  by `tools/decompile.py`) is the primary source of truth; data files / oracle
  frames are secondary. Reading the disassembly is allowed and expected.
- A value you cannot derive is a **blocker** (`docs/blockers/B.md`,
  `BLK-B<nnn>`), never a guess.
- **Do not edit another area's / a SERIAL file** (§2). Commit small, push often,
  **never push to `main`** — work `work/area-b`, open a PR, the maintainer merges.

## 2. Owned vs do-not-touch

**You OWN (area B):** `port/char.{h,cpp}`, `port/combat.{h,cpp}`,
`tests/char_test.cpp`, `tests/combat_test.cpp`, `tests/port_fight_test.py`,
`tools/spec.py`, `docs/notes-b.md`, `docs/blockers/B.md` (append/edit).

**DO NOT EDIT:**
- `port/dungeon.*`, `tools/dngs.py`, `tests/dungeon_test.cpp`,
  `tests/port_dungeon_view_test.py`, `docs/notes-a.md`, `docs/blockers/A.md` (area A — dungeon agent)
- `port/lof.cpp`, `port/gfx.*`, `port/font.*`, `port/data.*`, `port/screens.*`,
  `src/*`, `Makefile`, `tests/cpu_test.cpp` (area M — SERIAL, maintainer)
- `tests/port_building_test.py`, `port_amulet_test.py`, `port_inn*.py`,
  `port_temple*.py`, `port_ui*.py`, `port_charsheet_test.py`, `port_menu_test.py`,
  `port_play_test.py`, `port_vor_test.py`, `port_noexe_test.py`,
  `tests/port_encounter_test.py`, `port_decision_test.py`,
  `port_round_result_test.py` (M-area port tests)
- `tests/golden_test.sh`, `tests/golden.txt` (the **emulator** regression — never re-record)
- `AGENTS.md`, `docs/PLAN.md`, `docs/GUESSWORK.md`, `docs/BLOCKERS.md`,
  `docs/RULES.md`, `docs/HANDOFF.md`, `docs/WORKSTREAMS.md`, `docs/OWNER-TASKS.md`,
  `docs/notes-maintainer-*.md`, `docs/notes-clock.md`, `docs/notes-a.md`

**Integration rule:** if a change needs a hook in `port/lof.cpp` (the `--ui` /
CLI wiring) or a `port/gfx.cpp` helper, **do not edit it** — expose a clean
function in `port/char.*`/`port/combat.*` and **flag it in your PR** for the
maintainer to wire. If a change shifts the combat **screen** tests
(`port_encounter/decision/round_result_test.py`) or the town/`--ui` screens,
**do not edit those** — flag it; the maintainer re-baselines them.

## 3. Claim

`git checkout -b work/area-b`; push immediately with a one-line claim at the top
of `docs/notes-b.md` (`CLAIM 2026-xx-xx <name>: area B`); check `git ls-remote
--heads origin` + `gh pr list --repo FreeOpenSourceSyndicate/lof2`; set the
relevant `docs/blockers/B.md` rows to `In progress`.

## 4. Setup

```sh
./bootstrap.sh
pip install capstone numpy pillow
make port && make test && make golden-port
```
Tools: the analysis emulator `./lof-native` (real `cs:ip` traces —
`LOF_TRACE_IP=lo:hi` + `LOF_TRACE_N` (default 200 — raise it!), `LOF_CAP`,
`LOF_DUMP`, `LOF_WATCH`-style diffs), `python3 tools/lofdis.py <image_off> <len>`
(capstone disassembly; image offset → linear `+0x10100`; segment immediates
relocated `+0x1010`). The combat RNG is the MS-C LCG at `0x30ECC` (`CombatRng`).

## 5. The level-up rework (headline)

**The current `level_up()` (image `0x9144..0x96E6`) is a simplification, and the
2026-11-24 note "it never writes Str/Dex/Wis" is WRONG.** My 2026-11-26 re-decode
(see `docs/notes-maintainer-state.md` "Level-up re-decode"):

- **Nine** capped-100 skill bytes at record offsets **+0x25, +0x27, +0x28, +0x2b,
  +0x2d, +0x30, +0x32, +0x34, +0x36** (`0x91E6..0x9334`); the port does only the
  last four.
- A **periodic attribute gain** (`div 3` on level → every 3rd level), then a
  switch on `lcall 0x2a7d,0x2f6a`'s result increments **one** of
  Con(+0x44)/Str(+0x45)/Dex(+0x46)/Wis(+0x48), each **capped 0x13=19**.
- A **random ability-learn loop** (`0x9368`): `lcall 0x2a7d,0x2f6a` arg 9 →
  index; looks up `[profession(+0x1b)*9 + idx]` in `[0xaf6c]:0x9c2`, re-rolls on
  0, else prints the learned ability.
- **BUT** the nine-skill block is *skipped* by the normal entry (`0x91C3 jmp
  0x9354`) — it is reached from a separate path. **So a faithful reimplementation
  needs a full control-flow trace first** (which entry reaches which block, the
  `0x2a7d:0x2f6a` RNG distribution, the per-profession skill table). Do NOT
  change `level_up` to a partial set without that trace — that is exactly how the
  wrong 2026-11-24 note happened.
- The derived-stat recompute (`0x96F7..0x9901`) is ALREADY correct in the port
  (`recompute_derived_stats()`); leave it.
- Definition of done: `level_up()` reproduces the routine faithfully (skills +
  periodic attribute + ability-learn), the per-profession `<skill> improves!`
  messages are named from the real skill-index table, and `char_test::test_level_up`
  is updated to the new behaviour with real fixture values.

## 6. The other items (reuse the PLAN rows)

- **P-5 (spells):** the effect layer, round casting, `--ui` slot-0 cast, and
  charge consumption are DONE. Remaining: **slot/target choice beyond slot 0**
  (decode the slot/target prompts; the cast routine is image `0x12A1E`).
- **P-3 (monster attack):** the rows + gate are decoded; the shipped gate never
  opens (next-row HP low byte must be 0xFF; rows are multiples of 8). Remaining:
  transcribe the *reachable* damage path `0x15E1F..0x15Fxx`; document the rest.
- **P-6 (items):** essentially DONE (effect 19 is a map-file no-op; lantern 34
  is a faithful no-op). Only revisit if P-16 flags something.
- **P-11 (P/B flags):** blocked on P-3; document as unreachable per the PLAN row
  unless P-3 opens the gate.

## 7. Verify / done

`make test` (char_test + combat_test) + `make golden-port` green on your branch.
Every derived value tied to a decompilation offset in `docs/notes-b.md` / the
BLK-B entry; no guessed constants. Open a PR; the maintainer reviews + merges.

## 8. When stuck

File/refresh the `BLK-B<nnn>` entry in `docs/blockers/B.md` with the evidence
(asm offset / trace / dump) + what unblocks it. Needs the owner? mark it (the
maintainer re-reminds — Rule 3/8). Never guess to get unstuck.
