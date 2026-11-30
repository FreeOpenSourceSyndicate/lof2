#!/usr/bin/env python3
"""port_ui_emporium_test — regression for the interactive --ui emporium (P-7).

The town Emporium's B/S/R/G keys drive the buy / sell / repair / gather
transactions through the existing char-level routines (buy_item / sell_item /
repair_item / joint_deposit).  run_ui does not persist a save file, so each
transaction logs a `lof: <name> ...` line to stderr; this test drives each flow
on the in-town GAME2 fixture and checks that line.

The prices are the emulator-verified values from char_test::test_sell_price /
test_repair: selling Decker's Leather armour yields 15g and repairing his Small
shield costs 1g, so the log lines pin that the sub-flow selects the right item
and applies the derived price, not a placeholder.

The in-town fixture patches an archived save's location bytes (ones 0x9a2 = 8,
tens 0x9a4 = 0 -> DNGS/DNG08, which does not ship), so `--ui` stays in town.

Run via `make golden-port` (or directly).  Needs the game data.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "game")
SAVE_SRC = os.path.join(GAME, "GAMES", "GAME2")
TOWN_SAVE = "/tmp/port_ui_emporium.sav"
SHOT = "/tmp/port_ui_emporium.png"

# space, space -> intro to the menu; 'O' opens the in-town save; 'E' enters the
# Emporium.  Each flow appends its B/S/R/G + character + item keys.
P = "32,32,79,69"


def make_town_save():
    d = bytearray(open(SAVE_SRC, "rb").read())
    d[0x9A2] = 8   # location ones -> DNG08 (no map): the engine stays in town
    d[0x9A4] = 0
    open(TOWN_SAVE, "wb").write(d)


def run(keys):
    p = subprocess.run(
        [os.path.join(ROOT, "lof"), "--dir", GAME, "--headless", "--ui",
         "--save", TOWN_SAVE, "--ui-keys", keys, "--shot", SHOT],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    return p.stderr


def main():
    if not os.path.exists(SAVE_SRC):
        print("port_ui_emporium_test: SKIP (no %s)" % SAVE_SRC)
        return 0
    make_town_save()
    rc = 0
    # (key suffix, expected stderr line).  Suffixes: op-letter, character '1',
    # item/slot digit.
    checks = [
        ("66,49,49", "Decker buys Club for 5 gold"),            # B, char 1, item 1
        ("83,49,49", "Decker sells Leather armour for 15 gold"),  # S, char 1, slot 1
        ("82,49,50", "Decker repairs Small shield for 1 gold"),   # R, char 1, slot 2
        ("71,49",    "Decker gathers the party gold"),          # G, char 1
    ]
    for suffix, expect in checks:
        err = run(P + "," + suffix)
        ok = expect in err
        print("port_ui_emporium_test: %s %r" % ("ok" if ok else "FAIL", expect))
        if not ok:
            sys.stderr.write("   stderr was:\n" + err)
            rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main())
