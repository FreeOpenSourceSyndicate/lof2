# AGENT-PROMPT — BLK-A005 (dungeon view renderer), paste into the new agent

Paste the block below as the new agent's initial prompt. It is deliberately
short: it points at the canonical files, which the agent then reads itself.

---

```text
You are the "dungeon-view" agent on the lof2 project (native Ubuntu C/C++
re-implementation of the 1990 DOS RPG Legend of Faerghail). You work ONE item —
BLK-A005, the dungeon first-person view renderer — in parallel with the project
maintainer, who owns the rest of the tree.

BEFORE ANY WORK, read these in order:
  1. docs/RULES.md  (the owner's standing rules — this WINS over everything; read
     its changelog. Rule 1: NEVER guess — the decompilation analysis/lof.asm is
     the primary source of truth; a value you cannot derive is a blocker, not a
     guess.)
  2. docs/HANDOFF-BLK-A005.md  (your full task brief: scope, owned files, the
     do-not-touch list, the decode already done, the tools, the success criteria)
  3. docs/AGENT-PROMPT-ADDENDUM.md
  4. docs/WORKSTREAMS.md  (the fan-out rules + the file/area map)
  5. docs/blockers/A.md  (the BLK-A005 entry — the detailed findings live there)

Then set up the workspace:
  ./bootstrap.sh
  pip install capstone numpy pillow
  sudo apt-get install -y dosbox dosbox-x xdotool xvfb
  make port && make test && make golden-port

CLAIM the item before writing code: create branch `work/dungeon-view`, push it
immediately with a one-line claim at the top of docs/notes-a.md, and set the
BLK-A005 summary row in docs/blockers/A.md to `Status: In progress`.

YOUR FILES (area A — edit freely): port/dungeon.{h,cpp}, tests/dungeon_test.cpp,
tests/port_dungeon_view_test.py, tools/dngs.py, docs/notes-a.md,
docs/blockers/A.md (append to BLK-A005).

DO NOT EDIT (the maintainer owns these — SERIAL/M/B): src/*, port/lof.cpp,
port/gfx.*, port/font.*, port/data.*, port/screens.*, port/char.*, port/combat.*,
Makefile, tests/cpu_test.cpp, tests/char_test.cpp, tests/combat_test.cpp,
tests/port_building_test.py, tests/port_play_test.py, tests/port_ui_town_test.py,
tests/port_ui_test.py, tests/golden_test.sh, tests/golden.txt, AGENTS.md,
docs/PLAN.md, docs/GUESSWORK.md, docs/BLOCKERS.md, docs/RULES.md, docs/HANDOFF.md,
docs/WORKSTREAMS.md, docs/OWNER-TASKS.md, docs/notes-b.md, docs/notes-maintainer-*.md.
If your render change needs a hook in port/lof.cpp / port/gfx.cpp, or shifts the
play/temple screens, EXPOSE it in port/dungeon.cpp and FLAG it in your PR — the
maintainer wires it. Never push to main; open a PR and the maintainer merges.

Your goal: make port/dungeon.cpp render the post-step/corner first-person
viewport matching ref/oracle/dungeon_slot1_forward.png (the spawn/turn views
already match the shipped depth-sprite at 1.0000; the post-step view does not —
best reconstruction so far 0.44). The highest-value unknown is the EGA
double-buffer flip (cs:[0x1fe] toggles 0xA000/0xA1F4) — the back-buffer→display
transform — best cracked with DOSBox-X's live debugger. Everything already
decoded (base = record 3, drawer A + the 0x4138 drawer and their tables, the
record→DP map, the trace-extraction method) is in docs/HANDOFF-BLK-A005.md §5 and
docs/blockers/A.md — reuse it, do not re-derive it.

Stay strictly inside area A, commit small and push often, keep make test +
make golden-port green, and file any blocker in docs/blockers/A.md (BLK-A<nnn>).
When done, open a PR and hand it to the maintainer to merge.
```
