#!/usr/bin/env python3
"""port_automap_test — regression test for the native `--automap` viewer (P-19).

The automap renders the dungeon the party stands in as a party-centred grid:
tiles (walls/floors/doors/events), a white party marker at the centre cell, and
the wandering figures.  It is a functional map viewer, not the engine's
pixel-exact sprite automap, so this pins the STRUCTURE: the screen is non-blank,
the party marker (white) sits inside the centre cell, more than one colour is
drawn (walls/terrain), and the render is deterministic.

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

# Party-centre cell geometry must match compose_automap_screen(): half=7, cs=9.
HALF, CS = 7, 9
SPAN = (2 * HALF + 1) * CS
X0 = (320 - SPAN) // 2
Y0 = (200 - SPAN) // 2 + 4
CX, CY = X0 + HALF * CS, Y0 + HALF * CS          # centre cell top-left


def render(save, out):
    subprocess.run(
        [BIN, "--dir", GAME, "--headless", "--save", save, "--automap",
         "--shot", out],
        check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)


def main() -> int:
    if not os.path.exists(BIN):
        print("port_automap_test: SKIP (no ./lof — run `make port`)")
        return 0
    if not os.path.isdir(GAME):
        print("port_automap_test: SKIP (no game data — run ./bootstrap.sh)")
        return 0

    fails = 0
    for g in ("GAME1", "GAME2"):
        save = os.path.join(GAME, "GAMES", g)
        if not os.path.exists(save):
            print("port_automap_test: SKIP %s (no save)" % g)
            continue
        a, b = "/tmp/port_am_%s_a.png" % g, "/tmp/port_am_%s_b.png" % g
        render(save, a)
        render(save, b)
        im = np.asarray(Image.open(a).convert("RGB")).astype(int)
        nonblack = int((im.sum(2) > 0).sum())
        if nonblack < 2000:
            print("FAIL %s: blank map (%d non-black)" % (g, nonblack))
            fails += 1
        white = (im[:, :, 0] == 255) & (im[:, :, 1] == 255) & (im[:, :, 2] == 255)
        nwhite = int(white.sum())
        if nwhite < 4:
            print("FAIL %s: no party marker (%d white)" % (g, nwhite))
            fails += 1
        else:
            ys, xs = np.where(white)
            inside = ((xs >= CX) & (xs < CX + CS) & (ys >= CY) & (ys < CY + CS))
            if not inside.all():
                print("FAIL %s: party marker outside centre cell" % g)
                fails += 1
        colours = len({tuple(c) for c in im.reshape(-1, 3)})
        if colours < 3:
            print("FAIL %s: too few colours (%d)" % (g, colours))
            fails += 1
        if open(a, "rb").read() != open(b, "rb").read():
            print("FAIL %s: render not deterministic" % g)
            fails += 1
        else:
            print("ok %s: non-black=%d white=%d colours=%d"
                  % (g, nonblack, nwhite, colours))

    if fails:
        print("port_automap_test: %d failure(s)" % fails)
        return 1
    print("port_automap_test: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
