#!/usr/bin/env python3
"""port_ui_filemenu_test — the exploration `O` in-game file menu (P-28).

`O` in the PLAY state opens the engine's file menu ("File / Menu Option:
(S)ave a game (L)oad a game (M)onitor flickering on (G)raphics on (C)ontinue").
(S)ave writes the live party to --ui-save-out (never clobbering the --save
fixture); (L)oad reads it back.  Both reuse write_save_file/load_save.

Reaches the wilderness (GAME2), opens the file menu, saves, and checks the
written save is a valid, loadable, deterministic sealed save; then loads it.

Run via `make golden-port` (or directly).  Needs the game data.
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = os.path.join(ROOT, "game")
SAVE = os.path.join(GAME, "GAMES", "GAME2")
OUT1 = "/tmp/port_ui_fs1.sav"
OUT2 = "/tmp/port_ui_fs2.sav"
CHK = "/tmp/port_ui_fs_chk.png"
SHOT = "/tmp/port_ui_fs.png"

# space, space, 'O' -> load GAME2 (wilderness); then the file-menu keys, 'Q' quits.
TO_PLAY = "32,32,79"


def run_ui(save_out, tail):
    p = subprocess.run(
        [os.path.join(ROOT, "lof"), "--dir", GAME, "--headless", "--ui",
         "--save", SAVE, "--ui-save-out", save_out,
         "--ui-keys", TO_PLAY + tail, "--shot", SHOT],
        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    return p.stderr


def main():
    if not os.path.exists(SAVE):
        print("port_ui_filemenu_test: SKIP (no %s)" % SAVE)
        return 0
    rc = 0
    for f in (OUT1, OUT2):
        if os.path.exists(f):
            os.remove(f)

    # (S)ave: 'O' opens the menu, 'S' saves, 'Q' quits.
    err = run_ui(OUT1, ",79,83,81")
    saved = ("File / Menu Option" in err) and ("game saved to %s" % OUT1 in err)
    print("port_ui_filemenu_test: %s O -> (S)ave" % ("ok" if saved else "FAIL"))
    if not saved:
        sys.stderr.write(err)
        rc = 1

    size = os.path.getsize(OUT1) if os.path.exists(OUT1) else 0
    print("port_ui_filemenu_test: %s saved file non-empty (%d bytes)"
          % ("ok" if size > 0 else "FAIL", size))
    if size <= 0:
        rc = 1

    # The saved file is a valid, loadable sealed save.
    loadable = os.path.exists(OUT1) and subprocess.run(
        [os.path.join(ROOT, "lof"), "--dir", GAME, "--headless",
         "--play", "auto", "--save", OUT1, "--shot", CHK],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
    print("port_ui_filemenu_test: %s saved file loads" % ("ok" if loadable else "FAIL"))
    if not loadable:
        rc = 1

    # Determinism: a second save is byte-identical.
    run_ui(OUT2, ",79,83,81")
    same = (os.path.exists(OUT1) and os.path.exists(OUT2)
            and open(OUT1, "rb").read() == open(OUT2, "rb").read())
    print("port_ui_filemenu_test: %s save is deterministic" % ("ok" if same else "FAIL"))
    if not same:
        rc = 1

    # (L)oad reads the saved file back.
    err = run_ui(OUT1, ",79,76,81")
    loaded = ("game loaded from %s" % OUT1) in err
    print("port_ui_filemenu_test: %s O -> (L)oad" % ("ok" if loaded else "FAIL"))
    if not loaded:
        sys.stderr.write(err)
        rc = 1
    return rc


if __name__ == "__main__":
    sys.exit(main())
