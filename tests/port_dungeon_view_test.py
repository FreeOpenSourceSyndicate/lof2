#!/usr/bin/env python3
"""port_dungeon_view_test — regression test for the dungeon first-person view.

The dungeon viewport is the engine's table-driven tiler (BLK-A005): ray-cast
the 22 view cells ahead of the party, march each to its first view-opaque wall,
dispatch a wall code to a drawer, and blit the fixed (X,Y) slot tile on top of
the base DP001.  `render_dungeon_first_person` (port/dungeon.cpp) renders this
for the dungeon tilesets (D1..D9); the outdoor tileset (D0) keeps its measured
sprite composite.  `render_dungeon_play_view` / `--walk` delegate to it.

IMPORTANT (corrects an earlier mistake).  The archived captures
`ref/oracle/dungeon_slot1_moved.png` and `ref/oracle/dungeon_slot1_forward.png`
are **encounter screens**, not dungeon views: they show a monster sprite in the
viewport and the "You are surprised by:" / "(A)ttack ..." combat prompt in the
right panel.  An earlier version of this test compared the dungeon renderer to
`dungeon_slot1_moved.png` and "passed" only because `CHAR2/CH25` *is* the lizard-
warrior encounter sprite - a coincidence, not a first-person view.  Those two
oracles must not be used to grade a dungeon view.  See docs/notes-a.md Round 59
and docs/blockers/A.md BLK-A005.

The genuine dungeon views are pinned by fresh DOSBox captures (verified
reproducible byte-for-byte) of the D5/Temple save (slot 1) at DNG05 (17,3):

  * ref/oracle/dungeon_slot1.png        spawn, facing S  -> DP001 + pieces
  * ref/oracle/dungeon_slot1_east.png   facing E (1 turn left), an open corridor
                                        with a doorway -> composite (tiler)
  * ref/oracle/dungeon_slot1_north.png  facing N (2 turns left), a door face
                                        one cell ahead -> single sprite DP014

Each check compares the *viewport window* only (the HUD panel is the engine's
live state, which a save does not carry).  The spawn and east views are the
tiler's strong cases; the north door face is still a known gap - the engine
draws the single pre-rendered sprite DP014 (0.997 match) there, and selecting
it needs the undecoded view-code pass (BLK-A005), so the tiler's floor is set
below its measured value to catch regressions, not to claim a full match.

Run via `make golden-port` (or directly).  Needs PIL + numpy and the oracle PNGs.
"""
import os
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "game")
SAVE = os.path.join(GAME, "GAMES", "GAME1")
SPAWN_ORACLE = os.path.join(ROOT, "ref", "oracle", "dungeon_slot1.png")
EAST_ORACLE = os.path.join(ROOT, "ref", "oracle", "dungeon_slot1_east.png")
NORTH_ORACLE = os.path.join(ROOT, "ref", "oracle", "dungeon_slot1_north.png")

# Viewport window (matches kViewportX/Y/W/H in port/dungeon.h).
VX, VY, VW, VH = 10, 11, 120, 119


def walk(keys, shot):
    cmd = [os.path.join(ROOT, "lof"), "--dir", GAME, "--headless", "--walk",
           "--save", SAVE]
    if keys:
        cmd += ["--walk-keys", keys]
    cmd += ["--shot", shot]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL,
                   stderr=subprocess.DEVNULL)


def tiled(shot):
    subprocess.run(
        [os.path.join(ROOT, "lof"), "--dir", GAME, "--headless",
         "--play", "auto", "--tiled", "--save", SAVE, "--shot", shot],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def load(path):
    return np.asarray(Image.open(path).convert("RGB")).astype(int)


def window(img):
    return img[VY:VY + VH, VX:VX + VW]


def match(a, b):
    return float((window(load(a)) == window(load(b))).all(2).mean())


def main() -> int:
    if not (os.path.exists(SAVE) and os.path.exists(SPAWN_ORACLE)
            and os.path.exists(EAST_ORACLE) and os.path.exists(NORTH_ORACLE)):
        print("port_dungeon_view_test: SKIP (no game data / oracle)")
        return 0

    rc = 0

    def check(label, got, floor, note):
        nonlocal rc
        if got >= floor:
            print("port_dungeon_view_test: %s ok (window=%.1f%%%s)"
                  % (label, 100 * got, note))
        else:
            print("port_dungeon_view_test: FAIL %s (window=%.1f%% < %.0f%%%s)"
                  % (label, 100 * got, 100 * floor, note))
            rc = 1

    # Spawn (facing S): base DP001 + the dispatched side pieces.
    walk("", "/tmp/port_dungeon_spawn.png")
    check("spawn", match("/tmp/port_dungeon_spawn.png", SPAWN_ORACLE), 0.98,
          ", DP001 + pieces")

    # Direct tiler (`--play --tiled`) agrees with the walk-path spawn.
    tiled("/tmp/port_dungeon_tiled.png")
    check("tiled", match("/tmp/port_dungeon_tiled.png", SPAWN_ORACLE), 0.97,
          ", table-driven tiler")

    # Facing E: an open corridor with a doorway - the tiler's composite case.
    walk("0x4b", "/tmp/port_dungeon_east.png")
    check("east", match("/tmp/port_dungeon_east.png", EAST_ORACLE), 0.90,
          ", composite corridor")

    # Facing N: a door face one cell ahead - the engine draws single sprite
    # DP014 (0.997).  Known gap: the tiler draws a corridor here; floor only
    # guards against regressions below the measured value.
    walk("0x4b,0x4b", "/tmp/port_dungeon_north.png")
    check("north", match("/tmp/port_dungeon_north.png", NORTH_ORACLE), 0.55,
          ", door face - DP014 not yet selected (BLK-A005)")

    return rc


if __name__ == "__main__":
    sys.exit(main())
