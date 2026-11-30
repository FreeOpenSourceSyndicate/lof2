#!/usr/bin/env python3
"""port_ui_use_test — the exploration `u` (use artefact) key in --ui (P-17).

`u` opens a use sub-flow: pick a character (1-6), then an inventory slot (1-8),
and applies use_artefact to that slot's item.  A torch (37) / lantern (39) lights
when the member carries a tinderbox (36) + flask of oil (38); the oil is consumed
and the message is "make light...".  Any other item is reported as "not a usable
artefact".  run_ui logs to stderr (it does not persist the save).

The positive case uses a crafted GAME2 fixture with torch + tinderbox + oil in
character 1's first three slots.  GAME2 is the wilderness save, so the `u` key is
reachable from the PLAY state.  The negative case uses GAME2 unmodified, whose
character 1 slot 1 holds Leather armour (a non-artefact item).

Run via `make golden-port` (or directly).  Needs the game data.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "game")
SAVE_SRC = os.path.join(GAME, "GAMES", "GAME2")
FIX = "/tmp/port_ui_use.sav"
SHOT = "/tmp/port_ui_use.png"

P = "32,32,79"  # space, space -> intro to the menu; 'O' loads the wilderness save
U_CHAR_SLOT = ",117,49,49"  # 'u', character 1, inventory slot 1


def run(save, keys):
    p = subprocess.run(
        [os.path.join(ROOT, "lof"), "--dir", GAME, "--headless", "--ui",
         "--save", save, "--ui-keys", keys, "--shot", SHOT],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    return p.stderr


def make_fixture():
    d = bytearray(open(SAVE_SRC, "rb").read())
    base = 4 + 0x82  # char 0 inventory base: kSaveHeaderSize + i*410 + 0x82
    for s, item in ((0, 37), (1, 36), (2, 38)):  # torch, tinderbox, flask of oil
        o = base + 4 * s
        d[o], d[o + 1], d[o + 2], d[o + 3] = item, 0, 100, 0
    open(FIX, "wb").write(d)


def main():
    if not os.path.exists(SAVE_SRC):
        print("port_ui_use_test: SKIP (no %s)" % SAVE_SRC)
        return 0
    make_fixture()
    rc = 0
    err = run(FIX, P + U_CHAR_SLOT)          # torch + tinderbox + oil -> light
    ok = "Decker uses Torch: make light" in err
    print("port_ui_use_test: %s light torch (oil consumed)" % ("ok" if ok else "FAIL"))
    if not ok:
        sys.stderr.write(err)
        rc = 1
    err = run(SAVE_SRC, P + U_CHAR_SLOT)     # Leather armour -> not an artefact
    ok2 = "not a usable artefact" in err
    print("port_ui_use_test: %s non-artefact item reported" % ("ok" if ok2 else "FAIL"))
    if not ok2:
        sys.stderr.write(err)
        rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main())
