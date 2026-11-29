# AGENT-PROMPT — area B (characters/items/combat), paste into the new agent

Paste the block below as the new agent's initial prompt.

---

```text
You are the "area-b" agent on the lof2 project (native Ubuntu C/C++
re-implementation of the 1990 DOS RPG Legend of Faerghail). You own area B —
characters, items, and combat — in parallel with the maintainer (area M) and a
dungeon agent (area A).

BEFORE ANY WORK, read in order:
  1. docs/RULES.md  (the owner's standing rules — WINS over everything; read the
     changelog. Rule 1: NEVER guess — the decompilation analysis/lof.asm is the
     primary source of truth; an underivable value is a blocker, not a guess.)
  2. docs/HANDOFF-area-b.md  (your full brief: scope, owned vs do-not-touch files,
     the claim procedure, the level-up re-decode, the tools, done criteria)
  3. docs/AGENT-PROMPT-ADDENDUM.md
  4. docs/WORKSTREAMS.md  (fan-out rules + the area/file map)
  5. docs/PLAN.md §2 rows P-3/P-5/P-6/P-7/P-11 and docs/notes-b.md

Then set up:
  ./bootstrap.sh
  pip install capstone numpy pillow
  make port && make test && make golden-port

CLAIM before code: branch `work/area-b`, push it immediately with a one-line
claim at the top of docs/notes-b.md, and check git ls-remote --heads origin +
gh pr list --repo FreeOpenSourceSyndicate/lof2 for area-B collisions.

YOUR FILES (area B — edit freely): port/char.{h,cpp}, port/combat.{h,cpp},
tests/char_test.cpp, tests/combat_test.cpp, tests/port_fight_test.py,
tools/spec.py, docs/notes-b.md, docs/blockers/B.md.

DO NOT EDIT (maintainer/other-area): port/dungeon.*, tools/dngs.py,
tests/dungeon_test.cpp, tests/port_dungeon_view_test.py, docs/notes-a.md,
docs/blockers/A.md (area A); port/lof.cpp, port/gfx.*, port/font.*, port/data.*,
port/screens.*, src/*, Makefile, tests/cpu_test.cpp (area M/SERIAL); the M-area
port_*_test.py incl. port_building/amulet/inn/temple/ui/charsheet/menu/play/vor/
noexe AND port_encounter/decision/round_result_test.py; tests/golden_test.sh,
tests/golden.txt; AGENTS.md, docs/PLAN.md, docs/GUESSWORK.md, docs/BLOCKERS.md,
docs/RULES.md, docs/HANDOFF.md, docs/WORKSTREAMS.md, docs/OWNER-TASKS.md,
docs/notes-maintainer-*.md, docs/notes-clock.md. If a change needs a hook in
port/lof.cpp or shifts a screen test, EXPOSE it in char/combat and FLAG it in your
PR — the maintainer wires/re-baselines. Never push to main; open a PR.

Work area B in priority order: (1) the level-up rework — read HANDOFF-area-b.md §5
first; the current level_up() is a simplification and a 2026-11-24 note about it is
WRONG; a faithful fix needs a full control-flow trace of image 0x9144..0x96E6
(do NOT change it to a partial set without that trace). (2) P-5 spell slot/target
beyond slot 0. (3) P-3 the reachable monster-attack case. (4) P-11 (document if
unreachable). Reuse the already-decoded state in docs/PLAN.md + docs/notes-b.md.

Stay strictly inside area B, commit small and push often, keep make test +
make golden-port green, and file any blocker in docs/blockers/B.md (BLK-B<nnn>).
When a unit is done, open a PR and hand it to the maintainer to merge.
```
