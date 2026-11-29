# Reference oracle frames

Captures of the *original* game (DOSBox, EGA 320x200) used as ground truth for
the drop-in.  They are byte-captures; the drop-in must never load them at run
time — they exist so tests and analysis can score against real behaviour.

`tools/capture_dosbox.sh` regenerates frames from DOSBox (EGA, 320x200 under
Xvfb).  The emulator (`./lof-native`) reproduces many of them; the headless
commands below are the reproducible recipe for the dungeon frames.

## ⚠ Random encounters silently replace a dungeon view — capture FAST

**This bit BLK-A005 for weeks: do not repeat it.**  Dungeons have roaming
monsters that attack the party after enough time passes.  When one fires, the
engine swaps the first-person viewport for the **encounter screen** (the
monster's sprite plus a combat prompt in the right panel).  A slow capture or a
long wait after the view you wanted is therefore **not** a dungeon view — it is
a combat screen wearing the same HUD chrome.

**Failure signature** (check every new capture for these before committing it):
- a creature sprite in the viewport with lots of bright green `(85,255,85)` /
  red `(170,0,0)` / `(0,85,0)` / `(170,255,170)` monster pixels.  ⚠ This is only
  a *hint* — a genuine door sprite (`EGA/D5/DP014`) legitimately uses a little
  light green (19 px), so green alone is not proof.  The decisive checks are the
  next two;
- text in the right panel such as `You are surprised by:`, `What will you do?`,
  `(A)ttack … (W)ithdraw`, `Please make your decision …` (a genuine dungeon view
  has an empty right panel below the party/status box);
- the party/status box is normal, but the viewport is not architecture.

**Concrete casualty.**  `dungeon_slot1_moved.png` and `dungeon_slot1_forward.png`
are **encounter screens, not dungeon views** (they show `CHAR2/CH25` and a
`CHAR2` monster + "You are surprised by:").  Because `_moved` matched
`EGA/CHAR2/CH25` at 0.999, the old first-person view model concluded
`CHAR2/CH25` was the "depth ≥ 3" view — it is actually the lizard-warrior
encounter sprite.  The genuine dungeon views are captured separately below.

**Mitigations:**
1. Capture immediately after the view changes (short `--post`, small key gaps).
   My `O`,`1` load + turn captures use ~2 s between keys and snap right after.
2. **Capture twice and require byte-identical viewport windows.**  A random
   encounter is non-deterministic (timing/RNG), so a view that reproduces
   exactly across two independent runs was not contaminated.  A capture that
   differs between runs or carries monster pixels is suspect.
3. Visually confirm the right panel has no combat prompt before committing.

## Dungeon frames (Temple save, DNG05)

`dungeon_slot1.png` is the genuine Temple **spawn** view.  `dungeon_slot1_east.png`
and `dungeon_slot1_north.png` are the genuine turned views (one / two turns left
from spawn = facing E / N) of the same party — a composite corridor and a single
door-face sprite respectively.  ⚠ `dungeon_slot1_moved.png` and
`dungeon_slot1_forward.png` are **encounter screens, not dungeon views** (see the
warning above); they are kept only as encounter examples and must **not** be used
to grade a dungeon view.

The genuine turned views were captured in a single DOSBox session with fast
keys and are **byte-identical across two runs** (viewport window 1.0000), i.e.
no random encounter fired:

```sh
# In one DOSBox session (START.BAT, EGA): wait ~30 s for boot, then
#   o , 1              -> load slot 1 (Temple, DNG05 (17,3) facing S)
#   Ctrl+F5            -> dungeon_slot1.png        (spawn, facing S)
#   Left , Ctrl+F5     -> dungeon_slot1_east.png   (facing E, composite corridor)
#   Left , Ctrl+F5     -> dungeon_slot1_north.png  (facing N, single DP014 door)
# A further Up + Ctrl+F5 is the exit prompt ("Behind this door ..."), not a view.
```
Verify two independent runs give identical viewport windows before trusting a
frame (mitigation 2 above).  The emulator (`./lof-native`) reproduces the spawn
deterministically with the extended-key key feed (`LOF_KEYAUTO`); the arrows are
delivered as the DOS extended-key pair (AL=0 then the scan code), so the party
turns and steps.

```sh
# Temple spawn (O, "1" -> load slot 1): the party's first-person viewport.
LOF_CMDLEN=3 LOF_NO_TIMER=1 LOF_KEYAUTO=0x18,0x02 LOF_KEYGAP=8 \
    ./lof-native --dir game --headless --frames 1500 --shot still.png

# Same, plus two "Up" (0x48) steps forward -> the *moved* frame.
LOF_CMDLEN=3 LOF_NO_TIMER=1 LOF_KEYAUTO=0x18,0x02,0x48,0x48 LOF_KEYGAP=8 \
    ./lof-native --dir game --headless --frames 1500 --shot moved.png
```

Both runs are deterministic (repeat md5-identical).  Scoring the viewport window
(the `DP001` sprite blitted at 10,11) against the oracles:

| emulator frame | vs `dungeon_slot1.png` | vs `dungeon_slot1_moved.png` |
|----------------|------------------------|------------------------------|
| spawn          | 62.7 %                 | 16.7 %                       |
| two steps fwd  | 16.7 %                 | **80.9 %**                   |

So the moved frame is reproduced by *live movement* — the `dungeon_slot1_moved`
state is reachable with keys, not only by patching the DNG tile layer
(`tools/dngs.py patch game/DNGS/DNG05 17 4 0`), which was the earlier workaround.
This is the reproducible command BLK-A004 asked for; BLK-A004 is resolved.

## Encounter frames (wilderness)

`combat.png` is the first wilderness encounter (four Mercenaries, `CHAR0/CH24`).
`combat_ch26.png` is a second encounter (Elven officer, `CHAR0/CH26`), captured
from the emulator with a different RNG seed so the sprite placement is guarded
for more than one creature.  Both are deterministic (repeat md5-identical) with
`LOF_NO_TIMER=1`; the encounter viewport is the creature cell blitted at (10,11).

```sh
# First encounter -> CHAR0/CH24 (matches ref/oracle/combat.png byte-for-byte).
LOF_CMDLEN=3 LOF_NO_TIMER=1 \
  LOF_KEYAUTO=0x18,0x03,0x50,0x48,0x2e LOF_KEYGAP=50 \
  ./lof-native --dir game --headless --frames 760 --shot combat.png

# Second encounter -> CHAR0/CH26 (seed override selects the creature).
LOF_CMDLEN=3 LOF_NO_TIMER=1 LOF_TICK=0x7777 \
  LOF_KEYAUTO=0x18,0x03,0x50,0x48,0x2e LOF_KEYGAP=50 \
  ./lof-native --dir game --headless --frames 760 --shot combat_ch26.png
```

`tests/port_encounter_test.py` checks the first against `combat.png` (whole
screen) and the second's viewport against `CHAR0/CH26` at (10,11).
