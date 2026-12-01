#!/usr/bin/env python3
"""port_map_item_test — the faithful map-item screen (P-19).

The original has NO graphical automap: using a map item (effect 39, e.g. the
"Strange map") prints the engine string "This map is nearly the same as the map
in Nr.%ld in the handbook." + "(C)ontinue" over the play screen.  This was
confirmed by capturing the emulator with a Strange map (ref/emu/scry.png /
map_dng02.png).  The graphical automap that the crystal ball (effect 5) shows is
a separate feature (the scry at 0x3a8d:0x1722/0x1f2e), not yet implemented.

This test pins the map-item text: black ink at x=139, rows y=92/100/108, and
"(C)ontinue" at y=124, over the composed play screen.

Run via `make golden-port` (or directly).  Needs PIL + numpy and the game data.
"""
import os
import subprocess
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "game")
BIN = os.path.join(ROOT, "lof")
TEXT_X = 139
ROWS = [92, 100, 108, 124]          # 3 wrapped message lines + "(C)ontinue"


def black_ink(im, y0):
    reg = im[y0:y0 + 7, TEXT_X:319]
    return int((reg.sum(2) == 0).sum())


def main() -> int:
    if not os.path.exists(BIN):
        print("port_map_item_test: SKIP (no ./lof — run `make port`)")
        return 0
    if not os.path.isdir(GAME):
        print("port_map_item_test: SKIP (no game data — run ./bootstrap.sh)")
        return 0
    save = os.path.join(GAME, "GAMES", "GAME2")
    if not os.path.exists(save):
        print("port_map_item_test: SKIP (no GAMES/GAME2)")
        return 0
    out = "/tmp/port_map_item.png"
    subprocess.run([BIN, "--dir", GAME, "--headless", "--save", save,
                    "--map-item", "--nr", "2", "--shot", out],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    im = np.asarray(Image.open(out).convert("RGB")).astype(int)
    fails = 0
    inks = [black_ink(im, y) for y in ROWS]
    if any(v < 40 for v in inks):
        print("FAIL: missing map-item text (black ink per row: %s)" % inks)
        fails += 1
    else:
        print("ok: map-item text present (black ink per row: %s)" % inks)
    if fails:
        print("port_map_item_test: %d failure(s)" % fails)
        return 1
    print("port_map_item_test: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
