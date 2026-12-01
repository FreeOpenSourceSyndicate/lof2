// lof — native drop-in replacement for LOF.EXE (Legend of Faerghail game).
//
// Does NOT run LOF.EXE.  Reads the game's data files and reproduces the engine.
// Currently implemented: the boot sequence up to and including the title
// screen; the remaining screens are filled in as the data formats are decoded.
#include "gfx.h"
#include "data.h"
#include "screens.h"
#include "font.h"
#include "char.h"
#include "dungeon.h"
#include "combat.h"
#include "monster.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace lofport;

static std::string game_dir(const char* argv0) {
    std::string p = argv0 ? argv0 : ".";
    size_t s = p.find_last_of('/');
    if (s != std::string::npos) return p.substr(0, s);
    return ".";
}

// --dump-data: print the parsed system data, proving the readers work on the
// real files without executing the originals.
static void dump_data(const std::string& dir) {
    auto cls = load_snsc(dir + "/SYST/SNSC");
    printf("SYST/SNSC: %zu classes\n", cls.size());
    for (size_t i = 0; i < cls.size(); i++)
        printf("  [%2zu] %-16s / %s\n", i, cls[i].singular.c_str(), cls[i].plural.c_str());
    for (int n = 0; n <= 7; n++) {
        char p[32]; snprintf(p, sizeof p, "/SYST/NSC%02d", n);
        auto r = load_nsc(dir + p);
        if (!r.empty()) {
            printf("SYST/NSC%02d: %zu entries; first: %s / %s\n", n, r.size(),
                   r[0].singular.c_str(), r[0].plural.c_str());
        }
    }
    for (int n = 0; n <= 7; n++) {
        char p[32]; snprintf(p, sizeof p, "/SYST/TXT%d", n);
        auto t = load_txt(dir + p);
        if (!t.empty())
            printf("SYST/TXT%d: %zu strings; first: \"%s\"\n", n, t.size(), t[0].c_str());
    }
}

// --dump-spec: decode SYST/SPEC0..7 (workstream B's reader) so the parsed
// scenario specials are visible from the shipped front-end.
static void dump_spec_files(const std::string& dir) {
    for (int n = 0; n <= 7; n++) {
        char p[32]; snprintf(p, sizeof p, "/SYST/SPEC%d", n);
        SpecTable t = load_spec(dir + p);
        if (!t.ok) continue;
        char label[32]; snprintf(label, sizeof label, "SYST/SPEC%d", n);
        dump_spec(stdout, t, label);
    }
}

// The game's software mouse cursor: a 16x16 arrow the engine draws itself over
// the current screen at the polled mouse position.  The engine never asks the
// BIOS to draw it (it only calls INT 33h fn0 "reset" and fn3 "poll"), so the
// shape is a fixed 4-plane sprite the routine at image 0x2758 blits.  It is the
// "16x16 top-left patch" that the DOSBox reference captures show: those frames
// were taken with the mouse parked at (0,0).  The emulator never draws it
// (its mouse never moves), so its frames lack the arrow.  Values were recovered
// byte-exact by dumping the decoded scratch buffer (LOF_PXDUMP) at the blit.
static const uint8_t kCursorSprite[16][16] = {
    {0xf,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {0x8,0x8,0x8,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {0,0x8,0x3,0x3,0x8,0,0,0,0,0,0,0,0,0,0,0},
    {0,0x8,0x8,0x3,0x3,0x8,0,0,0,0,0,0,0,0,0,0},
    {0,0,0x8,0x8,0x3,0x3,0,0,0,0,0,0x8,0,0,0,0},
    {0,0,0x8,0x8,0x8,0x3,0,0,0,0x8,0x3,0,0,0,0,0},
    {0x3,0,0,0,0,0x8,0x8,0,0,0x3,0x8,0,0,0,0,0},
    {0xf,0,0,0,0,0,0x8,0x3,0x8,0,0,0,0,0,0,0},
    {0xf,0x8,0x3,0x8,0,0,0x8,0x8,0x3,0,0,0,0,0,0,0},
    {0xf,0x3,0x8,0x8,0x3,0x3,0x8,0x8,0x8,0x3,0,0,0,0,0,0},
    {0x3,0xf,0x8,0x8,0x8,0x8,0x8,0,0,0x8,0x3,0,0,0,0,0},
    {0,0xf,0x3,0x8,0x8,0x8,0x8,0,0,0,0x8,0x3,0,0,0,0},
    {0,0x3,0xf,0x3,0x8,0x8,0x8,0x8,0,0,0,0x8,0x3,0,0,0},
    {0,0,0x3,0xf,0x3,0x8,0x8,0x8,0,0,0,0,0x8,0x3,0,0},
    {0,0,0,0x3,0xf,0xf,0x3,0x8,0,0,0,0,0,0x8,0x3,0},
    {0,0,0,0,0,0x3,0xf,0xf,0xf,0x3,0,0,0,0,0x8,0x3},
};
// Mask: 1 where the sprite writes a pixel (value != 0), 0 where it is
// transparent (the engine's masked blit leaves those pixels untouched).
static const uint8_t kCursorMask[16][16] = {
    {1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {1,1,1,0,0,0,0,0,0,0,0,0,0,0,0,0},
    {0,1,1,1,1,0,0,0,0,0,0,0,0,0,0,0},
    {0,1,1,1,1,1,0,0,0,0,0,0,0,0,0,0},
    {0,0,1,1,1,1,0,0,0,0,0,1,0,0,0,0},
    {0,0,1,1,1,1,0,0,0,1,1,0,0,0,0,0},
    {1,0,0,0,0,1,1,0,0,1,1,0,0,0,0,0},
    {1,0,0,0,0,0,1,1,1,0,0,0,0,0,0,0},
    {1,1,1,1,0,0,1,1,1,0,0,0,0,0,0,0},
    {1,1,1,1,1,1,1,1,1,1,0,0,0,0,0,0},
    {1,1,1,1,1,1,1,0,0,1,1,0,0,0,0,0},
    {0,1,1,1,1,1,1,0,0,0,1,1,0,0,0,0},
    {0,1,1,1,1,1,1,1,0,0,0,1,1,0,0,0},
    {0,0,1,1,1,1,1,1,0,0,0,0,1,1,0,0},
    {0,0,0,1,1,1,1,1,0,0,0,0,0,1,1,0},
    {0,0,0,0,0,1,1,1,1,1,0,0,0,0,1,1},
};

// Draw the mouse cursor at (x,y), masking out its transparent pixels.  The
// engine draws it after every other element, so it sits on top of the screen.
static void draw_cursor(Screen& s, int x, int y) {
    for (int cy = 0; cy < 16; cy++)
        for (int cx = 0; cx < 16; cx++)
            if (kCursorMask[cy][cx]) s.put(x + cx, y + cy, kCursorSprite[cy][cx]);
}

// Draw the shared in-game chrome that every explore/combat screen carries over
// the HUD background: the six-member party roster (names in CHR2's 5x5
// small-caps face, professions, the +0x1e stat number and the status word) and
// the lower-left status box (scenario, facing, Spirits, Rations).  Recovered by
// matching a DOSBox capture; the roster panel is pixel-exact.  The play screen
// and the encounter screen both draw it (the encounter oracle's panel is
// byte-identical to the play oracle's).
// The shared 3x2 party grid (cols 148/208/268, rows 9/37): each slot shows the
// name (small-caps white), the profession (black), the +0x1e stat (dark gray,
// "%d" + '%') and the status word (white).  Used by the play screen AND the
// town building screens (the character sheet shares the same grid).
static bool draw_party_grid(Screen& s, const std::string& dir,
                            const SaveGame& sg, std::string& err) {
    Font small;
    if (!small.load(dir + "/EGA/UP/CHR2", &err)) return false;
    std::vector<std::string> profs = profession_names();
    std::vector<std::string> status = status_short_names();
    static const int kColX[3] = {148, 208, 268};
    static const int kRowY[2] = {9, 37};
    int slot = 0;
    for (const SaveChar& c : sg.chars) {
        if (slot >= 6) break;
        if (c.present == 0 || c.name.empty()) continue;
        int x = kColX[slot % 3], y = kRowY[slot / 3];
        small.draw_small(s, x, y, c.name, 15);
        if (!is_nsc(c) && c.profession < profs.size()) {
            small.draw_small(s, x, y + 6, profs[c.profession], 0);
        } else {
            // An NSC (profession +0x1b == 12) or an index past the 12-entry
            // table prints two '?' glyphs (band 1 cell 36).
            small.draw_small_cell(s, x,     y + 6, 1, 36, 0);
            small.draw_small_cell(s, x + 5, y + 6, 1, 36, 0);
        }
        // Status row: the character's stat (dark gray) at x, then the status
        // word in white at x+21.  The stat is the save record's +0x1e byte,
        // which the engine prints with "%d" (disassembly 2EEC2) using CHR2
        // digit cells 27..36, followed by the '%' glyph, which the engine's
        // glyph table places in band 1 cell 37.
        int v = c.panel_stat;
        char num[8];
        int n = snprintf(num, sizeof num, "%d", v);
        for (int k = 0; k < n; k++)
            small.draw_small_cell(s, x + 5 * k, y + 12, 0, 27 + (num[k] - '0'), 8);
        small.draw_small_cell(s, x + 5 * n, y + 12, 1, 37, 8);
        // The word is the character's own status code: image 0x2EF30 reads
        // es:[bx+si+0x1f], scales it by 4 and indexes the far-pointer table at
        // ds:0x0e70 (Good/Mad/Ill/Poisn/Blnd./Stun./Stone/Dead).  It is not a
        // party-wide constant.
        size_t si = c.raw[kCharStatus1f];
        if (si < status.size())
            small.draw_small(s, x + 21, y + 12, status[si], 15);
        // The engine draws two proportional gauges under the "HT"/"HP" labels:
        // an upper bar (rows y+18..20) filled by current/max hit points and a
        // lower bar (rows y+22..24) filled by current/max magic, the latter only
        // when the character has magic (max > 0).  Both are 50 px wide at full,
        // colour 15 (pale green under the sheet's attribute palette).  Measured
        // from ref/oracle/charsheet.png: full-HP slots fill 50 px, a 9/11-HP slot
        // fills 40 px (= 9*50/11 integer division), and only magic-bearing slots
        // (Handy 1, Merlin 3, Cassandra 2) show the lower bar.
        auto rdw = [](const uint8_t* r, int o) {
            return (int)(r[o] | (r[o + 1] << 8));
        };
        int hp_cur = rdw(c.raw.data(), kCharHpCur22);
        int hp_max = rdw(c.raw.data(), kCharHpMax20);
        int hp_w = hp_max > 0 ? hp_cur * 50 / hp_max : 0;
        if (hp_w < 0) hp_w = 0;
        if (hp_w > 50) hp_w = 50;
        for (int by = 0; by < 3; by++)
            for (int bx = 0; bx < hp_w; bx++)
                s.put(x + bx, y + 18 + by, 15);
        int mp_cur = c.raw[kCharMagCur69];
        int mp_max = c.raw[kCharMagMax68];
        if (mp_max > 0) {
            int mp_w = mp_cur * 50 / mp_max;
            if (mp_w < 0) mp_w = 0;
            if (mp_w > 50) mp_w = 50;
            for (int by = 0; by < 3; by++)
                for (int bx = 0; bx < mp_w; bx++)
                    s.put(x + bx, y + 22 + by, 15);
        }
        slot++;
    }
    return true;
}

static bool draw_party_and_status(Screen& s, const std::string& dir,
                                  const SaveGame& sg, bool have_sg, std::string& err) {
    if (!have_sg) return true;
    if (!draw_party_grid(s, dir, sg, err)) return false;

    // Lower-left status box.  It is drawn with the *full* CHR1 face at a 6-px
    // pitch, five label lines at y = 136/144/160/176/184:
    //
    //   line 1  the scenario title (the region the save's location belongs to)
    //   line 2  the party facing (N/E/S/W)
    //   line 4  the in-game time of day
    //   line 6  "Spirits"  + the party's morale
    //   line 7  "Rations"  + the party's rations
    //
    // The title is the location's scenario (the ones digit indexes
    // `scenario_names()`) and the facing is the save's +0x9a6 digit byte.
    // The time-of-day word is the save's +0x9b6 index into the engine table
    // ds:0x0f04 (eight 21-char centred strings "Midnight".."Evening"); the
    // morale word is the save's +0x9ba index into ds:0x0f24 ("Good".."Bad").
    // Both port tables match the engine strings exactly.  Measured from the
    // DOSBox oracle: the time-of-day value is drawn white (index 15, same as the
    // labels); the morale and rations values are light gray (index 7).
    Font box;
    if (box.load(dir + "/EGA/UP/CHR1", &err)) {
        std::vector<std::string> scen = scenario_names();
        std::vector<std::string> face = facing_names();
        int loc = (int)save_location(sg);
        int sindex = loc % 10;   // scenario the location belongs to
        std::string title = (sindex >= 0 && sindex < (int)scen.size())
                                ? scen[sindex] : "    Scenario !!      ";
        box.draw_text(s, 6, 136, title, 15);
        std::string heading = (sg.facing < face.size())
                                  ? face[sg.facing] : "    Direction !!     ";
        box.draw_text(s, 6, 144, heading, 15);
        if (sg.time_of_day >= 0) {
            std::vector<std::string> tod = time_of_day_names();
            if (sg.time_of_day < (int)tod.size())
                box.draw_text(s, 6, 160, tod[sg.time_of_day], 15);
        }
        box.draw_text(s, 6, 176, "Spirits  ", 15);
        // The morale word follows the "Spirits" label.  The engine indexes the
        // ds:0x0f24 table (image 0x2184C) by the save's +0x9ba word; the value is
        // drawn light gray (index 7) starting one cell after the label's trailing
        // spaces, at x=60.
        if (sg.morale >= 0) {
            std::vector<std::string> morale = morale_names();
            if (sg.morale < (int)morale.size())
                box.draw_text(s, 60, 176, morale[sg.morale], 7);
        }
        box.draw_text(s, 6, 184, "Rations  ", 15);
        // The rations figure is the sum of every present character's +0x70 byte
        // (image 0x21743 accumulates es:0x70(%bx) over the six party slots and
        // prints it with "%ld" at x=60).  A save's copy is the value at save time;
        // the engine consumes rations as the party travels.
        {
            // Six slots only.  Walking every parsed record used to include the
            // world-state bytes as a bogus 7th "character" and printed 38 where
            // the oracle prints 19 (the reader bug fixed alongside this).
            long total = 0;
            for (size_t i = 0; i < sg.chars.size() && i < kSaveCharCount; i++)
                if (sg.chars[i].present) total += sg.chars[i].raw[kCharRations70];
            box.draw_text(s, 60, 184, std::to_string(total), 7);
        }
    }
    return true;
}

// Compose the in-game play screen: the static HUD background (EGA/UP/MSCR) with
// the first-person viewport tile (EGA/SUB/DPNNN) blitted into the 120x119 window
// at (10,11), then the shared party/status chrome.  `play` is the SUB-relative
// tile path (e.g. "D0/DP001"); `sg` supplies the party when `have_sg` is set.
// The window geometry, background and panel layout were recovered by matching
// the decoded assets against a DOSBox capture of save slot 2 (ref/oracle/play.png).
// Parse a `--play` view name ("D0/DP001") into its dungeon number and sprite
// index.  Returns false when the name is not of that shape, in which case no
// composite overlays apply.
static bool parse_view_name(const std::string& play, int& dungeon, int& index) {
    if (play.size() < 3 || play[0] != 'D') return false;
    char* end = nullptr;
    long d = strtol(play.c_str() + 1, &end, 10);
    if (end == play.c_str() + 1 || d < 0) return false;
    const char* dp = strstr(end, "/DP");
    if (!dp) return false;
    long i = strtol(dp + 3, &end, 10);
    if (end == dp + 3 || i < 0) return false;
    dungeon = (int)d;
    index = (int)i;
    return true;
}

static bool compose_play_screen(const std::string& dir, const std::string& play,
                                const SaveGame& sg, bool have_sg, Screen& s,
                                std::string& err, bool with_view = true) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (with_view && !blit_ega(s, dir + "/EGA/" + play, 10, 11, &err)) return false;
    // The outdoor view is a composite, so a named view must carry its side
    // pieces here too (see dungeon_view_overlays).
    int dungeon = 0, index = 0;
    if (with_view && parse_view_name(play, dungeon, index)) {
        for (const DungeonView::Overlay& ov :
             dungeon_view_overlays(dir, dungeon, index)) {
            if (!blit_ega(s, ov.path, ov.x, ov.y, &err, /*transparent=*/true))
                return false;
        }
    }
    return draw_party_and_status(s, dir, sg, have_sg, err);
}

// The character-sheet screen programs a non-standard EGA attribute palette: the
// intro/menu screens use the BIOS stock set, but the detail view reprograms the
// attribute controller (INT 10h AH=10h AL=02h) with the selectors the game
// installs at start-up (00..07, 10..17).  Under it index 8 is dark green
// (0,85,0) and index 15 pale green (170,255,170).  Recovered from the emulator's
// attribute-register dump at the sheet frame and verified against the DOSBox
// capture ref/oracle/charsheet.png (the party grid matches it index-for-index).
static const uint8_t kCharSheetAttr[16] = {
    0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07,
    0x10, 0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17,
};

// Compose the in-game character sheet (`--charsheet`): the play-screen chrome
// (MSCR + the shared 3x2 party grid) with the selected member's portrait blitted
// into the 120x119 viewport, the location/status box in the sheet's green, and
// the stat block on the right panel.  The portrait is a single sprite,
// EGA/CHAR3/CH<profession> (the emulator's open trace for the sheet opens only
// `ega\char3\ch09` for the Paladin Decker; it matches the oracle 1.0000 at
// (10,11)).  The stat text uses the engine's own format strings (image
// 0x2676e): "%-10s:" name, " a " + lower-case alignment, race-adjective +
// profession, "Rnk %02d", "Hit point %04d / %04d", "Magic.... %04d / %04d",
// "Str/Con/Dex/Int/Wis %02d", "State...  " + status, "Experience %011ld",
// "Weight... %04d / %04d" (weights divided by 10).  Text is the CHR1 full face
// at a 6-px pitch: name/options in black (0), the rest dark green (8).
static bool compose_charsheet_screen(const std::string& dir, const SaveGame& sg,
                                     bool have_sg, int member, Screen& s,
                                     std::string& err) {
    s.resize(320, 200);
    s.clear(0);
    s.pal.set_from_attr(kCharSheetAttr);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (have_sg && !draw_party_grid(s, dir, sg, err)) return false;

    const SaveChar* c = nullptr;
    if (have_sg && member >= 0 && member < (int)sg.chars.size())
        c = &sg.chars[member];
    else if (have_sg && !sg.chars.empty())
        c = &sg.chars[0];

    if (c) {
        CharSheet ch = decode_char(c->raw.data());
        const bool nsc = is_nsc(*c);
        // Portrait: the profession selects the class portrait bank.
        char ppath[64];
        snprintf(ppath, sizeof ppath, "%s/EGA/CHAR3/CH%02d", dir.c_str(),
                 (int)c->raw[kCharProf1b]);
        blit_ega(s, ppath, kViewportX, kViewportY, &err);
        err.clear();

        Font box;
        if (!box.load(dir + "/EGA/UP/CHR1", &err)) return false;

        // Location/status box, same rows as the play screen but in green (8).
        std::vector<std::string> scen = scenario_names();
        std::vector<std::string> face = facing_names();
        int loc = (int)save_location(sg);
        int sindex = loc % 10;
        std::string title = (sindex >= 0 && sindex < (int)scen.size())
                                ? scen[sindex] : "    Scenario !!      ";
        box.draw_text(s, 6, 136, title, 8);
        std::string heading = (sg.facing < face.size()) ? face[sg.facing]
                                                        : "    Direction !!     ";
        box.draw_text(s, 6, 144, heading, 8);
        if (sg.time_of_day >= 0) {
            std::vector<std::string> tod = time_of_day_names();
            if (sg.time_of_day < (int)tod.size())
                box.draw_text(s, 6, 160, tod[sg.time_of_day], 8);
        }
        box.draw_text(s, 6, 176, "Spirits  ", 8);
        box.draw_text(s, 6, 184, "Rations  ", 8);

        // Stat block.
        std::vector<std::string> align = alignment_lower_names();
        std::vector<std::string> adj = race_adjective_names();
        std::vector<std::string> prof = profession_names();
        std::vector<std::string> status = status_short_names();
        uint8_t ai = c->raw[0x19];
        uint8_t ri = c->raw[0x1a];
        uint8_t pi = c->raw[0x1b];

        char line[128];
        // Name (black) then ": a <alignment>" (green).
        snprintf(line, sizeof line, "%-10s:", c->name.c_str());
        box.draw_text(s, 139, 92, line, 0);
        std::string al = (ai < align.size()) ? align[ai] : "??";
        if (nsc) box.draw_text(s, 205, 92, " a non-player-character.", 8);
        else box.draw_text(s, 205, 92, " a " + al, 8);
        // Race-adjective + profession, the same table the party grid uses.  (The
        // engine selects the profession string from a table indexed by
        // record[+0x18]; the plain profession table matches the grid, so that is
        // what is used here.  A gender-variant table is visible in the
        // disassembly but its exact selection is not reproduced — see BLK-M.)
        std::string race = (ri < adj.size()) ? adj[ri] : "??";
        std::string pr = (pi < prof.size()) ? prof[pi] : "??";
        box.draw_text(s, 139, 100, race + pr, 8);

        // Labels are green (8), values (and their separators) black (0), both at
        // the engine's column positions.
        box.draw_text(s, 139, 116, "Rnk ", 8);
        snprintf(line, sizeof line, "%02d  ", ch.level17);
        if (nsc) box.draw_text(s, 163, 116, "??  ", 0);
        else box.draw_text(s, 163, 116, line, 0);
        box.draw_text(s, 187, 116, "Hit point ", 8);
        snprintf(line, sizeof line, "%04d / %04d", ch.hp_cur, ch.hp_max);
        box.draw_text(s, 247, 116, line, 0);
        box.draw_text(s, 187, 124, "Magic.... ", 8);
        snprintf(line, sizeof line, "%04d / %04d", ch.mag_cur69, ch.mag_max68);
        if (nsc) box.draw_text(s, 247, 124, "???? / ????", 0);
        else box.draw_text(s, 247, 124, line, 0);
        box.draw_text(s, 139, 132, "Str ", 8);
        snprintf(line, sizeof line, "%02d", ch.str45);
        box.draw_text(s, 163, 132, line, 0);
        box.draw_text(s, 139, 140, "Con ", 8);
        snprintf(line, sizeof line, "%02d  ", ch.con44);
        if (nsc) box.draw_text(s, 163, 140, "??  ", 0);
        else box.draw_text(s, 163, 140, line, 0);
        {
            std::string st = (c->raw[kCharStatus1f] < status.size())
                                 ? status[c->raw[kCharStatus1f]] : "??";
            box.draw_text(s, 187, 140, "State...  ", 8);
            box.draw_text(s, 247, 140, st, 0);
        }
        box.draw_text(s, 139, 148, "Dex ", 8);
        snprintf(line, sizeof line, "%02d  ", ch.dex46);
        if (nsc) box.draw_text(s, 163, 148, "??  ", 0);
        else box.draw_text(s, 163, 148, line, 0);
        box.draw_text(s, 187, 148, "Experience ", 8);
        snprintf(line, sizeof line, "%011ld", (long)ch.exp);
        if (nsc) box.draw_text(s, 253, 148, "???????????", 0);
        else box.draw_text(s, 253, 148, line, 0);
        box.draw_text(s, 139, 156, "Int ", 8);
        snprintf(line, sizeof line, "%02d", ch.int47);
        box.draw_text(s, 163, 156, line, 0);
        box.draw_text(s, 139, 164, "Wis ", 8);
        snprintf(line, sizeof line, "%02d  ", ch.wis48);
        if (nsc) box.draw_text(s, 163, 164, "??  ", 0);
        else box.draw_text(s, 163, 164, line, 0);
        box.draw_text(s, 187, 164, "Weight... ", 8);
        snprintf(line, sizeof line, "%04d / %04d", ch.weight_cur / 10,
                 ch.weight_max / 10);
        box.draw_text(s, 247, 164, line, 0);

        box.draw_text(s, 139, 172, "(E)xchange gold/rations", 0);
        box.draw_text(s, 139, 180, "(S)how next page", 0);
        box.draw_text(s, 139, 188, "(C)ontinue", 0);
    }
    return true;
}


// One enemy group on the encounter screen: the monster record id in the
// scenario's SYST/NSC<dd> table (which selects the plural name and, via the
// record's +0x48 field, the CHAR0 sprite) plus the group's size and rank.
struct EncounterGroup {
    int rec = 12;             // NSC00 record (12 = Mercenary, the pinned oracle)
    uint32_t count = 4;
    uint32_t rank = 2;
};

// Compose the wandering-monster encounter screen: the same HUD background, the
// party/status chrome, and a first-person viewport holding the encountered
// monster's sprite.  The engine reads the monster table SYST/NSC<scenario>
// during the encounter, picks one record per enemy group, and blits its creature
// sprite (NSC[record].+0x48 -> EGA/CHAR0/CH<nn>, e.g. Mercenary = record 12 ->
// CH24); each group also prints a "N <Plural> (Rnk R)" line, one per 8-px row
// from y=108, under the intro line.  The CHAR0 bank is the engine's own choice
// here: the emulator's open trace for the oracle encounter shows
// `ega\char0\ch24` (LOF_I21=1).
//
// The sprite is a full 120x119 cell blitted plainly at the viewport origin
// (10,11).  Verified against the emulator's encounter frames: the viewport is
// 1.0000 for both the Mercenary (ref/oracle/combat.png, CHAR0/CH24) and a
// second encounter (CHAR0/CH26); the whole-screen residue is only the
// party/status values a save does not carry, as on the play screen.
static bool compose_encounter_screen(const std::string& dir, const char* intro,
                                     const std::vector<EncounterGroup>& groups,
                                     const std::vector<SnsRecord>& roster, int sprite_ch,
                                     const SaveGame& sg, bool have_sg,
                                     Screen& s, std::string& err) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;

    // Monster sprite: the creature's 120x119 first-person cell
    // (EGA/CHAR0/CH<nn>) blitted at the viewport origin.
    char spath[64];
    snprintf(spath, sizeof spath, "%s/EGA/CHAR0/CH%02d", dir.c_str(), sprite_ch);
    if (!blit_ega(s, spath, kViewportX, kViewportY, &err)) return false;

    if (!draw_party_and_status(s, dir, sg, have_sg, err)) return false;

    // Encounter text, in CHR1's full face at a 6-px pitch, x=139: the intro
    // line and "What will you do ?" in colour 8, each group line's count/name
    // in colour 8 with its " (Rnk R)" tail black (0), and the four action
    // choices black.  Group lines start at y=108, one per 8-px row.
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    font.draw_text(s, 139, 92, intro, 8);
    for (size_t g = 0; g < groups.size(); g++) {
        const EncounterGroup& grp = groups[g];
        std::string plural = (grp.rec >= 0 && grp.rec < (int)roster.size())
                                 ? roster[grp.rec].plural : "Monsters";
        std::string line = combat_group_line(grp.count, plural, grp.rank);
        int y = 108 + 8 * (int)g;
        size_t rnk = line.find(" (Rnk");
        if (rnk == std::string::npos) {
            font.draw_text(s, 139, y, line, 8);
        } else {
            font.draw_text(s, 139, y, line.substr(0, rnk), 8);
            font.draw_text(s, 139 + 6 * (int)rnk, y, line.substr(rnk), 0);
        }
    }
    font.draw_text(s, 139, 132, combat_prompt_names().at(0), 8);
    const std::vector<std::string>& actions = combat_action_names();
    for (size_t i = 0; i < actions.size(); i++)
        font.draw_text(s, 139, 156 + 8 * (int)i, actions[i], 0);
    return true;
}

// The give-artefact (amulet) page shown when leaving town for the first time:
// the play-screen chrome (MSCR + the town viewport + the party panel) with the
// engine's narration in the right-hand text block (CHR1, x=139).  The text is
// the engine's own: "On starting your journey, you receive an amulet from a
// town guard. A gift from the Count." (word-wrapped to three 29-cell lines),
// "You find an artefact:", "The Amulet", "Who should receive that (1-6)?",
// "(L)eave it".  Line rows are 92/100/108/116 then 132/148/164 -- verified by
// diffing the archived capture ref/emu/amulet_newgame.png against MSCR (the
// text region is uniform MSCR index 7 except the glyphs).  The narration and
// the two prompts are light green, the artefact name and "(L)eave it" black.
// The viewport is TWN00 (the town scene; the capture overlays a town-guard
// sprite, a follow-up).  Verified by ink mask (palette-independent) in
// tests/port_amulet_test.py.
static bool compose_amulet_screen(const std::string& dir, const SaveGame& sg,
                                  bool have_sg, Screen& s, std::string& err) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(s, dir + "/EGA/TWN/TWN00", kViewportX, kViewportY, &err))
        return false;
    if (!draw_party_and_status(s, dir, sg, have_sg, err)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    font.draw_text(s, 139, 92,  "On starting your journey, you", 10);
    font.draw_text(s, 139, 100, "receive an amulet from a town", 10);
    font.draw_text(s, 139, 108, "guard. A gift from the Count.", 10);
    font.draw_text(s, 139, 116, "You find an artefact:", 10);
    font.draw_text(s, 139, 132, "The Amulet", 0);
    font.draw_text(s, 139, 148, "Who should receive that (1-6)?", 10);
    font.draw_text(s, 139, 164, "(L)eave it", 0);
    return true;
}

// Compose the per-round combat decision screen.  It is the encounter screen
// (identical viewport and left panel) with the right-hand text block replaced
// by the round-decision list.  The row layout is the engine's own printf
// sequence at image 0x18734 (see docs/notes-maintainer-decision.md):
//
//   "%ld"        the 1-based party index, colour 8, x=139, rows 116+8*n
//   "%-10s "     the name, colour 8, x=145
//   rank abbrev  the 4-entry far-pointer table at ds:0x0eb0 selected by the
//                character's +0x24 byte (KIL/ATK/DEF/RET), black, x=211
//   action word  the 5-entry table at ds:0x0ec0 selected by +0x0f
//                (Defends/Attacks/Stalks/Use object/Cast Spell), colour 8, x=235
//   trailing     the engine prints "@ %ld" (ds:0x6fe6/0x6fec) right after the
//                10-cell action column, i.e. at x=295, with (+0x0d + 1) when
//                +0x16 == 0xff, else (+0x16 + 1).  '@' and ' ' have no glyph in
//                the text face but still advance 6 px each, so the number inks
//                at x=307 (measured ink x308..311), colour 8.
//
// The header ("Please make your decision" / "for the next round!") is at y=92
// and 100; the column header ("Name       HP   W P B Attack" + rule) at y=108
// and 116 is only drawn on the round-result screen, not here.  The footer is
// "(A)ttack!" at y=172 and "(Q)uick combat" at y=180, black.
static bool compose_decision_screen(const std::string& dir, int sprite_ch,
                                    const SaveGame& sg, bool have_sg, Screen& s,
                                    std::string& err) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    char spath[64];
    snprintf(spath, sizeof spath, "%s/EGA/CHAR0/CH%02d", dir.c_str(), sprite_ch);
    if (!blit_ega(s, spath, kViewportX, kViewportY, &err)) return false;
    if (!draw_party_and_status(s, dir, sg, have_sg, err)) return false;

    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    font.draw_text(s, 139, 92, "Please make your decision", 8);
    font.draw_text(s, 139, 100, "for the next round!", 8);

    const std::vector<std::string> abbrev = combat_abbrev_names();
    const std::vector<std::string> actions = action_names();
    for (size_t i = 0; i < sg.chars.size() && i < 6; i++) {
        const SaveChar& c = sg.chars[i];
        // Row filter, image 0x18798/0x1879E: slot present and +0x1f < 5.
        if (!c.present || c.raw[kCharStatus1f] >= 5) continue;
        int y = 116 + 8 * (int)i;
        font.draw_text(s, 139, y, std::to_string(i + 1), 8);
        font.draw_text(s, 145, y, c.name, 8);
        uint8_t rank = c.raw[0x24];
        if (rank < abbrev.size())
            font.draw_text(s, 211, y, abbrev[rank], 0);
        // Image 0x18839: `cmp byte es:[bx+0x49],0 / je <action word>` — any
        // non-zero +0x49 replaces the action column with the fixed string
        // ds:0x6ff2 ("is out of action.") and skips the number.
        if (c.raw[kCharOutOfAction49] != 0) {
            font.draw_text(s, 235, y, "is out of action.", 8);
            continue;
        }
        uint8_t act = c.raw[0x0f];
        if (act < actions.size())
            font.draw_text(s, 235, y, actions[act], 8);
        // The action word is a "%-10s " field, so the trailing "@ %ld" starts
        // 10 cells (60 px) past x=235; '@' and ' ' advance 6 px uninked each,
        // leaving the number at x=307.
        const int kTrailX = 295 + 2 * 6;
        if (c.raw[0x16] == 0xff) {
            // Image 0x186f3: only when signed(+0x0d) is in 0..2 and +0x0f != 0.
            int8_t d = (int8_t)c.raw[0x0d];
            if (d >= 0 && d <= 2 && c.raw[0x0f] != 0)
                font.draw_text(s, kTrailX, y, std::to_string(d + 1), 8);
        } else {
            font.draw_text(s, kTrailX, y, std::to_string(c.raw[0x16] + 1), 8);
        }
    }
    font.draw_text(s, 139, 172, "(A)ttack!", 0);
    font.draw_text(s, 139, 180, "(Q)uick combat", 0);
    return true;
}

// One row of the round-result table: the values the engine's combat resolver
// produces for a party member.  These are the engine's four per-round arrays
// (docs/notes-b.md, "The four per-character arrays"): W = party_seg[i*2+0x5608],
// P = [i*2+0x5609], B = [i+0x224], Attack = [i+0x3d48] unless char +0x49 != 0,
// which is the out-of-action "-".
struct RoundRow {
    int  hp_delta = 0;
    bool w = false, p = false, b = false;
    int  attack = 1;
};

// Compose the round-result screen ("The result of this round:").  It is the
// encounter chrome (MSCR + the creature cell + the party/status panel) with the
// melee table in the right-hand text block.  Layout is the engine's own draw
// sequence at image 0x1867D..0x189F6 (docs/notes-b.md, "round-result printer"):
//
//   "The result of this round:"             newline 1, colour 8
//   "Name       HP   W P B Attack"          newline 1, colour 0
//   "---------- ---- - - - -------"         newline 1, colour 0
//   per present member i, starting at the row after the rule (y=124+8i):
//     "%-10s "  the name                    colour 8, x=139 (11 cells -> x=205)
//     "%4ld "   the HP change               colour 8, right-aligned in 4 cells
//     "* "/"- " W, P, B                     colour 8, x=235/247/259
//     "Passed"/"Failed"/"-"                 colour 8, x=271
//   "(C)ontinue"                            colour 0, y=180
//
// The three leading arguments of the drawer (lcall 0x18d,0x16a8) are
// (offset, segment, newline); the "style" values in the listing are the
// newline flag, not a colour or a face.  The colour is a separate global set by
// lcall 0x18d,0x175a (image 0x302A, table cs:0x174c).  Rows advance because the
// row's last draw ("Passed"/"Failed"/"-") sets newline=1.
static bool compose_round_result_screen(const std::string& dir, int sprite_ch,
                                        const SaveGame& sg, bool have_sg,
                                        const std::vector<RoundRow>& rows,
                                        Screen& s, std::string& err) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    char spath[64];
    snprintf(spath, sizeof spath, "%s/EGA/CHAR0/CH%02d", dir.c_str(), sprite_ch);
    if (!blit_ega(s, spath, kViewportX, kViewportY, &err)) return false;
    if (!draw_party_and_status(s, dir, sg, have_sg, err)) return false;

    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    font.draw_text(s, 139, 92, "The result of this round:", 8);
    font.draw_text(s, 139, 108, "Name       HP   W P B Attack", 0);
    font.draw_text(s, 139, 116, "---------- ---- - - - -------", 0);

    size_t r = 0;
    for (size_t i = 0; i < sg.chars.size() && i < 6; i++) {
        if (!sg.chars[i].present) continue;
        const RoundRow row = r < rows.size() ? rows[r] : RoundRow();
        r++;
        int y = 124 + 8 * (int)i;
        font.draw_text(s, 139, y, sg.chars[i].name, 8);
        // "%4ld " field: right-aligned in four 6-px cells.
        std::string hp = std::to_string(row.hp_delta);
        int hx = 205 + 6 * (4 - (int)hp.size());
        if (hx < 205) hx = 205;
        font.draw_text(s, hx, y, hp, 8);
        font.draw_text(s, 235, y, row.w ? "*" : "-", 8);
        font.draw_text(s, 247, y, row.p ? "*" : "-", 8);
        font.draw_text(s, 259, y, row.b ? "*" : "-", 8);
        font.draw_text(s, 271, y,
                       row.attack == 0 ? "Failed"
                                       : (row.attack == 1 ? "Passed" : "-"), 8);
    }
    font.draw_text(s, 139, 180, "(C)ontinue", 0);
    return true;
}

// Compose the main menu screen: the static artwork EGA/UP/MSCR (the full
// 320x200 background, which already contains the menu frame), the town scene
// painted into the left viewport, and the menu text in the engine's own font.
// Positions and strings were recovered by template-matching the decoded assets
// and font glyphs against a DOSBox capture of the menu.
static bool compose_menu_screen(const std::string& dir, Screen& menu, std::string& err) {
    menu.resize(320, 200);
    menu.clear(0);
    if (!blit_ega(menu, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(menu, dir + "/EGA/TWN/TWN03", kViewportX, kViewportY, &err)) return false;
    // Menu text.  The greeting and "(C)ontinue" are drawn white (index 15) on
    // the gray (7) panel, while the option list is black (0).  Entries are on
    // 8px rows at x=139 with a blank row after "(R)est", 6px glyph advance.
    Font font;
    if (font.load(dir + "/EGA/UP/CHR1", &err)) {
        font.advance = 6;
        font.draw(menu, 139, 92, "Welcome, hardy", 15);
        font.draw(menu, 139, 100, "adventurers!", 15);
        static const struct { int y; const char* text; } kEntries[] = {
            {116, "(P)ick-pocket"}, {124, "(R)est"},
            {140, "(L)ook for new character"}, {148, "(E)rase a character"},
            {156, "(A)dd a new character"}, {164, "(D)ismiss a character"},
            {172, "(O)pen file"},
        };
        for (const auto& e : kEntries)
            font.draw(menu, 139, e.y, e.text, 0);
        font.draw(menu, 139, 188, "(C)ontinue", 15);
    }
    return true;
}

// One text row of a town/building screen: y position, string, and colour
// (15 = white, 0 = black).
struct TownTextRow { int y; const char* text; uint8_t idx; };

// Compose a town-style screen: the HUD background (EGA/UP/MSCR), a town scene
// tile (EGA/TWN/<tile>) in the 120x119 viewport at (10,11), then the engine's
// message + option text in CHR1's full face at a 6-px pitch, x=139.  Every
// town building shares this layout; only the viewport tile and the text rows
// differ.  The viewport tile is the building's exterior art: TWN00 is the
// town-menu street, TWN01/02/04 are the Emporium/Bank/House exteriors.
static bool compose_building_screen(const std::string& dir, const char* tile,
                                    const TownTextRow* rows, size_t n,
                                    Screen& s, std::string& err,
                                    const SaveGame* sg = nullptr) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(s, dir + "/EGA/TWN/" + tile, 10, 11, &err)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    for (size_t i = 0; i < n; i++)
        font.draw_text(s, 139, rows[i].y, rows[i].text, rows[i].idx);
    // The 3x2 party grid sits in the top-right (y 9..49), clear of the text
    // (y >= 88); the building screens show it exactly like the play screen.
    if (sg && !draw_party_grid(s, dir, *sg, err)) return false;
    return true;
}

// The town name shown on entering a town is selected by the engine from the
// loaded save, not hardcoded.  The town routine (image 0x53E0) tests the 32-bit
// cell es:[0x460e] (via [ds:0xaf48]) and prints "Thyn." when it is nonzero and
// "Cyldane." when it is zero -- the only two names in the EXE (ds:0x5A39 /
// ds:0x5A40).  The save loader (image 0x1C952) fills that cell with the
// sign-extended 16-bit word at save offset 0x9a4, so the selector is exactly
// "is the word at 0x9a4 nonzero".  With no readable save the boot initialiser
// (image 0x179) leaves the cell at 1, i.e. "Thyn.".
static const char* town_name_from_save(const std::string& save_path) {
    FILE* f = save_path.empty() ? nullptr : fopen(save_path.c_str(), "rb");
    if (!f) return "Thyn";
    uint8_t b[2] = {0, 0};
    bool got = fseek(f, 0x9a4, SEEK_SET) == 0 && fread(b, 1, 2, f) == 2;
    fclose(f);
    if (!got) return "Thyn";
    return (b[0] | (b[1] << 8)) ? "Thyn" : "Cyldane";
}

// Compose the in-game town screen (the building menu you get on entering a
// town): MSCR + the street viewport EGA/TWN/TWN00 + the message and building
// list.  Recovered by template-matching the decoded assets and font glyphs
// against the emulator's town frame (tests/golden_test.sh scenario `town`):
// every glyph matches a CHR1 cell exactly.  `name` is the town name the engine
// selects from the save (see town_name_from_save).
static bool compose_town_screen(const std::string& dir, const char* name,
                                Screen& town, std::string& err,
                                const SaveGame* sg = nullptr) {
    std::string row = std::string(name) + ". Which building do you";
    TownTextRow kText[] = {
        { 92, "You enter the proud town of", 15},
        {100, row.c_str(), 15},
        {108, "want to visit?", 15},
        {132, "(E)mporium", 0},
        {140, "(B)ank", 0},
        {156, "(I)nn", 0},
        {164, "(H)ouse of trades", 0},
        {172, "(T)emple", 0},
        {188, "(C)ontinue", 15},
    };
    return compose_building_screen(dir, "TWN00", kText,
                                   sizeof(kText) / sizeof(kText[0]), town, err, sg);
}

// Compose the Emporium screen: MSCR + the shop exterior EGA/TWN/TWN01 + the
// shopkeeper's greeting and the buy/sell/repair/gather menu.  Decoded from the
// emulator's `shop` golden frame (tests/golden_test.sh scenario `shop`); the
// greeting ("Well hi, wealthy heroes, what / would you like, huh?") is drawn
// white (15) on the light-gray MSCR box, the options black (0).  The strings
// are the engine's own (LOF.EXE ds:0x5B71/0x5B8B/0x5BA5/...); the greeting
// wraps after "what" (the engine's own row break, not a reflow).
static bool compose_emporium_screen(const std::string& dir, Screen& s, std::string& err,
                            const SaveGame* sg = nullptr) {
    static const TownTextRow kText[] = {
        { 92, "Well hi, wealthy heroes, what", 15},
        {100, "would you like, huh?", 15},
        {116, "(B)uy wares", 0},
        {124, "(S)ell wares", 0},
        {140, "(R)epair wares", 0},
        {156, "(G)ather gold", 0},
        {172, "(C)ontinue", 15},
    };
    return compose_building_screen(dir, "TWN01", kText,
                                   sizeof(kText) / sizeof(kText[0]), s, err, sg);
}

// The Emporium buy list, shown after (B)uy -> pick a character (image 0x6c60):
//   "%-10s:" + " Gold:" + "%05ld"          (buyer name + gold, colour 5)
//   "Weight...:  " + "%04d/%04d"           (carried/max weight, /10)
//   " " + "%c" + "%-15s" + "%4d$ %3dlb"    (row number, name, price, weight) x8
//   "(C)ontinue"
// The 8 rows are the shop's carried items in item-index order (stock != 0).  The
// strings are the engine's own (ds:0x4458 "%-10s:", 0x445f " Gold:", 0x4466
// "%05ld", 0x446c "Weight...:  ", 0x4479 "%04d/%04d", 0x4483 "%c", 0x4495
// "%-15s", 0x449b "%4d$ %3dlb").  Drawn in the building text area (x=139).
static bool compose_emporium_buy_screen(const std::string& dir, int char_idx,
                                        const SaveGame& sg, const ShopData& shop,
                                        Screen& s, std::string& err) {
    if (!compose_building_screen(dir, "TWN01", nullptr, 0, s, err, &sg)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    if (char_idx < 0 || char_idx >= (int)sg.chars.size()) { err = "bad character"; return false; }
    const SaveChar& c = sg.chars[char_idx];
    auto u16 = [&](int o) { return (int)(c.raw[o] | (c.raw[o + 1] << 8)); };
    auto u32 = [&](int o) {
        return (long)(c.raw[o] | (c.raw[o + 1] << 8) | (c.raw[o + 2] << 16) |
                      ((unsigned)c.raw[o + 3] << 24));
    };
    char buf[96];
    // Header 1: "<name>:" black (0), " Gold:" white (15), the value black (0).
    // (Colours matched to the DOSBox capture; the disasm's 0x175a colour index
    // does not map directly to the EGA attribute, so these are empirical.)
    snprintf(buf, sizeof buf, "%-10s:", c.name.c_str());
    font.draw_text(s, 139, 92, buf, 0);
    font.draw_text(s, 205, 92, " Gold:", 15);
    snprintf(buf, sizeof buf, "%05ld", u32(kCharGold72));
    font.draw_text(s, 241, 92, buf, 0);
    // Header 2: "Weight...:  <cur>/<max>" all black (0).
    snprintf(buf, sizeof buf, "Weight...:  %04d/%04d",
             u16(kCharWeight66) / 10, u16(kCharWeight64) / 10);
    font.draw_text(s, 139, 100, buf, 0);
    // 8 item rows: number grey (8) @139, name white (15) @151, price "$" black
    // (0) right-aligned so the digits land at x=259, weight "lb" black @277.
    std::vector<int> carried;
    for (int i = 1; i <= (int)kItemCount && (int)carried.size() < 8; i++)
        if (shop.carries(i)) carried.push_back(i);
    for (int r = 0; r < 8; r++) {
        int y = 108 + r * 8;
        snprintf(buf, sizeof buf, "%d", r + 1);
        font.draw_text(s, 139, y, buf, 8);
        if (r < (int)carried.size()) {
            const ItemRecord* it = item_by_index(carried[r]);
            font.draw_text(s, 151, y, it ? it->name : "?", 15);
            snprintf(buf, sizeof buf, "%4d$", it ? it->price : 0);
            font.draw_text(s, 241, y, buf, 0);
            snprintf(buf, sizeof buf, "%3dlb", it ? it->weight / 10 : 0);
            font.draw_text(s, 277, y, buf, 0);
        }
    }
    font.draw_text(s, 139, 180, "(C)ontinue", 0);
    return true;
}

// Compose the Bank screen: MSCR + the bank exterior EGA/TWN/TWN02 + the
// teller's greeting and the account menu.  Strings are the engine's own
// (LOF.EXE ds:0x631C/0x634D/...); decoded from the emulator's Bank frame.
static bool compose_bank_screen(const std::string& dir, Screen& s, std::string& err,
                        const SaveGame* sg = nullptr) {
    static const TownTextRow kText[] = {
        { 92, "Greetings, brave heroes, what", 15},
        {100, "can we do for you?", 15},
        {124, "(D)eposit/open account", 0},
        {132, "(W)ithdraw/close account", 0},
        {140, "(E)xamine accounts", 0},
        {156, "(J)oint deposit", 0},
        {172, "(C)ontinue", 15},
    };
    return compose_building_screen(dir, "TWN02", kText,
                                   sizeof(kText) / sizeof(kText[0]), s, err, sg);
}

// Compose the House of trades screen: MSCR + the hall exterior EGA/TWN/TWN04 +
// the Board's greeting and the training menu.  Strings are the engine's own
// (LOF.EXE ds:0x6855/0x686F/0x688C/...); decoded from the emulator's frame.
static bool compose_house_screen(const std::string& dir, Screen& s, std::string& err,
                         const SaveGame* sg = nullptr) {
    static const TownTextRow kText[] = {
        { 92, "The Grand Board of Trades", 15},
        {100, "greets you in Thyn.", 15},
        {108, "Welcome!", 15},
        {124, "(T)raining", 0},
        {132, "(L)earn magic spells", 0},
        {140, "(A)nother language", 0},
        {156, "(J)oint deposit", 0},
        {172, "(C)ontinue", 15},
    };
    return compose_building_screen(dir, "TWN04", kText,
                                   sizeof(kText) / sizeof(kText[0]), s, err, sg);
}

// The House (L)earn sub-prompt over the House screen (TWN04).  stage 0 asks
// "Who would like to learn magic spells (1-6)?" (engine strings ds:0x4bfa
// "Who would like to learn " + 0x4c13 "magic spells " + 0x4c2d " (1-6)?").
// After a character is chosen the gate decides: Ok -> "The Wise demand for N
// new spells C$," + "who'll pay that (1-6)?" (ds:0x4da6 / 0x4cfe); otherwise
// the engine's reason ("... needs at least a spellbook!", 0x4d15/0x4d2c/0x4d35,
// or "cannot, at the moment, learn new spells.", 0x4d52/0x4d6d/0x4d94).  Text is
// drawn in the shared building-text area (x=139, 8-px rows from y=92).
static bool compose_house_learn_screen(const std::string& dir, int stage,
                                       const SaveGame& sg, int char_idx,
                                       int n, int cost, LearnGate gate,
                                       Screen& s, std::string& err) {
    // Viewport + party grid only (no greeting: the prompt replaces the Board's
    // greeting text, so it must not overlap it).
    if (!compose_building_screen(dir, "TWN04", nullptr, 0, s, err, &sg)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    if (stage == 0) {
        font.draw_text(s, 139, 92, "Who would like to learn", 15);
        font.draw_text(s, 139, 100, "magic spells (1-6)?", 15);
        font.draw_text(s, 139, 124, "(C)ontinue", 0);
        return true;
    }
    std::string name;
    if (char_idx >= 0 && char_idx < (int)sg.chars.size()) name = sg.chars[char_idx].name;
    if (gate == LearnGate::NoSpellbook) {
        font.draw_text(s, 139, 92, "In order to learn new", 15);
        font.draw_text(s, 139, 100, "spells, " + name + " needs at least", 15);
        font.draw_text(s, 139, 108, "a spellbook!", 15);
    } else if (gate == LearnGate::NoCapacity) {
        font.draw_text(s, 139, 92, "The Grand Board of Trades", 15);
        font.draw_text(s, 139, 100, "announces that " + name + " cannot,", 15);
        font.draw_text(s, 139, 108, "at the moment, learn new", 15);
        font.draw_text(s, 139, 116, "spells.", 15);
    } else {
        font.draw_text(s, 139, 92, "The Wise demand for " + std::to_string(n), 15);
        font.draw_text(s, 139, 100, "new spells " + std::to_string(cost) + "$,", 15);
        font.draw_text(s, 139, 108, "who'll pay that (1-6)?", 15);
    }
    font.draw_text(s, 139, 124, "(C)ontinue", 0);
    return true;
}

// Compose the Temple screen: MSCR + the temple exterior EGA/TWN/TWN05 in the
// viewport + the priest's greeting and the temple menu.  The exterior tile is a
// full 120x119 cell blitted at the viewport origin, pixel-exact against the
// emulator's `temple_bldg` frame.  Strings are the engine's own
// (LOF.EXE ds:0x5086/0x5095/0x50a3/0x50b4/0x50ce/0x50de).
static bool compose_temple_screen(const std::string& dir, Screen& s, std::string& err,
                          const SaveGame* sg = nullptr) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(s, dir + "/EGA/TWN/TWN05", kViewportX, kViewportY, &err)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    static const TownTextRow kText[] = {
        { 92, "welcome to our", 15},
        {100, "Great Temple!", 15},
        {116, "(H)eal character", 0},
        {124, "(R)evive a dead character", 0},
        {140, "(J)oint deposit", 0},
        {156, "(C)ontinue", 15},
    };
    for (const auto& r : kText)
        font.draw_text(s, 139, r.y, r.text, r.idx);
    if (sg && !draw_party_grid(s, dir, *sg, err)) return false;
    return true;
}

// The Temple's (H)eal / (R)evive options open a character-selection sub-prompt
// over the *same* viewport (the priest's question replaces the greeting).  The
// question strings are the engine's own (LOF.EXE ds:0x5106 "Whose wounds should"
// / 0x511a "we heal (1-6)?" for heal; ds:0x50e9 "Who should be revived" /
// 0x50fe "(1-6)?" for revive), drawn white (15) on the light-gray box; the only
// option row is "(C)ontinue" (black, 0) at y=116.  Verified against the emulator
// `temple_heal`/`temple_revive` frames (ref/oracle/temple_heal.png,
// temple_revive.png).
static bool compose_temple_prompt(const std::string& dir, const char* line0,
                                  const char* line1, Screen& s, std::string& err,
                                  const SaveGame* sg = nullptr) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(s, dir + "/EGA/TWN/TWN05", kViewportX, kViewportY, &err)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    font.draw_text(s, 139, 92, line0, 15);
    font.draw_text(s, 139, 100, line1, 15);
    font.draw_text(s, 139, 116, "(C)ontinue", 0);
    if (sg && !draw_party_grid(s, dir, *sg, err)) return false;
    return true;
}

// The Inn's (R)est option: the innkeeper's question over the *same* viewport
// (the Inn screen is the main menu, so the viewport is the menu's scrolled TWN03
// blit, x0=16).  The question and the (S)/(W)/(J) options are the engine's own
// (LOF.EXE ds:0x49d5 "Would you like a simple" / 0x49ed "nights rest, or do you
// also" / 0x4a09 "wish to have all rations" / 0x4a22 "replenished?" /
// 0x4a2f "(S)imple nights stay" / 0x4a44 "(W)ith replenished rations"), drawn
// white (15) for the question and "(C)ontinue" and black (0) for the three
// option rows.  Verified against the emulator `inn_rest` frame
// (ref/oracle/inn_rest.png).
static bool compose_inn_rest_screen(const std::string& dir, Screen& s, std::string& err,
                                    const SaveGame* sg = nullptr) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(s, dir + "/EGA/TWN/TWN03", kViewportX, kViewportY, &err)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    static const TownTextRow kText[] = {
        { 92, "Would you like a simple", 15},
        {100, "nights rest, or do you also", 15},
        {108, "wish to have all rations", 15},
        {116, "replenished?", 15},
        {132, "(S)imple nights stay", 0},
        {140, "(W)ith replenished rations", 0},
        {156, "(J)oint deposit", 0},
        {172, "(C)ontinue", 15},
    };
    for (const auto& r : kText)
        font.draw_text(s, 139, r.y, r.text, r.idx);
    if (sg && !draw_party_grid(s, dir, *sg, err)) return false;
    return true;
}

// The Inn's "who pays" prompt, shown after choosing (S)imple nights stay: the
// engine prints "A nights stay and meal costs <n>g," (wrapped) then "who pays
// (1-6)?" over the same MSCR + TWN03 chrome as --inn-rest.  The price is the
// engine's computed value ("A nights stay and meal " + "costs " + n + "g,",
// strings 0x412bf/0x412d7); its formula is not yet derived, so it is a
// parameter (default 2 = the 1-member oracle `ref/emu/inn_rest_pay.png`).
static bool compose_inn_rest_pay_screen(const std::string& dir, int cost, Screen& s,
                                        std::string& err,
                                        const SaveGame* sg = nullptr) {
    s.resize(320, 200);
    s.clear(0);
    if (!blit_ega(s, dir + "/EGA/UP/MSCR", 0, 0, &err)) return false;
    if (!blit_ega(s, dir + "/EGA/TWN/TWN03", kViewportX, kViewportY, &err)) return false;
    Font font;
    if (!font.load(dir + "/EGA/UP/CHR1", &err)) return false;
    font.draw_text(s, 139, 92, "A nights stay and meal costs", 15);
    char buf[24];
    std::snprintf(buf, sizeof buf, "%dg,", cost);
    font.draw_text(s, 139, 100, buf, 15);
    font.draw_text(s, 139, 108, "who pays (1-6)?", 15);
    font.draw_text(s, 139, 124, "(C)ontinue", 0);
    if (sg && !draw_party_grid(s, dir, *sg, err)) return false;
    return true;
}

// --dump-dungeon: decode a few DNGS/DNGxx levels and print the 36x36 floor
// plan (and object layer) so the recovered map format is visible from the
// shipped front-end.
static void dump_dungeon(const std::string& dir) {
    static const struct { int d, l; } kLevels[] = {{0,5},{0,0},{1,0},{1,3}};
    for (const auto& lv : kLevels) {
        std::string name = dungeon_file_name(lv.d, lv.l);
        std::string p = dir + "/DNGS/" + name;
        Dungeon m;
        std::string err;
        if (!load_dungeon(p, m, &err)) {
            printf("%s: <missing or malformed: %s>\n", name.c_str(), err.c_str());
            continue;
        }
        printf("%s: h0=%u h1=%u field=%u\n", name.c_str(), m.h0, m.h1, m.field);
        for (const std::string& row : dungeon_ascii(m, false))
            printf("  %s\n", row.c_str());
    }
}

// Draw the dungeon level inside the viewport rectangle (walk mode): the 36x36
// tiles at `cell` px each, coloured by code (walls grey, floor dark grey, void
// black), with the party marked and its facing shown as an arrow.  Uses agent
// A's Dungeon decoder; kept inside the 120x119 window so the HUD and party
// panel stay visible around it.
static void draw_viewport_map(Screen& s, const Dungeon& d, const DungeonPos& p) {
    int cell = kViewportH / kDungeonH;
    if (cell < 1) cell = 1;
    int w = kDungeonW * cell, h = kDungeonH * cell;
    int ox = kViewportX + (kViewportW - w) / 2;
    int oy = kViewportY + (kViewportH - h) / 2;
    for (int y = 0; y < kDungeonH; y++) {
        for (int x = 0; x < kDungeonW; x++) {
            uint8_t t = d.tile(x, y);
            uint8_t c = dungeon_is_solid_tile(t) ? 7 : (t == 0 ? 0 : 8);
            for (int dy = 0; dy < cell; dy++)
                for (int dx = 0; dx < cell; dx++)
                    s.put(ox + x * cell + dx, oy + y * cell + dy, c);
        }
    }
    int cx = ox + p.x * cell + cell / 2, cy = oy + p.y * cell + cell / 2;
    int dx = dungeon_facing_dx(p.facing), dy = dungeon_facing_dy(p.facing);
    for (int k = 0; k <= cell; k++) {
        s.put(cx + dx * k, cy + dy * k, 15);
        s.put(cx + dx * k - dy, cy + dy * k - dx, 14);
        s.put(cx + dx * k + dy, cy + dy * k + dx, 14);
    }
}

// Raise the dungeon event for the cell the party just entered, if any.
//
// The engine's post-move handler (0x2E664) calls the SPEC dispatcher (0x1F31E)
// when the party's cell has tile 3 and a word the table build accepts; the
// dispatcher then resolves the word to a record index through its key table and
// reads `index * 0xee` from `SYST/SPEC<ones digit of the level>`.  This mirrors
// that lookup and runs the part of the effect tail (0x1F5EC) that is proven.
//
// The tail prints text_b (record +0x50) *before* it looks at the type: the
// print at 0x1F713 is reached from both the plain-text path (0x1F5C4) and every
// arm of the 17-entry jump table (0x1F5B8, types 7..23), so the message is shown
// for all of them.  Printing it only for "text" types would swallow the prompt
// of every interactive event -- e.g. the wilderness door at 0x1F6DE, whose
// question would never appear.
//
// The *effects* are not reproduced.  Which path a type takes is decided by
// `sub ax,7; cmp ax,0x10; ja 0x1F5C4`: types 0..6 and >=24 fall through to the
// plain-text path, types 7..23 are dispatched through the jump table.  Of the
// plain-text group only 0..6 are fully reproduced (print text_b and stop); 24
// and 25 have extra tail work (25 re-prints the question and loops it, at
// 0x1F76D), and the jump-table group needs the per-type handlers.  Those are
// reported by name so the omission is visible in a transcript rather than
// silently printing nothing.
//
// Two tail details are also still unimplemented and deliberately not guessed:
// the conditional extra line from record +0xc9 (0x1F6D6; -1 means "none", and
// 16 of 586 text records set it), and the +0x0e line gated on the
// `0x2f0e:0x1af4` result, which is a strlen (0x30BD4) and so only tests whether
// text_b is empty.  The record is *not* consumed: the engine clears the cell's
// tile/word at many per-type sites, not in one generic place, so consuming
// unconditionally here would diverge.
// The party-wide "already done" union the once-only check reads.
//
// The dispatcher builds `[0x37ee]`, a 12-byte array, by OR-ing character byte
// `+0x38 + i` across the six party slots (loops at 0x1F38C / 0x1F396; the
// stride is 0x19a, the save slot size).  It is *not* a global latch and not a
// bitfield -- each byte is its own 0..255 index, which is why the record's
// `+0xe6` argument is bounded by 12 rather than 96.
static std::array<uint8_t, 12> party_done_flags(const SaveGame& sg) {
    std::array<uint8_t, 12> out{};
    for (const SaveChar& c : sg.chars) {
        if (!c.present) continue;
        for (size_t i = 0; i < out.size(); i++)
            if (c.raw[0x38 + i]) out[i] = 1;
    }
    return out;
}

// Types whose type word selects `[bp-8] == 0` in the dispatch table at 0x1F5CA.
// Only these are subject to the once-only check below; everything else (types
// 0..6 and 9,10,14,16,17,19..22) gets `[bp-8] == 1` and is never suppressed.
static bool type_takes_zero_flag(uint16_t type) {
    switch (type) {
        case 7: case 8: case 11: case 12: case 13: case 15: case 18: case 23:
            return true;
        default:
            return false;
    }
}

// The player's typed reply (--answer) for records that carry a keyword; null
// when none was supplied.
static const std::string* g_event_answer = nullptr;

// `answer` is the player's typed reply for records that carry a keyword
// (+0x00); nullptr means no reply was supplied.
static DoorTarget g_door;     // type-7 destination, see door_target()
static CoffinLatch g_coffin;  // type-16 two-visit latch, see CoffinLatch

static bool fire_cell_event(const std::string& dir, uint16_t& location,
                            Dungeon& d, DungeonPos& pos,
                            SpecTable* spec, bool* spec_loaded,
                            SaveGame* sg,
                            const std::string* answer = nullptr,
                            CombatRng* rng = nullptr) {
    const int idx = d.event_index(pos.x, pos.y);
    if (idx < 0) return false;
    if (!*spec_loaded) {
        *spec_loaded = true;
        *spec = load_spec(spec_path(dir, location));
        if (!spec->ok)
            fprintf(stderr, "lof: cannot read %s\n",
                    spec_path(dir, location).c_str());
    }
    if (!spec->ok || idx >= (int)spec->records.size()) {
        fprintf(stderr, "lof: event index %d has no SPEC record\n", idx);
        return false;
    }
    const SpecRecord& r = spec->records[(size_t)idx];

    // Once-only records are skipped entirely -- no text and no effect -- when
    // the party has already been through them:
    //   1F603: cmp word es:[bx+0xe4], 1   ; the record is "once only"
    //   1F60B: cmp byte [bp-8], 0         ; and its type takes the 0 flag
    //   1F611: cmp word es:[bx+0xe6], 0xc ; and the index is inside the array
    //   1F622: cmp byte es:[bx+0x37ee],0 ; and the party has done it
    //   1F62A: jmp 0x212F6                ; -> the shared epilogue, silently
    // 0x212F6 is `pop si; pop di; mov sp,bp; pop bp; retf`, i.e. a plain return.
    if (r.counter == 1 && type_takes_zero_flag((uint16_t)r.type) &&
        r.arg_e6 < 12 && sg != nullptr) {
        if (party_done_flags(*sg)[(size_t)r.arg_e6]) return false;
    }

    // A type-16 record (lava crossing / sarcophagus) alternates: the visit that
    // finds the latch set prints the coffin line instead of the record's text
    // (0x1F639 -> 0x21276 skips it).
    if (g_coffin.visit(r.type)) {
        printf("lof: The companions arise out of the coffin.\n");
        return false;
    }

    if (!r.text_b.empty()) printf("lof: %s\n", r.text_b.c_str());

    // A record with a keyword (+0x00) reads a reply before anything fires
    // (0x209C8..0x20A95): only a matching answer reaches the per-type effect
    // switch.  The outcome line (+0x0e) is printed on both branches, gated by
    // +0x4b (see `answer_prints_outcome`).
    const AnswerEffect effect = classify_answer(r, answer ? *answer : "");
    if (effect == AnswerEffect::NoAnswerWanted ? false : answer == nullptr) {
        printf("lof:   (answer wanted)\n");
        return false;
    }
    if (answer_prints_outcome(r, effect) && !r.text_a.empty())
        printf("lof: %s\n", r.text_a.c_str());
    if (!answer_fires_effect(effect)) return false;

    // A record may also name a long text block: `index_c9` (0xff = none) is an
    // entry index into `SYST/TXT<same scenario number as the SPEC file>`.  The
    // open helper at 0x1D7C2 formats "SYST\TXT%d" from the scenario number, not
    // from `index_c9`, and then seeks `4 * index_c9` into the offset table --
    // verified across all 46 records that set the field: every index is in
    // range for its own scenario's TXT file and out of range for the others.
    //
    // An entry is a run of NUL-separated *lines*; an empty line is a paragraph
    // break, not the end of the entry (the offset/length pair delimits it).  The
    // engine pages this over the message box; printing it line by line keeps the
    // whole block instead of dropping it, which is what a bare text_b does for
    // the 20 records that carry no short text at all (e.g. SPEC0[19]).
    // ...but the tail skips the block for the types whose handler has already
    // spoken, and the test is on the type word, not on "did we print anything":
    //   cmp word es:[bx+0xe2], 0x19 ; je 0x1F713   (type 25)
    //   cmp word es:[bx+0xe2], 1    ; je 0x1F713   (type 1,  at 0x1F6DE)
    //   cmp word es:[bx+0xe2], 8    ; je 0x1F713   (type 8,  at 0x1F6E6)
    // and the block is skipped whenever the `[bp+6]` argument is non-zero
    // (0x1F6D0).  A recruit's speech belongs to the accept path, not to the
    // prompt, so printing it on entry would show the player the "yes" text
    // before they answered.  Types 1 and 8 therefore print no block here (type 25
    // does, via the second site -- see below).
    // Types 1 and 8 skip the block (their handler speaks first, 0x1F6DE/0x1F6E6);
    // type 25 does NOT -- it displays the index_c9 block at the *second* site
    // 0x1F76D (`cmp type,0x19; jne 0x1F7D3` falls through to 0x1F77B).  The
    // earlier "types 1, 8 and 25 print no block" reading missed that second site,
    // which silently dropped the long text of a reachable type (DNG03/13/23/33/43/53).
    const bool type_skips_block = r.type == 1 || r.type == 8;
    if (r.has_index() && !type_skips_block) {
        const int scenario = spec_scenario_for_location(location);
        const std::string txt_path =
            dir + "/SYST/TXT" + std::to_string(scenario);
        std::vector<std::string> blocks = load_txt(txt_path);
        if (r.index_c9 >= blocks.size()) {
            printf("lof:   (text block %d missing from %s)\n",
                   (int)r.index_c9, txt_path.c_str());
        } else {
            const std::string& body = blocks[(size_t)r.index_c9];
            size_t start = 0;
            while (start <= body.size()) {
                size_t end = body.find('\0', start);
                if (end == std::string::npos) end = body.size();
                if (end > start)
                    printf("lof: %s\n", body.substr(start, end - start).c_str());
                start = end + 1;
            }
        }
    }

    // Recruits: `+0xeb` is an SNSC class index (0xff = none) and names the
    // character who would join.  The reader that matters is at 0x20F02 in the
    // join path -- it scales `+0xeb` by 0x4e (the SNSC stride), indexes the SNSC
    // image at [0x37b0] and calls 0x1D99A, which zeroes a 0x19a-byte character
    // slot and copies the record into it.
    //
    // Correction: an earlier version of this comment cited the reader at
    // 0x1F85B.  That block is guarded by `cmp byte es:[bx+0xea],0 ; jge` and by
    // `cmp byte es:[bx+0xeb],0 ; jl`, so it only runs for +0xea < 0 <= +0xeb --
    // a combination that occurs in 0 of the 665 shipped records.  SPEC0[1] has
    // +0xea == 42 and never reaches it.  The class index is still correct
    // (pinned by test_recruit_class and test_recruit_field_guard); only the
    // justification was wrong.
    //
    // The join itself is not implemented: the accept path clears the slot, copies
    // the SNSC record, appends the record's `+0xc9` speech and prints
    // " joins the companionship." (image string at file offset 0x4a2ff).  This
    // branch only reports the class the event names.
    if (r.type == 1 && r.has_class()) {
        std::vector<SnsRecord> classes = load_snsc(dir + "/SYST/SNSC");
        if (r.class_eb < classes.size()) {
            const std::string& who = classes[(size_t)r.class_eb].singular;
            // The join path (0x20EF6..) calls 0x1D99A with the SNSC record and a
            // free slot; 0x1D99A zeroes the 0x19a-byte slot and copies
            // `strlen(record)` bytes into `slot[1..]` -- i.e. the class *name*
            // (the record's 19-byte NUL-padded field stops the copy).  The
            // engine's own line is " joins the companionship." (image 0x44E05);
            // the sibling " finds no place in the team to join the companions."
            // covers a full party.  recruit_join() runs the full NSC init (0x1D99A):
            // present=1, the name, the class fields from the SNSC stats block.
            printf("lof:   %s joins the companionship.\n", who.c_str());
            if (sg != nullptr && !recruit_join(*sg, classes[(size_t)r.class_eb], rng))
                printf("lof:   %s finds no place in the team to join the companions.\n",
                       who.c_str());
        } else {
            printf("lof:   (recruit class %u missing from SYST/SNSC)\n",
                   (unsigned)r.class_eb);
        }
    }

    // Type 7: a doorway.  The handler (0x20AD7..0x20B13) writes the record's
    // destination straight into the engine's party-position globals -- +0xe4 ->
    // [0x37fa] (location ones), +0xe6 -> [0x460e] (location tens), +0xe8 ->
    // [0x3824] (cell) -- and raises [0x3b15].  The save loader proves the global
    // roles and the flag's only reader (0x2C1F6) merely skips the normal
    // walk-buffer commit; so the door is a teleport to (tens*10+ones, cell).
    // See DoorTarget and GUESSWORK G-017 (resolved).
    if (r.type == 7) {
        g_door = door_target(r);
        const uint16_t dest = g_door.destination_location();
        printf("lof:   (door -> location %d, cell %d)\n",
               (int)dest, g_door.cell);
        if (dungeon_follow_door(dir, dest, g_door.cell, location, d, pos))
            return true;
        fprintf(stderr, "lof: cannot follow door to %s cell %d\n",
                dungeon_map_name(dest).c_str(), g_door.cell);
        return false;
    }

    // Type 11: teleport within the current map.  The handler
    // (0x20CD7..0x20CE4) writes the record's +0xe4 straight into the party-cell
    // global [0x3824]; the map/location is unchanged and there is no answer
    // tail.  Data confirms +0xe4 is a cell (the seven shipped type-11 records
    // carry 314..1168).  See notes-a.md "Per-type effects".
    if (r.type == 11) {
        const int cell = r.counter;   // +0xe4
        if (!dungeon_teleport_cell(pos, cell)) {
            fprintf(stderr, "lof: type-11 teleport to bad cell %d\n", cell);
            return false;
        }
        printf("lof:   (teleport -> cell %d)\n", cell);
        return true;
    }

    // Type 18: a slide + trap.  Same cell write as type 11 (0x20CE0), then
    // every present member loses `rand(+0xe6)+1` HP (0x20D2F..0x20D8E).  See
    // notes-a.md "Per-type effects".
    if (r.type == 18) {
        const int cell = r.counter;            // +0xe4
        if (dungeon_teleport_cell(pos, cell))
            printf("lof:   (trap slide -> cell %d)\n", cell);
        else
            fprintf(stderr, "lof: type-18 trap to bad cell %d\n", cell);
        if (sg != nullptr && rng != nullptr) {
            const int dmg = apply_trap_damage(*sg, r.arg_e6, *rng);  // +0xe6
            printf("lof:   (trap: %d damage across the party)\n", dmg);
        }
        return true;
    }

    // Plain-text group with no extra tail work: the event is fully reproduced.
    if (r.type <= 6) return false;
    printf("lof:   (event type %u at %d,%d: effect not implemented)\n",
           (unsigned)r.type, pos.x, pos.y);
    return false;
}

// One movement key press.  Turning keys just turn; a forward key steps, and if
// the cell stepped onto is a stair the party follows it to the destination
// level.  `location` is the save's level id (tens*10 + ones, the same encoding
// `save_location()` produces): a stair's high nibble is the destination dungeon
// while the level digit is unchanged, so the new id is
// `link.dungeon * 10 + location % 10`.
//
// Returns true if the key was a movement key and has been applied (so the
// caller must recompose the screen).  *level_changed is set when the party
// followed a stair, which also means the view directory changed; `msg` then
// receives the stair message.
static bool walk_key(const std::string& dir, uint16_t& location, Dungeon& dng,
                     DungeonPos& pos, int key, bool* level_changed,
                     std::string& msg) {
    if (level_changed) *level_changed = false;
    if (key == 0x50 || key == 0x40000051) {          // down: turn about
        dungeon_turn(pos, true);
        dungeon_turn(pos, true);
        return true;
    }
    if (key == 0x4b || key == 0x40000050) {          // left
        dungeon_turn(pos, false);
        return true;
    }
    if (key == 0x4d || key == 0x4000004f) {          // right
        dungeon_turn(pos, true);
        return true;
    }
    if (key != 0x48 && key != 0x40000052) return false;   // not a movement key

    int ahead_x = pos.x + dungeon_facing_dx(pos.facing);
    int ahead_y = pos.y + dungeon_facing_dy(pos.facing);
    uint8_t tile = dng.tile(ahead_x, ahead_y);
    if (!dungeon_is_stair(tile)) {
        dungeon_step(dng, pos);
        return true;
    }

    DungeonLink link;
    if (!dungeon_stair_target(dng, ahead_x, ahead_y, location, &link)) {
        dungeon_step(dng, pos);
        return true;
    }
    // The engine picks the wording before it moves the party, so it reads the
    // *current* level digit.
    const char* stair_msg = dungeon_stair_message(tile, location);
    uint16_t next_loc = (uint16_t)(link.dungeon * 10 + location % 10);
    Dungeon next;
    std::string err;
    if (!load_dungeon(dir + "/DNGS/" + dungeon_map_name(next_loc), next, &err)) {
        fprintf(stderr, "lof: %s\n", err.c_str());
        dungeon_step(dng, pos);
        return true;
    }
    dng = next;
    dungeon_place_cell(dng, pos, link.cell, pos.facing);
    location = next_loc;
    msg = stair_msg;
    if (level_changed) *level_changed = true;
    return true;
}

// The interactive front-end loop.  `intro` is the title/credits/menu sequence;
// any key advances it.  At the menu the recovered hot-keys apply: 'O' loads
// `save_path` and switches to the in-game play screen, 'Q'/Esc quits.  Frames
// are presented through an SDL window; without SDL2 there is no input source,
// so the loop exits immediately (headless builds still exercise the composition
// code through the scripted entry points --screen/--play/--shot).
// Build the combat rows for a save's party.  The per-character inputs are the
// record bytes the melee routine reads (port/combat.h); the two values the
// engine derives elsewhere are taken as parameters: `hit_score` is the
// prelude's ((attack+power+base)/3 [+25%]) / +0x55 built from the combat rows'
// +0x04/+0x05/+0x07/+0x08 bytes (the builder that fills them is not derived),
// and the weapon damage byte is 0 because the engine picks the wielded item
// from one of two hand slots at random (0x13A43) and that choice is not
// derived.  With no weapon the engine takes the fallback path at 0x14D80,
// which is exactly what melee_round() implements.
// The encounter's defender row: NSC00 record 12 (the pinned Mercenary), whose
// combat record the defender-row builder (0x27A1E) copies field by field.
static PartyRow encounter_defender_row(const std::string& dir, int scen, int rec,
                                       int hp) {
    char p[32];
    snprintf(p, sizeof p, "/SYST/NSC%02d", scen);
    auto recs = load_nsc(dir + p);
    if (rec >= 1 && rec <= (int)recs.size())
        return defender_row(recs[rec - 1], 0, hp, hp);
    return PartyRow{};
}

static std::vector<Combatant> build_party_combatants(const SaveGame& sg,
                                                     int hit_override,
                                                     const PartyRow& def_row) {
    std::vector<Combatant> v;
    for (size_t i = 0; i < sg.chars.size() && i < 6; i++) {
        const SaveChar& c = sg.chars[i];
        if (!c.present) continue;
        const uint8_t* r = c.raw.data();
        Combatant k;
        k.marker = 2;
        k.index = (int)i;
        k.name = c.name;
        k.group = 0;
        k.hp = r[0x22] | (r[0x23] << 8);
        k.max_hp = r[0x20] | (r[0x21] << 8);
        k.action = r[0x0f];
        k.target = chosen_target(c);   // +0x0d (PR #162: +0x0e is now the spell index, not the target)
        auto slots = spell_slots(c);
        k.spell = slots.empty() ? 0 : slots[0].index;
        k.spell_slot = slots.empty() ? 0 : slots[0].slot;
        k.exp = (uint32_t)r[0x6c] | ((uint32_t)r[0x6d] << 8) |
                ((uint32_t)r[0x6e] << 16) | ((uint32_t)r[0x6f] << 24);
        // The prelude's hit score, from this member's combat row and the
        // defender row (defaults: the measured Mercenary row).  `--hit-score`
        // overrides it for experiments.
        PartyRow atk = party_row(decode_char(r), (uint8_t)i);
        k.melee.hit_score = hit_override < 0
                                ? hit_score(atk, def_row, r[0x1a], k.melee.divisor55)
                                : hit_override;
        // The engine's weapon scan: class-1 items in either hand (fallback
        // class 5), picked with rand(2) per round (image 0x1398B/0x13A43).
        WeaponSlots w = weapon_slots(decode_char(r));
        for (int h = 0; h < 2; ++h) {
            k.melee.weapon_slot[h] = w.slot[h];
            k.melee.weapon_damage_slot[h] = w.damage[h];
            k.melee.weapon_f0[h] = w.f0[h];
        }
        // NSC (+0x16 != 0xff): the 0x14740 weapon path uses the FIRST inventory
        // slot's item (inventory base +0x82) as the weapon, not the hand-slot
        // scan.  The recruit's class weapon lands in slot 0 (Siegurd -> item 14
        // 'Bardiche', damage 10), so the NSC hits for rand(item.damage)+1 rather
        // than the bare hands the hand-slot scan would find on an empty inventory.
        if (r[0x16] != 0xff) {
            int it = r[0x82];
            if (it > 0 && it < (int)items().size())
                k.melee.weapon_damage = items()[it].damage;
        }
        k.melee.speed56 = r[0x56];
        k.melee.attacks5d = r[0x5d];
        k.melee.divisor55 = r[0x55] ? r[0x55] : 1;
        k.melee.skill27 = r[0x27];
        k.melee.str45 = r[0x45];
        k.melee.mod5e = r[0x5e];
        k.melee.mod5f = r[0x5f];
        k.melee.level17 = r[0x17];
        int pct = r[0x4e] | (r[0x4f] << 8);
        k.melee.pct4e = pct > 0 ? pct : 100;
        k.melee.xp_mult = 1;  // victim-side table byte; not derived
        v.push_back(k);
    }
    return v;
}

// The defenders for a synthetic encounter: `count` identical rows of `hp`.
static std::vector<Combatant> build_defenders(int count, int hp) {
    std::vector<Combatant> v;
    for (int i = 0; i < count; i++) {
        Combatant d;
        d.marker = 1;
        d.index = 12;  // SYST/NSC00 record 12 (Mercenary), the pinned encounter
        d.name = "Mercenary";
        d.group = 0;
        d.hp = d.max_hp = hp;
        d.action = kActAttack;
        d.melee.hit_score = 100;
        d.melee.speed56 = 1;
        d.melee.divisor55 = 1;
        d.melee.xp_mult = 1;
        v.push_back(d);
    }
    return v;
}

// Place the party where the save left it: the save's own cell/facing
// (`kSavePartyPos`/`kSaveFacing`) when present, else the level's entry cell.
// The DNG header only matches the save when the save was taken at the entry, so
// the header is the fallback, not the primary source.
static void place_party_from_save(const Dungeon& d, const SaveGame& sg,
                                  DungeonPos& pos) {
    if (sg.party_pos != kSavePartyPosInvalid &&
        dungeon_place_cell(d, pos, sg.party_pos,
                           sg.facing == kSaveFacingInvalid ? 0 : sg.facing))
        return;
    dungeon_place_entry(d, pos);
}

static bool run_ui(const std::string& dir, const std::vector<Screen>& intro,
                   const std::string& save_path, const std::vector<int>& keys,
                   const std::string& shot, int enc_count = 2, int enc_hp = 8,
                   const std::string& save_out = "") {
    Window win;
    win.open("Legend of Faerghail", 320, 200);
    win.script(keys);
    std::string err;
    // PLAY -> DECISION -> RESULT -> PLAY is the engine's combat entry: the
    // decision prompt (image 0x1810E) then the round resolution (0x17982) and
    // its table.  `C` in play opens a round against the pinned Mercenary group.
    enum { INTRO, PLAY, DECISION, RESULT, TOWN, EMPORIUM, BANK, HOUSE, TEMPLE,
           AMULET, LEARN, EMP_OP, USE, FILE_MENU } state = INTRO;
    // House (L)earn sub-flow: stage 0 = pick character, 1 = pick payer (gate Ok),
    // 2 = show a gate-failure message (any key returns to the House screen).
    int learn_stage = 0, learn_char = -1, learn_n = 0, learn_cost_v = 0;
    LearnGate learn_gate = LearnGate::Ok;
    // Emporium B/S/R/G sub-flow: op 0=buy 1=sell 2=repair 3=gather; stage 0 =
    // pick a character (1-6), stage 1 = pick an item (1-8: sell/repair =
    // inventory slot, buy = shop row).  Transactions reuse
    // buy_item/sell_item/repair_item/joint_deposit and log to stderr (the --ui
    // harness; run_ui does not persist a save file).
    int emp_op = 0, emp_stage = 0, emp_char = -1;
    // Exploration `u` (use artefact): stage 0 = pick a character (1-6), stage 1 =
    // pick an inventory slot (1-8); use_artefact lights a torch/lantern (items
    // 37/39) when the member carries a tinderbox (36) + flask of oil (38).  Logs
    // to stderr (the --ui harness does not persist the save).
    int use_stage = 0, use_char = -1;
    Screen combat_screen;
    Screen town_screen;
    std::vector<Combatant> combat_party, combat_monsters;
    CombatRng combat_rng;
    combat_rng.seed = 1;
    size_t frame = 0;
    Screen play_screen;
    bool have_play = false;
    Dungeon dng;
    DungeonPos pos;
    bool have_dng = false;
    SaveGame play_sg;
    int play_dungeon = 0;
    SpecTable play_spec;
    bool play_spec_loaded = false;
    // Compose the in-game screen (HUD + party panel, no viewport tile) and blit
    // the depth-selected first-person view for the party's current position.
    auto redraw_play = [&]() {
        if (!compose_play_screen(dir, "", play_sg, true, play_screen, err,
                                 /*with_view=*/false))
            return;
        if (!render_dungeon_play_view(play_screen, dir, play_dungeon, dng, pos))
            draw_viewport_map(play_screen, dng, pos);
    };
    for (;;) {
        if (state == INTRO) win.present(intro[frame]);
        else if (state == DECISION || state == RESULT) win.present(combat_screen);
        else if (state == TOWN || state == EMPORIUM || state == BANK ||
                 state == HOUSE || state == TEMPLE || state == AMULET ||
                 state == LEARN || state == EMP_OP)
            win.present(town_screen);
        else if (have_play) win.present(play_screen);
        int key = -1; bool quit = false;
        if (!win.wait_key(&key, &quit)) break;   // no SDL: nothing to drive it
        if (quit) break;
        if (state == INTRO) {
            bool on_menu = (frame + 1 == intro.size());
            if (on_menu && key == 'O') {
                SaveGame sg = load_save(save_path);
                if (sg.ok) {
                    play_sg = sg;
                    play_dungeon = save_location(sg);
                    if (load_dungeon(dir + "/DNGS/" + dungeon_map_name(play_dungeon),
                                     dng, &err)) {
                        place_party_from_save(dng, sg, pos);
                        have_dng = true;
                        redraw_play();
                        have_play = true;
                        state = PLAY;
                    } else {
                        // No map for this location: the engine stays in town and
                        // shows the building menu instead of a first-person view.
                        std::string e2;
                        if (compose_town_screen(dir, town_name_from_save(save_path),
                                                town_screen, e2, &play_sg)) {
                            have_play = false;
                            state = TOWN;
                        }
                    }
                }
            } else if (on_menu && key == 'Q') {
                break;
            } else if (frame + 1 < intro.size()) {
                frame++;
            }
        } else if (state == PLAY) {
            if (key == 'Q') break;
            if (key == 'u' && have_play) { state = USE; use_stage = 0; use_char = -1; continue; }
            if (key == 'O' && have_play) {
                state = FILE_MENU;
                fprintf(stderr, "lof: File / Menu Option: (S)ave a game (L)oad a game (M)onitor flickering on (G)raphics on (C)ontinue\n");
                continue;
            }
            if (key == 'C' && have_play) {
                combat_party = build_party_combatants(
                    play_sg, -1, encounter_defender_row(dir, 0, 12, 8));
                combat_monsters = build_defenders(enc_count, enc_hp);
                for (const Combatant& m : combat_party)
                    fprintf(stderr, "lof: combat start: %s hp %d exp %u\n",
                            m.name.c_str(), m.hp, m.exp);
                if (!compose_decision_screen(dir, 24, play_sg, true, combat_screen,
                                             err)) {
                    fprintf(stderr, "lof: %s\n", err.c_str());
                    break;
                }
                state = DECISION;
                continue;
            }
            // Arrow keys walk the party; recompose the viewport after a move.
            // A stair changes the level, so the view directory (and thus the
            // whole screen) has to be recomposed too.  `walk_key` applies every
            // movement key, including plain turns and blocked steps.
            if (have_play && have_dng) {
                uint16_t loc = (uint16_t)play_dungeon;
                std::string stair_msg;
                bool changed = false;
                if (walk_key(dir, loc, dng, pos, key, &changed, stair_msg)) {
                    if (changed) { play_dungeon = loc; play_spec_loaded = false; }
                    if (!stair_msg.empty()) printf("lof: %s\n", stair_msg.c_str());
                    if (fire_cell_event(dir, loc, dng, pos, &play_spec,
                                        &play_spec_loaded, &play_sg,
                                        g_event_answer, &combat_rng)) {
                        play_dungeon = loc;      // a door changed the level
                        play_spec_loaded = false;
                    }
                    redraw_play();
                }
            }
        } else if (state == USE) {
            if (key == 'Q') break;
            if (key == 'C') { state = PLAY; }
            else if (use_stage == 0) {                 // pick a character 1-6
                if (key >= '1' && key <= '6') {
                    int c = key - '1';
                    if (c < (int)play_sg.chars.size() &&
                        play_sg.chars[c].present != 0) {
                        use_char = c;
                        use_stage = 1;
                    }
                }
            } else {                                   // pick an inventory slot 1-8
                if (key >= '1' && key <= '8' && use_char >= 0 &&
                    use_char < (int)play_sg.chars.size()) {
                    SaveChar& ch = play_sg.chars[use_char];
                    uint8_t item = ch.raw[kCharInv82 + (key - '1') * 4];
                    if (item != 0) {
                        const ItemRecord* it = item_by_index(item);
                        const char* nm = it ? it->name.c_str() : "?";
                        UseArtefactResult r = use_artefact(ch, item);
                        if (r.not_modelled)
                            fprintf(stderr, "lof: %s: %s is not a usable artefact\n",
                                    ch.name.c_str(), nm);
                        else if (r.ok)
                            fprintf(stderr, "lof: %s uses %s: %s\n",
                                    ch.name.c_str(), nm, r.msg.c_str());
                        else
                            fprintf(stderr, "lof: %s: %s %s\n",
                                    ch.name.c_str(), nm, r.msg.c_str());
                    }
                }
                state = PLAY;
            }
        } else if (state == FILE_MENU) {
            // Engine `O` file menu (0x2a7d:0xdec): "File / Menu Option: (S)ave a
            // game (L)oad a game (M)onitor flickering on (G)raphics on
            // (C)ontinue".  Save/load reuse write_save_file/load_save; the
            // monitor/graphics toggles are presentation only.  The on-screen
            // menu box is not composed yet (options logged to stderr).
            if (key == 'Q') break;
            if (key == 'C') { state = PLAY; }
            else if (key == 'S') {
                if (!save_out.empty() && play_sg.ok) {
                    if (write_save_file(save_out, build_save(play_sg)))
                        fprintf(stderr, "lof: game saved to %s\n", save_out.c_str());
                    else
                        fprintf(stderr, "lof: save failed (%s)\n", save_out.c_str());
                } else {
                    fprintf(stderr, "lof: save needs --ui-save-out\n");
                }
            } else if (key == 'L') {
                std::string src = !save_out.empty() ? save_out : save_path;
                SaveGame sg = load_save(src);
                if (sg.ok) {
                    play_sg = sg;
                    redraw_play();
                    fprintf(stderr, "lof: game loaded from %s\n", src.c_str());
                } else {
                    fprintf(stderr, "lof: load failed (%s)\n", src.c_str());
                }
            } else if (key == 'M' || key == 'G') {
                fprintf(stderr, "lof: %c toggle not modelled\n", (char)key);
            }
        } else if (state == TOWN) {
            if (key == 'Q') break;
            std::string e2;
            if (key == 'E') { compose_emporium_screen(dir, town_screen, e2, &play_sg); state = EMPORIUM; }
            else if (key == 'B') { compose_bank_screen(dir, town_screen, e2, &play_sg); state = BANK; }
            else if (key == 'H') { compose_house_screen(dir, town_screen, e2, &play_sg); state = HOUSE; }
            else if (key == 'T') { compose_temple_screen(dir, town_screen, e2, &play_sg); state = TEMPLE; }
            else if (key == 'I') { state = INTRO; frame = intro.size() - 1; }  // Inn = boot menu
            else if (key == 'C') {
                compose_amulet_screen(dir, play_sg, play_sg.ok, town_screen, e2);
                state = AMULET;
            }
        } else if (state == EMPORIUM) {
            std::string e2;
            if (key == 'Q') break;
            if (key == 'B' || key == 'S' || key == 'R' || key == 'G') {
                emp_op = (key == 'B') ? 0 : (key == 'S') ? 1 : (key == 'R') ? 2 : 3;
                emp_stage = 0; emp_char = -1;
                state = EMP_OP;
            } else {
                // (C)ontinue or any other key returns to the town hub.
                compose_town_screen(dir, town_name_from_save(save_path), town_screen,
                                    e2, &play_sg);
                state = TOWN;
            }
        } else if (state == EMP_OP) {
            std::string e2;
            auto back = [&]() {
                compose_emporium_screen(dir, town_screen, e2, &play_sg);
                state = EMPORIUM;
            };
            if (key == 'Q') break;
            if (key == 'C') { back(); }
            else if (emp_stage == 0) {                 // pick a character 1-6
                if (key >= '1' && key <= '6') {
                    int c = key - '1';
                    if (c < (int)play_sg.chars.size() &&
                        play_sg.chars[c].present != 0) {
                        if (emp_op == 3) {             // gather gold -> recipient
                            if (joint_deposit(play_sg, c))
                                fprintf(stderr, "lof: %s gathers the party gold (%ug)\n",
                                        play_sg.chars[c].name.c_str(),
                                        (unsigned)char_gold(play_sg.chars[c]));
                            back();
                        } else {
                            emp_char = c;
                            emp_stage = 1;
                            if (emp_op == 0) {
                                ShopData shop = load_shop(dir + "/ROST/SHOP");
                                if (!compose_emporium_buy_screen(dir, c, play_sg, shop,
                                                                 town_screen, e2))
                                    fprintf(stderr, "lof: %s\n", e2.c_str());
                            } else {
                                compose_emporium_screen(dir, town_screen, e2, &play_sg);
                            }
                        }
                    }
                }
            } else {                                   // pick an item 1-8
                if (key >= '1' && key <= '8' && emp_char >= 0 &&
                    emp_char < (int)play_sg.chars.size()) {
                    int n = key - '1';
                    SaveChar& ch = play_sg.chars[emp_char];
                    if (emp_op == 0) {                 // buy: shop row -> item index
                        ShopData shop = load_shop(dir + "/ROST/SHOP");
                        std::vector<int> carried;
                        for (int i = 1; i <= (int)kItemCount &&
                                        (int)carried.size() < 8; i++)
                            if (shop.carries(i)) carried.push_back(i);
                        if (n < (int)carried.size()) {
                            int item = carried[n];
                            const ItemRecord* it = item_by_index(item);
                            if (buy_item(play_sg, emp_char, item, &shop))
                                fprintf(stderr, "lof: %s buys %s for %d gold\n",
                                        ch.name.c_str(), it ? it->name.c_str() : "?",
                                        it ? it->price : 0);
                            else
                                fprintf(stderr, "lof: %s cannot buy %s (gold/weight/stock)\n",
                                        ch.name.c_str(), it ? it->name.c_str() : "?");
                        }
                    } else if (emp_op == 1) {          // sell: inventory slot
                        int slot = n;
                        uint8_t item = ch.raw[kCharInv82 + slot * 4];
                        if (item != 0) {
                            int cond = ch.raw[kCharInv82 + slot * 4 + 3];
                            uint32_t price = (uint32_t)sell_price(item, cond);
                            const ItemRecord* it = item_by_index(item);
                            if (sell_item(ch, slot, price))
                                fprintf(stderr, "lof: %s sells %s for %u gold\n",
                                        ch.name.c_str(), it ? it->name.c_str() : "?",
                                        price);
                        }
                    } else if (emp_op == 2) {          // repair: inventory slot
                        int slot = n;
                        uint8_t item = ch.raw[kCharInv82 + slot * 4];
                        if (item != 0) {
                            const ItemRecord* it = item_by_index(item);
                            int cost = repair_cost(item, ch.raw[kCharInv82 + slot * 4 + 3]);
                            if (repair_item(play_sg, emp_char, slot, emp_char))
                                fprintf(stderr, "lof: %s repairs %s for %d gold\n",
                                        ch.name.c_str(), it ? it->name.c_str() : "?", cost);
                        }
                    }
                }
                back();
            }
        } else if (state == BANK || state == HOUSE || state == TEMPLE) {
            std::string e2;
            if (state == HOUSE && key == 'L') {
                learn_stage = 0; learn_char = -1; learn_gate = LearnGate::Ok;
                if (!compose_house_learn_screen(dir, 0, play_sg, -1, 0, 0,
                                                LearnGate::Ok, town_screen, e2))
                    fprintf(stderr, "lof: %s\n", e2.c_str());
                state = LEARN;
            } else {
                // Any key returns to the town hub.
                compose_town_screen(dir, town_name_from_save(save_path), town_screen, e2,
                                    &play_sg);
                state = TOWN;
            }
        } else if (state == LEARN) {
            std::string e2;
            if (learn_stage == 0 && key >= '1' && key <= '6') {
                int c = key - '1';
                if (c < (int)play_sg.chars.size() && play_sg.chars[c].present != 0) {
                    learn_char = c;
                    learn_gate = learn_magic_gate(play_sg.chars[c]);
                    if (learn_gate == LearnGate::Ok) {
                        int cap = spell_capacity(play_sg.chars[c]);
                        int learned = play_sg.chars[c].raw[kCharFlag6a];
                        learn_n = cap - learned;
                        learn_cost_v = learn_cost(cap, learned);
                        learn_stage = 1;
                    } else {
                        learn_stage = 2;
                    }
                    compose_house_learn_screen(dir, 1, play_sg, learn_char,
                                               learn_n, learn_cost_v, learn_gate,
                                               town_screen, e2);
                }
            } else if (learn_stage == 1 && key >= '1' && key <= '6') {
                int p = key - '1';
                if (p < (int)play_sg.chars.size() && play_sg.chars[p].present != 0 &&
                    pay_gold(play_sg.chars[p], learn_cost_v)) {
                    learn_spells(play_sg.chars[learn_char],
                                 spell_capacity(play_sg.chars[learn_char]));
                    fprintf(stderr, "lof: %s learns %d spell(s) for %d gold (payer %d); Concentration improves!\n",
                            play_sg.chars[learn_char].name.c_str(), learn_n,
                            learn_cost_v, p + 1);
                    compose_house_screen(dir, town_screen, e2, &play_sg);
                    state = HOUSE;
                }
            } else {
                // Any other key: back to the House screen.
                compose_house_screen(dir, town_screen, e2, &play_sg);
                state = HOUSE;
            }
        } else if (state == AMULET) {
            // The leave-town step.  (L)eave it, (C)ontinue or a member digit
            // 1-6 all head out; a digit also hands the amulet to that member.
            // The destination is the region's outdoor map, DNG<tens>0 (the
            // emulator opens DNGS\DNG10 here), entered at the party's saved
            // cell/facing -- the position is preserved across the town visit.
            bool leave = (key == 'L' || key == 'C' || (key >= '1' && key <= '6'));
            if (leave) {
                if (key >= '1' && key <= '6') {
                    int idx = key - '1';
                    if (idx < (int)play_sg.chars.size() &&
                        play_sg.chars[idx].raw[kCharPresent] != 0)
                        give_item(play_sg.chars[idx], kItemAmulet);
                }
                uint16_t outdoor = (uint16_t)(play_sg.loc_tens * 10);
                std::string e3;
                if (load_dungeon(dir + "/DNGS/" + dungeon_map_name(outdoor), dng,
                                 &e3)) {
                    play_dungeon = outdoor;
                    // The party is now on the outdoor map: its location ones
                    // digit becomes 0 (so the status box titles the region,
                    // loc % 10 -> scenario 0).  Cell/facing are preserved.
                    play_sg.loc_ones = (uint8_t)(outdoor % 10);
                    place_party_from_save(dng, play_sg, pos);
                    have_dng = true;
                    redraw_play();
                    have_play = true;
                    state = PLAY;
                    continue;
                }
            }
            // No outdoor map (or a non-leaving key): return to the town hub.
            std::string e2;
            compose_town_screen(dir, town_name_from_save(save_path), town_screen, e2,
                                &play_sg);
            state = TOWN;
        } else if (state == DECISION) {
            // A digit 1-6 selects that (present) member to cast.  Repeated
            // presses cycle through the member's memorised spells (slot 0, 1, …
            // then back to attack).  The engine casts the spell in the chosen
            // PHYSICAL slot (char+0x142+2s, image 0x12A1E) and spends that
            // slot's casts (+0x143+2s); the exact key scheme of the engine's
            // spell chooser is not decoded, so this cycling is a --ui harness
            // affordance, not a claim about the original keys.
            if (key >= '1' && key <= '6') {
                size_t idx = (size_t)(key - '1');
                if (idx < combat_party.size() && combat_party[idx].index >= 0 &&
                    combat_party[idx].index < (int)play_sg.chars.size()) {
                    Combatant& m = combat_party[idx];
                    auto slots = spell_slots(play_sg.chars[m.index]);
                    if (!slots.empty()) {
                        int cur = -1;
                        if (m.action == kActCastSpell)
                            for (int j = 0; j < (int)slots.size(); j++)
                                if (slots[j].index == m.spell) { cur = j; break; }
                        int next = (cur < 0) ? 0
                                 : (cur + 1 < (int)slots.size()) ? cur + 1 : -1;
                        if (next < 0) {
                            m.action = kActAttack; m.spell = 0;
                            fprintf(stderr, "lof: %s will attack\n", m.name.c_str());
                        } else {
                            m.action = kActCastSpell;
                            m.spell = slots[next].index;
                            m.spell_slot = slots[next].slot;
                            const SpellRecord* sp = spell_by_index(m.spell);
                            fprintf(stderr, "lof: %s will cast %s (slot %d)\n",
                                    m.name.c_str(), sp ? sp->name.c_str() : "?",
                                    slots[next].slot);
                        }
                        continue;  // don't commit; wait for another key
                    }
                }
            }
            // Any other key commits the round: resolve it, then show the table.
            RoundResult rr = resolve_round(combat_rng, combat_party, combat_monsters);
            // Persist the round's HP/XP into the save so the next round starts
            // from the real state (the play screen does not show HP, but combat
            // must accumulate rather than reset to full HP every round).
            for (const Combatant& m : combat_party) {
                if (m.index < 0 || m.index >= (int)play_sg.chars.size()) continue;
                uint8_t* r = play_sg.chars[m.index].raw.data();
                r[0x22] = (uint8_t)(m.hp & 0xff);
                r[0x23] = (uint8_t)((m.hp >> 8) & 0xff);
                r[0x6c] = (uint8_t)(m.exp & 0xff);
                r[0x6d] = (uint8_t)((m.exp >> 8) & 0xff);
                r[0x6e] = (uint8_t)((m.exp >> 16) & 0xff);
                r[0x6f] = (uint8_t)((m.exp >> 24) & 0xff);
                if (m.action == kActCastSpell && m.spell > 0) {
                    int cb = kCharSkill142 + 1 + 2 * m.spell_slot;
                    int before = play_sg.chars[m.index].raw[cb];
                    consume_spell_slot(play_sg.chars[m.index], m.spell_slot);
                    fprintf(stderr, "lof: %s cast: charges %d -> %d\n",
                            m.name.c_str(), before,
                            play_sg.chars[m.index].raw[cb]);
                }
                fprintf(stderr, "lof: round end: %s hp %d exp %u\n",
                        m.name.c_str(), m.hp, m.exp);
            }
            std::vector<RoundRow> rows;
            for (const CombatRoundRow& cr : rr.rows) {
                RoundRow row;
                row.hp_delta = cr.hp_delta;
                row.w = cr.w;
                row.p = cr.p;
                row.b = cr.b;
                row.attack = cr.attack;
                rows.push_back(row);
            }
            if (!compose_round_result_screen(dir, 24, play_sg, true, rows,
                                             combat_screen, err)) {
                fprintf(stderr, "lof: %s\n", err.c_str());
                break;
            }
            state = RESULT;
        } else if (state == RESULT) {
            // The engine returns to the play screen for the next round.
            redraw_play();
            state = PLAY;
        }
    }
    win.close();
    if (!shot.empty()) {
        const Screen& s = (state == DECISION || state == RESULT) ? combat_screen
                          : (state == TOWN || state == EMPORIUM || state == BANK ||
                             state == HOUSE || state == TEMPLE || state == AMULET ||
                             state == LEARN)
                                ? town_screen
                                : (have_play ? play_screen : intro[frame]);
        if (!save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return false; }
    }
    return true;
}

// --walk: load the save's dungeon, place the party and replay a scancode
// sequence through the walk model, then render the play screen with the
// level map in the viewport.  Scancodes: up 0x48 step, down 0x50 turn 180,
// left 0x4b turn left, right 0x4d turn right (the wilderness key map).  Prints
// the resulting position so a headless test can assert the party moved.
static bool walk_loop(const std::string& dir, const std::string& save,
                      const std::string& save_out, const std::vector<int>& keys,
                      Screen& out, DungeonPos& pos) {
    SaveGame sg = load_save(save);
    if (!sg.ok) { fprintf(stderr, "lof: --walk needs a valid --save\n"); return false; }
    // The engine refuses a save whose trailer does not fold correctly (it shows
    // its "caught trying to fraud" page).  We load it anyway but say so: one of
    // the archived saves (GAME5) is tampered, and silently repairing it on write
    // would hide that.
    if (!sg.sealed)
        fprintf(stderr, "lof: warning: %s fails its checksum (tampered); "
                        "loading anyway, writing will re-seal it\n", save.c_str());
    uint16_t location = save_location(sg);
    std::string path = dir + "/DNGS/" + dungeon_map_name(location);
    Dungeon d;
    std::string err;
    if (!load_dungeon(path, d, &err)) {
        fprintf(stderr, "lof: %s: %s\n", path.c_str(), err.c_str());
        return false;
    }
    place_party_from_save(d, sg, pos);
    SpecTable spec;
    bool spec_loaded = false;
    // A walk-local RNG for the type-18 trap roll, seeded with the engine's
    // default INT 1Ah tick (LOF_TICK).  The port does not replay the whole RNG
    // stream, so trap HP is a model (see apply_trap_damage).
    CombatRng walk_rng;
    walk_rng.seed = 0x0B;
    for (int k : keys) {
        std::string msg;
        bool changed = false;
        uint16_t before = location;
        walk_key(dir, location, d, pos, k, &changed, msg);
        if (!msg.empty()) printf("lof: %s\n", msg.c_str());
        if (location != before) spec_loaded = false;   // stair: new level, new SPEC
        if (fire_cell_event(dir, location, d, pos, &spec, &spec_loaded, &sg,
                            g_event_answer, &walk_rng))
            spec_loaded = false;                       // door: new map, new SPEC
    }
    // Persist the walk.  The party position is written back into the save's
    // world block and the file is re-sealed, so a later load resumes here.
    if (!save_out.empty()) {
        save_set_party(sg, (uint16_t)(pos.y * kDungeonW + pos.x), pos.facing);
        if (!write_save_file(save_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", save_out.c_str());
            return false;
        }
    }
    // Compose the HUD + party panel with no viewport tile, then blit the
    // depth-selected first-person view sprite into the window (its offset
    // depends on the wall depth, so it is not a fixed DP001 blit).
    if (!compose_play_screen(dir, "", sg, true, out, err, /*with_view=*/false))
        return false;
    if (!render_dungeon_play_view(out, dir, location, d, pos)) {
        // No view sprite on disk: fall back to the synthetic map viewport.
        draw_viewport_map(out, d, pos);
    }
    return true;
}

// A functional top-down map viewer (P-19).  The engine's exact automap draws the
// dungeon as EGA/UP sprite slots (R3/R4/R5 + the cs slot tables + the [0xb106]
// cell list); that sprite system is not reproduced here.  This renders the SAME
// dungeon the party stands in as a party-centred grid so the layout, the party
// and the wandering figures are visible -- a representation, not the engine's
// pixel-exact automap (see the P-19 note in docs/PLAN.md).
//   colours: open(0)=black, wall=light gray(7), door=brown(6), event=blue(9),
//            other terrain / out-of-range=dark gray(8); figures=light gray(7);
//            party=white(15).
static bool compose_automap_screen(const std::string& dir, const SaveGame& sg,
                                   bool have_sg, Screen& s, std::string& err) {
    if (!have_sg) { err = "automap needs a valid --save"; return false; }
    const uint16_t location = save_location(sg);
    Dungeon d;
    if (!load_dungeon(dir + "/DNGS/" + dungeon_map_name(location), d, &err))
        return false;
    DungeonPos pos;
    place_party_from_save(d, sg, pos);

    s.resize(320, 200);
    s.clear(0);

    const int half = 7;                      // 15x15 cell window
    const int cs = 9;                        // cell size (px)
    const int span = (2 * half + 1) * cs;    // 135
    const int x0 = (320 - span) / 2;
    const int y0 = (200 - span) / 2 + 4;

    auto fill = [&](int px, int py, int w, int h, uint8_t idx) {
        for (int yy = 0; yy < h; ++yy)
            for (int xx = 0; xx < w; ++xx) s.put(px + xx, py + yy, idx);
    };

    for (int dy = -half; dy <= half; ++dy) {
        for (int dx = -half; dx <= half; ++dx) {
            const int cx = pos.x + dx, cy = pos.y + dy;
            const int px = x0 + (dx + half) * cs;
            const int py = y0 + (dy + half) * cs;
            uint8_t cell = 8;
            if (cx >= 0 && cy >= 0 && cx < kDungeonW && cy < kDungeonH) {
                const uint8_t t = d.tile(cx, cy);
                if (t == 0) cell = 0;
                else if (dungeon_is_solid_tile(t)) cell = 7;
                else if (t == 7 || t == 8) cell = 6;
                else if (t == 3) cell = 9;       // event / feature cell
                else cell = 8;                    // other terrain
            }
            fill(px, py, cs - 1, cs - 1, cell);
        }
    }

    // Wandering figures (grey), spawned on open cells for this map.
    CombatRng rng;
    rng.seed = 0x1234u + (uint32_t)location;
    std::vector<Monster> monsters;
    spawn_monsters(d, rng, 25, monsters);
    for (const Monster& m : monsters) {
        const int dx = m.x - pos.x, dy = m.y - pos.y;
        if (dx < -half || dx > half || dy < -half || dy > half) continue;
        const int px = x0 + (dx + half) * cs;
        const int py = y0 + (dy + half) * cs;
        fill(px + 2, py + 2, cs - 5, cs - 5, 7);
    }

    // Party marker at the centre cell (white cross).
    const int px = x0 + half * cs, py = y0 + half * cs;
    fill(px + 3, py + 1, 2, cs - 3, 15);
    fill(px + 1, py + 3, cs - 3, 2, 15);
    return true;
}

int main(int argc, char** argv) {
    std::string dir = game_dir(argv[0]);
    bool headless = false, have_shot = false, dump = false, dump_spec = false, dump_dng = false;
    bool ui = false, walk = false;
    std::string shot;
    long shot_frame = -1;
    std::string walk_save, walk_keys, walk_out, answer_text;
    // --cursor X,Y overlays the engine's software mouse cursor at (X,Y) on the
    // rendered screen.  The DOSBox reference captures were taken with the mouse
    // parked at (0,0), so `--cursor 0,0` reproduces them exactly.
    int cur_x = 0, cur_y = 0;
    bool have_cursor = false;

    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        if (a == "--dir" && i + 1 < argc) dir = argv[++i];
        else if (a == "--headless") headless = true;
        else if (a == "--dump-data") dump = true;
        else if (a == "--dump-spec") dump_spec = true;
        else if (a == "--dump-dungeon") dump_dng = true;
        else if (a == "--shot" && i + 1 < argc) { shot = argv[++i]; have_shot = true; }
        else if (a == "--shot-frame" && i + 1 < argc) shot_frame = atol(argv[++i]);
        else if (a == "--ui") ui = true;
        else if (a == "--walk") walk = true;
        else if (a == "--save" && i + 1 < argc) walk_save = argv[++i];
        else if (a == "--walk-keys" && i + 1 < argc) walk_keys = argv[++i];
        else if (a == "--answer" && i + 1 < argc) {
            answer_text = argv[++i];
            g_event_answer = &answer_text;
        }
        else if (a == "--save-out" && i + 1 < argc) walk_out = argv[++i];
        else if (a == "--cursor" && i + 1 < argc) {
            const char* v = argv[++i];
            char* end = nullptr;
            cur_x = (int)strtol(v, &end, 10);
            if (end && *end == ',') cur_y = (int)strtol(end + 1, nullptr, 10);
            have_cursor = true;
        }
    }

    if (dump) { dump_data(dir); return 0; }
    if (dump_spec) { dump_spec_files(dir); return 0; }
    if (dump_dng) { dump_dungeon(dir); return 0; }

    // --walk: drive the native walk model over the save's dungeon and render
    // the play screen with the level map in the viewport.  This is the front-end
    // half of the play loop; it reads only game data (DNGS/ + GAMES/), never an
    // executable.
    if (walk) {
        std::string save = walk_save.empty() ? dir + "/GAMES/GAME1" : walk_save;
        std::vector<int> keys;
        std::string cur;
        for (size_t j = 0; j <= walk_keys.size(); j++) {
            if (j == walk_keys.size() || walk_keys[j] == ',') {
                if (!cur.empty()) keys.push_back((int)strtol(cur.c_str(), nullptr, 0));
                cur.clear();
            } else cur.push_back(walk_keys[j]);
        }
        Screen s;
        DungeonPos pos;
        if (!walk_loop(dir, save, walk_out, keys, s, pos)) return 1;
        printf("walk: x=%d y=%d facing=%d\n", pos.x, pos.y, pos.facing);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }

    Screen scr;
    scr.resize(320, 200);
    scr.clear(0);

    // --screen NAME renders a pre-decoded full-screen image (EGA/IN/NAME) and
    // exits; used to reproduce/verify the credits screen and other stills.
    std::string screen;
    for (int i = 1; i < argc; i++)
        if (std::string(argv[i]) == "--screen" && i + 1 < argc) screen = argv[++i];
    if (!screen.empty()) {
        std::string err;
        // NAME -> EGA/IN/NAME (full screens); SUB/NAME -> EGA/SUB/NAME.
        std::string rel = screen.find('/') == std::string::npos ? "IN/" + screen : screen;
        if (!show_ega(scr, dir + "/EGA/" + rel, false, &err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_shot && !save_png(shot, scr)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(scr, "Legend of Faerghail");
        return 0;
    }

    // --ui runs the interactive front-end: the intro (title -> credits ->
    // menu) followed by a keyboard-driven main loop.  It reproduces the menu
    // keys recovered from the engine: at the menu, 'O' (0x18) loads a save
    // (default GAMES/GAME2) and enters the in-game play screen, 'Q'/Esc quits,
    // any other key advances the intro.  This is the state machine the earlier
    // slideshow lacked; it is scriptable so it can be regression-tested.
    if (ui) {
        std::string ui_save = dir + "/GAMES/GAME2";
        std::string ui_save_out;
        std::vector<int> ui_keys;
        int ui_enc_count = 2, ui_enc_hp = 8;
        for (int i = 1; i < argc; i++) {
            if (std::string(argv[i]) == "--save" && i + 1 < argc) ui_save = argv[++i];
            else if (std::string(argv[i]) == "--ui-save-out" && i + 1 < argc) ui_save_out = argv[++i];
            else if (std::string(argv[i]) == "--ui-encounter" && i + 1 < argc) {
                std::string v = argv[++i];
                size_t c = v.find(':');
                ui_enc_count = atoi(v.substr(0, c).c_str());
                ui_enc_hp = c == std::string::npos ? 8 : atoi(v.substr(c + 1).c_str());
            }
            else if (std::string(argv[i]) == "--ui-keys" && i + 1 < argc) {
                // comma-separated key codes, decimal or 0x-hex, e.g.
                // "32,32,79" (space,space,'O') or "79,0x40000052" ('O', up-arrow)
                std::string s = argv[++i], cur;
                for (size_t j = 0; j <= s.size(); j++) {
                    if (j == s.size() || s[j] == ',') {
                        if (!cur.empty()) ui_keys.push_back((int)strtol(cur.c_str(), nullptr, 0));
                        cur.clear();
                    } else cur.push_back(s[j]);
                }
            }
        }
        std::string err;
        Screen title;
        title.resize(320, 200);
        title.clear(0);
        show_ega(title, dir + "/EGA/IN/TITL", true, &err);
        Screen cred;
        cred.resize(320, 200);
        cred.clear(0);
        show_ega(cred, dir + "/EGA/IN/CRED", false, &err);
        Screen menu;
        if (!compose_menu_screen(dir, menu, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        std::vector<Screen> intro = {title, cred, menu};
        if (!run_ui(dir, intro, ui_save, ui_keys, shot, ui_enc_count, ui_enc_hp, ui_save_out)) return 1;
        return 0;
    }

    // --play SUB/DPNNN composes the in-game play screen and exits: the static
// HUD background (EGA/UP/MSCR) with the first-person viewport tile
// (EGA/SUB/DPNNN, e.g. D0/DP001) blitted into the 120x119 window at (10,11),
// then the party-panel names (from the save named by --save) drawn in the
// compact small-caps face.  The window geometry, the background and the
// panel layout were recovered by matching the decoded assets against a
// DOSBox capture of save slot 2 (ref/oracle/play.png).
    std::string play, save;
    bool tiled = false;
    bool charsheet_flag = false;
    int charsheet_member = 0;      // 0-based party slot for --charsheet
    bool town_flag = false;
    bool automap_flag = false;
    bool emporium_flag = false;
    bool emporium_buy_flag = false;
    int emporium_buy_char = 1;
    bool bank_flag = false;
    bool house_flag = false;
    bool temple_flag = false;
    bool inn_rest_flag = false;
    bool inn_rest_pay_flag = false;
    int inn_rest_pay_cost = 2;
    int inn_rest_do = 0;            // 1-based payer for --inn-rest-do (0 = off)
    bool inn_rest_rations = false;  // --inn-rest-rations: the "replenished" option
    int temple_heal_do = 0;         // 1-based char to heal (--temple-heal-do)
    int temple_heal_payer = 0;      // 1-based payer (0 = the healed char)
    int learn_do = 0;               // 1-based char to teach (--learn-magic)
    int learn_capacity = 0;         // target learned-count (--learn-capacity)
    int learn_payer = 0;            // 1-based payer (0 = the taught char)
    int temple_revive_do = 0;       // 1-based char to revive (--temple-revive-do)
    int temple_revive_payer = 0;    // 1-based payer (0 = the revived char)
    int temple_revive_roll = 1;     // engine rand(100)+1; CLI takes it as input
    int bank_deposit_do = 0;        // 1-based char to deposit for (0 = off)
    uint32_t bank_deposit_amt = 0;  // amount (0 = all)
    int bank_withdraw_do = 0;       // 1-based char to withdraw for (0 = off)
    uint32_t bank_withdraw_amt = 0; // amount (0 = all)
    int joint_deposit_do = 0;       // 1-based recipient for --joint-deposit
    int buy_do = 0;                 // 1-based char for --buy
    int buy_item_idx = 0;           // item index to buy
    int use_do = 0;                 // 1-based char for --use
    int use_item_idx = 0;           // item index to use
    int artefact_do = 0;            // 1-based char for --use-artefact
    int artefact_item = 0;          // item index to use as an artefact
    int cast_do = 0;                // 1-based target char for --cast
    int cast_spell = 0;             // 1-based spell index to cast
    int spells_do = 0;              // 1-based char for --spells
    int train_do = 0;               // 1-based char for --train
    int train_hp = 5;               // HP gain roll for --train
    int house_train_do = 0;         // 1-based char for --house-train (full gate)
    int house_train_payer = 0;      // 1-based payer for --house-train
    int house_train_hp = 5;         // HP gain roll for --house-train
    int house_lang_do = 0;          // 1-based char for --house-language
    int house_lang_payer = 0;       // 1-based payer for --house-language
    int house_lang_roll = -1;       // rand(100) for --house-language (0..99; -1 = RNG)
    int sell_do = 0;               // 1-based char for --sell
    int sell_slot = 0;             // 0-based inventory slot to sell
    int sell_manual_price = 0;     // gold the item sells for (--sell)
    int sell_auto_do = 0;          // 1-based char for --sell-auto (computed price)
    int sell_auto_slot = 0;        // 0-based inventory slot for --sell-auto
    int time_tick_n = 0;           // number of map ticks for --time-tick
    int repair_do = 0;              // 1-based char for --repair
    int repair_slot = 0;            // 0-based inventory slot to repair
    int repair_payer = -1;          // 1-based payer for --repair-payer (-1 = owner)
    bool temple_heal_flag = false;
    bool temple_revive_flag = false;
    bool encounter_flag = false;
    bool amulet_flag = false;
    int amulet_give = 0;          // 1-based character to receive the amulet (0 = none)
    std::string amulet_out;       // where --amulet-give writes the updated save
    int equip_member = 0, equip_slot = -1;  // --equip/--unequip: 1-based member, 0-based slot
    bool equip_do = false, equip_on = true;
    bool decision_flag = false;
    bool round_result_flag = false;
    bool fight_flag = false;
    int fight_hp = 8, fight_count = 2;
    int fight_hit_score = -1;
    // The typed reply for a dungeon record that carries a keyword (+0x00).
    int fight_monster_scen = 0, fight_monster_rec = 12;  // pinned Mercenary
    uint32_t fight_seed = 1;
    std::vector<EncounterGroup> encounter_groups;
    std::vector<RoundRow> round_rows;
    for (int i = 1; i < argc; i++) {
        if (std::string(argv[i]) == "--play" && i + 1 < argc) play = argv[++i];
        else if (std::string(argv[i]) == "--tiled") tiled = true;
        else if (std::string(argv[i]) == "--save" && i + 1 < argc) save = argv[++i];
        else if (std::string(argv[i]) == "--town") town_flag = true;
        else if (std::string(argv[i]) == "--automap") automap_flag = true;
        else if (std::string(argv[i]) == "--charsheet") {
            charsheet_flag = true;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9')
                charsheet_member = atoi(argv[++i]) - 1;  // 1-based on the CLI
        }
        else if (std::string(argv[i]) == "--emporium") emporium_flag = true;
        else if (std::string(argv[i]) == "--emporium-buy" && i + 1 < argc) {
            emporium_buy_flag = true;
            emporium_buy_char = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--bank") bank_flag = true;
        else if (std::string(argv[i]) == "--house") house_flag = true;
        else if (std::string(argv[i]) == "--temple") temple_flag = true;
        else if (std::string(argv[i]) == "--inn-rest") inn_rest_flag = true;
        else if (std::string(argv[i]) == "--inn-rest-pay") {
            inn_rest_pay_flag = true;
            if (i + 1 < argc && argv[i + 1][0] >= '0' && argv[i + 1][0] <= '9')
                inn_rest_pay_cost = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--inn-rest-do" && i + 1 < argc) inn_rest_do = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--inn-rest-rations") inn_rest_rations = true;
        else if (std::string(argv[i]) == "--temple-heal-do" && i + 1 < argc) temple_heal_do = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--temple-heal-payer" && i + 1 < argc) temple_heal_payer = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--learn-magic" && i + 1 < argc) learn_do = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--learn-capacity" && i + 1 < argc) learn_capacity = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--learn-payer" && i + 1 < argc) learn_payer = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--temple-revive-do" && i + 1 < argc) temple_revive_do = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--temple-revive-payer" && i + 1 < argc) temple_revive_payer = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--temple-revive-roll" && i + 1 < argc) temple_revive_roll = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--bank-deposit" && i + 2 < argc) {
            bank_deposit_do = atoi(argv[++i]);
            bank_deposit_amt = (uint32_t)strtoul(argv[++i], nullptr, 10);
        }
        else if (std::string(argv[i]) == "--bank-withdraw" && i + 2 < argc) {
            bank_withdraw_do = atoi(argv[++i]);
            bank_withdraw_amt = (uint32_t)strtoul(argv[++i], nullptr, 10);
        }
        else if (std::string(argv[i]) == "--joint-deposit" && i + 1 < argc) joint_deposit_do = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--buy" && i + 2 < argc) {
            buy_do = atoi(argv[++i]);
            buy_item_idx = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--use" && i + 2 < argc) {
            use_do = atoi(argv[++i]);
            use_item_idx = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--use-artefact" && i + 2 < argc) {
            artefact_do = atoi(argv[++i]);
            artefact_item = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--cast" && i + 2 < argc) {
            cast_do = atoi(argv[++i]);
            cast_spell = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--spells" && i + 1 < argc) spells_do = atoi(argv[++i]);
        else if (std::string(argv[i]) == "--train" && i + 2 < argc) {
            train_do = atoi(argv[++i]);
            train_hp = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--house-train" && i + 3 < argc) {
            house_train_do = atoi(argv[++i]);
            house_train_payer = atoi(argv[++i]);
            house_train_hp = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--house-language" && i + 2 < argc) {
            house_lang_do = atoi(argv[++i]);
            house_lang_payer = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--house-language-roll" && i + 1 < argc) {
            house_lang_roll = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--sell" && i + 3 < argc) {
            sell_do = atoi(argv[++i]);
            sell_slot = atoi(argv[++i]);
            sell_manual_price = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--sell-auto" && i + 2 < argc) {
            sell_auto_do = atoi(argv[++i]);
            sell_auto_slot = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--time-tick" && i + 1 < argc) {
            time_tick_n = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--repair" && i + 2 < argc) {
            repair_do = atoi(argv[++i]);
            repair_slot = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--repair-payer" && i + 1 < argc) {
            repair_payer = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--temple-heal") temple_heal_flag = true;
        else if (std::string(argv[i]) == "--temple-revive") temple_revive_flag = true;
        else if (std::string(argv[i]) == "--decision") decision_flag = true;
        else if (std::string(argv[i]) == "--amulet") amulet_flag = true;
        else if (std::string(argv[i]) == "--amulet-give" && i + 1 < argc) {
            amulet_give = atoi(argv[++i]);
            amulet_flag = true;
        }
        else if (std::string(argv[i]) == "--amulet-out" && i + 1 < argc) amulet_out = argv[++i];
        else if (std::string(argv[i]) == "--equip" && i + 2 < argc) {
            equip_do = true; equip_on = true;
            equip_member = atoi(argv[++i]); equip_slot = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--unequip" && i + 2 < argc) {
            equip_do = true; equip_on = false;
            equip_member = atoi(argv[++i]); equip_slot = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--fight") {
            fight_flag = true;
            // Optional "hp[:count]" defender spec.
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                unsigned hp = 8, count = 2;
                int n = sscanf(argv[++i], "%u:%u", &hp, &count);
                if (n >= 1) fight_hp = (int)hp;
                if (n >= 2) fight_count = (int)count;
            }
        }
        else if (std::string(argv[i]) == "--seed") {
            if (i + 1 < argc) fight_seed = (uint32_t)strtoul(argv[++i], nullptr, 0);
        }
        else if (std::string(argv[i]) == "--monster") {
            if (i + 1 < argc) sscanf(argv[++i], "%d:%d", &fight_monster_scen,
                                     &fight_monster_rec);
        }
        else if (std::string(argv[i]) == "--answer") {
            if (i + 1 < argc) {
                answer_text = argv[++i];
                g_event_answer = &answer_text;
            }
        }
        else if (std::string(argv[i]) == "--hit-score") {
            if (i + 1 < argc) fight_hit_score = atoi(argv[++i]);
        }
        else if (std::string(argv[i]) == "--round-result") {
            round_result_flag = true;
            // Optional "delta:w:p:b:a" row specs (w/p/b 0|1, a 0=Failed
            // 1=Passed 2=out-of-action), one per present member.  Consecutive
            // specs are consumed; anything that is not a spec ends the list.
            while (i + 1 < argc) {
                int delta = 0, w = 0, p = 0, b = 0, a = 1;
                char junk = 0;
                int n = sscanf(argv[i + 1], "%d:%d:%d:%d:%d%c",
                               &delta, &w, &p, &b, &a, &junk);
                if (n < 1 || n > 5) break;
                i++;
                RoundRow row;
                row.hp_delta = delta;
                row.w = w != 0; row.p = p != 0; row.b = b != 0;
                row.attack = (a < 0 || a > 2) ? 1 : a;
                round_rows.push_back(row);
            }
        }
        else if (std::string(argv[i]) == "--encounter") {
            encounter_flag = true;
            // Optional "rec[:count[:rank]]" spec; repeatable for several groups.
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                EncounterGroup g;
                int n = sscanf(argv[++i], "%d:%u:%u", &g.rec, &g.count, &g.rank);
                if (n < 2) g.count = 4;
                if (n < 3) g.rank = 2;
                encounter_groups.push_back(g);
            }
        }
    }
    // Bare --encounter renders the pinned oracle: two Mercenary groups.
    if (encounter_flag && encounter_groups.empty()) {
        encounter_groups.push_back({12, 4, 2});
        encounter_groups.push_back({12, 6, 1});
    }
    // Bare --round-result renders the pinned oracle frame
    // (ref/oracle/round_result.png): the six GAME2 members, Handy's weapon
    // damaged and its action failed, Cassandra down 7 HP.
    if (round_result_flag && round_rows.empty()) {
        round_rows.push_back({0, false, false, false, 1});
        round_rows.push_back({0, false, false, false, 1});
        round_rows.push_back({0, true,  false, false, 0});
        round_rows.push_back({0, false, false, false, 1});
        round_rows.push_back({-7, false, false, false, 1});
        round_rows.push_back({0, false, false, false, 1});
    }
    if (equip_do) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --equip needs a valid --save\n"); return 1; }
        int idx = equip_member - 1;
        if (idx < 0 || idx >= (int)sg.chars.size() || sg.chars[idx].present == 0) {
            fprintf(stderr, "lof: --equip %d: no present character\n", equip_member);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --equip needs --amulet-out\n"); return 1; }
        if (!equip_item(sg.chars[idx], equip_slot, equip_on)) {
            fprintf(stderr, "lof: --equip %d slot %d: cannot %s (empty slot, bad index, or NSC)\n",
                    equip_member, equip_slot, equip_on ? "equip" : "unequip");
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: character %d %s slot %d\n", equip_member,
                equip_on ? "equipped" : "unequipped", equip_slot);
        return 0;
    }

    if (inn_rest_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --inn-rest-do needs a valid --save\n"); return 1; }
        int idx = inn_rest_do - 1;
        if (idx < 0 || idx >= (int)sg.chars.size() || sg.chars[idx].present == 0) {
            fprintf(stderr, "lof: --inn-rest-do %d: no present character\n", inn_rest_do);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --inn-rest-do needs --amulet-out\n"); return 1; }
        int cost = rest_cost(sg, inn_rest_rations);
        if (!pay_gold(sg.chars[idx], cost)) {
            fprintf(stderr, "lof: character %d cannot pay %d gold\n", inn_rest_do, cost);
            return 1;
        }
        rest_party(sg, inn_rest_rations);
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: rested; character %d paid %d gold%s\n", inn_rest_do, cost,
                inn_rest_rations ? " (rations replenished)" : "");
        return 0;
    }
    if (temple_heal_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --temple-heal-do needs a valid --save\n"); return 1; }
        int h = temple_heal_do - 1;
        if (h < 0 || h >= (int)sg.chars.size() || sg.chars[h].present == 0) {
            fprintf(stderr, "lof: --temple-heal-do %d: no present character\n", temple_heal_do);
            return 1;
        }
        int p = temple_heal_payer > 0 ? temple_heal_payer - 1 : h;
        if (p < 0 || p >= (int)sg.chars.size() || sg.chars[p].present == 0) {
            fprintf(stderr, "lof: --temple-heal-payer %d: no present character\n", p + 1);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --temple-heal-do needs --amulet-out\n"); return 1; }
        int cost = temple_heal_cost(sg.chars[h]);
        if (cost == 0) {
            fprintf(stderr, "lof: character %d is already at full health\n", temple_heal_do);
            return 1;
        }
        if (!pay_gold(sg.chars[p], cost)) {
            fprintf(stderr, "lof: character %d cannot pay %d gold\n", p + 1, cost);
            return 1;
        }
        temple_heal_apply(sg.chars[h]);
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: healed character %d for %d gold (payer %d)\n",
                temple_heal_do, cost, p + 1);
        return 0;
    }
    if (learn_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --learn-magic needs a valid --save\n"); return 1; }
        int h = learn_do - 1;
        if (h < 0 || h >= (int)sg.chars.size() || sg.chars[h].present == 0) {
            fprintf(stderr, "lof: --learn-magic %d: no present character\n", learn_do);
            return 1;
        }
        int p = learn_payer > 0 ? learn_payer - 1 : h;
        if (p < 0 || p >= (int)sg.chars.size() || sg.chars[p].present == 0) {
            fprintf(stderr, "lof: --learn-payer %d: no present character\n", p + 1);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --learn-magic needs --amulet-out\n"); return 1; }
        LearnGate g = learn_magic_gate(sg.chars[h]);
        if (g == LearnGate::NoSpellbook) {
            fprintf(stderr, "lof: character %d needs at least a spellbook (item 40 or prof 3/4)\n", learn_do);
            return 1;
        }
        if (g == LearnGate::NoCapacity) {
            fprintf(stderr, "lof: character %d cannot, at the moment, learn new spells\n", learn_do);
            return 1;
        }
        int learned = sg.chars[h].raw[kCharFlag6a];
        int cap = learn_capacity > 0 ? learn_capacity : spell_capacity(sg.chars[h]);
        int n = cap - learned;
        if (n <= 0) {
            fprintf(stderr, "lof: character %d cannot learn more (learned %d, capacity %d)\n",
                    learn_do, learned, cap);
            return 1;
        }
        int cost = learn_cost(cap, learned);
        if (!pay_gold(sg.chars[p], cost)) {
            fprintf(stderr, "lof: character %d cannot pay %d gold\n", p + 1, cost);
            return 1;
        }
        if (!learn_spells(sg.chars[h], cap)) {
            fprintf(stderr, "lof: character %d has no magic school\n", learn_do);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: taught character %d %d spell(s) for %d gold (payer %d); Concentration improves!\n",
                learn_do, n, cost, p + 1);
        return 0;
    }
    if (temple_revive_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --temple-revive-do needs a valid --save\n"); return 1; }
        int h = temple_revive_do - 1;
        if (h < 0 || h >= (int)sg.chars.size() || sg.chars[h].present == 0) {
            fprintf(stderr, "lof: --temple-revive-do %d: no present character\n", temple_revive_do);
            return 1;
        }
        int p = temple_revive_payer > 0 ? temple_revive_payer - 1 : h;
        if (p < 0 || p >= (int)sg.chars.size() || sg.chars[p].present == 0) {
            fprintf(stderr, "lof: --temple-revive-payer %d: no present character\n", p + 1);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --temple-revive-do needs --amulet-out\n"); return 1; }
        int cost = temple_revive_cost(sg.chars[h]);
        if (!pay_gold(sg.chars[p], cost)) {
            fprintf(stderr, "lof: character %d cannot pay %d gold\n", p + 1, cost);
            return 1;
        }
        bool ok = temple_revive(sg.chars[h], temple_revive_roll);
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: revive of character %d %s (paid %d gold)\n",
                temple_revive_do, ok ? "succeeded" : "failed", cost);
        return 0;
    }
    if (bank_deposit_do > 0 || bank_withdraw_do > 0) {
        bool is_dep = bank_deposit_do > 0;
        int who = is_dep ? bank_deposit_do : bank_withdraw_do;
        uint32_t amt = is_dep ? bank_deposit_amt : bank_withdraw_amt;
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: bank needs a valid --save\n"); return 1; }
        int idx = who - 1;
        if (idx < 0 || idx >= (int)sg.chars.size() || sg.chars[idx].present == 0) {
            fprintf(stderr, "lof: bank %d: no present character\n", who);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: bank needs --amulet-out\n"); return 1; }
        if (amt == 0) amt = is_dep ? char_gold(sg.chars[idx]) : char_bank(sg.chars[idx]);
        bool ok = is_dep ? bank_deposit(sg.chars[idx], amt)
                         : bank_withdraw(sg.chars[idx], amt);
        if (!ok) {
            fprintf(stderr, "lof: character %d has not enough %s for %u\n", who,
                    is_dep ? "gold" : "account", amt);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: %s %u for character %d (gold %u, account %u)\n",
                is_dep ? "deposited" : "withdrew", amt, who,
                char_gold(sg.chars[idx]), char_bank(sg.chars[idx]));
        return 0;
    }
    if (joint_deposit_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --joint-deposit needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --joint-deposit needs --amulet-out\n"); return 1; }
        if (!joint_deposit(sg, joint_deposit_do - 1)) {
            fprintf(stderr, "lof: joint deposit to character %d failed (no gold or too heavy)\n",
                    joint_deposit_do);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: joint deposit -> character %d (gold %u)\n",
                joint_deposit_do, char_gold(sg.chars[joint_deposit_do - 1]));
        return 0;
    }
    if (buy_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --buy needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --buy needs --amulet-out\n"); return 1; }
        const ItemRecord* it = item_by_index(buy_item_idx);
        if (!it) { fprintf(stderr, "lof: --buy %d: no such item\n", buy_item_idx); return 1; }
        int price = it->price;
        ShopData shop = load_shop(dir + "/ROST/SHOP");
        if (!buy_item(sg, buy_do - 1, buy_item_idx, &shop)) {
            fprintf(stderr, "lof: cannot buy item %d for character %d (price %d)\n",
                    buy_item_idx, buy_do, price);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: character %d bought '%s' for %d gold (gold now %u)\n",
                buy_do, it->name.c_str(), price, char_gold(sg.chars[buy_do - 1]));
        return 0;
    }
    if (artefact_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --use-artefact needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --use-artefact needs --amulet-out\n"); return 1; }
        if (artefact_do - 1 < 0 || artefact_do - 1 >= (int)sg.chars.size() ||
            sg.chars[artefact_do - 1].present == 0) {
            fprintf(stderr, "lof: --use-artefact %d: no such character\n", artefact_do);
            return 1;
        }
        const ItemRecord* it = item_by_index(artefact_item);
        if (!it) { fprintf(stderr, "lof: --use-artefact: no such item %d\n", artefact_item); return 1; }
        SaveChar& c = sg.chars[artefact_do - 1];
        UseArtefactResult r = use_artefact(c, artefact_item);
        if (r.not_modelled) {
            fprintf(stderr, "lof: item %d ('%s'): use-artefact path not modelled\n",
                    artefact_item, it->name.c_str());
            return 1;
        }
        if (!r.ok) {
            fprintf(stderr, "lof: %s %s\n", c.name.c_str(), r.msg.c_str());
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: %s used '%s': %s%s\n", c.name.c_str(), it->name.c_str(),
                r.msg.c_str(), r.consumed_oil ? " (consumed a Flask of oil)" : "");
        return 0;
    }
    if (use_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --use needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --use needs --amulet-out\n"); return 1; }
        if (use_do - 1 < 0 || use_do - 1 >= (int)sg.chars.size() ||
            sg.chars[use_do - 1].present == 0) {
            fprintf(stderr, "lof: --use %d: no such character\n", use_do);
            return 1;
        }
        const ItemRecord* it = item_by_index(use_item_idx);
        if (!it) { fprintf(stderr, "lof: --use: no such item %d\n", use_item_idx); return 1; }
        SaveChar& c = sg.chars[use_do - 1];
        auto hp_of = [](const SaveChar& sc) {
            return (uint16_t)(sc.raw[kCharHpCur22] | (sc.raw[kCharHpCur22 + 1] << 8));
        };
        uint16_t hp_before = hp_of(c);
        std::string verb = use_item_effect(c, use_item_idx);
        if (verb.empty()) {
            fprintf(stderr, "lof: item %d ('%s') has no derived use-effect\n",
                    use_item_idx, it->name.c_str());
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: character %d used '%s' (%s); hp %u -> %u\n",
                use_do, it->name.c_str(), verb.c_str(), hp_before, hp_of(c));
        return 0;
    }
    if (cast_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --cast needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --cast needs --amulet-out\n"); return 1; }
        if (cast_do - 1 < 0 || cast_do - 1 >= (int)sg.chars.size() ||
            sg.chars[cast_do - 1].present == 0) {
            fprintf(stderr, "lof: --cast %d: no such character\n", cast_do);
            return 1;
        }
        const SpellRecord* sp = spell_by_index(cast_spell);
        if (!sp) { fprintf(stderr, "lof: --cast: no such spell %d\n", cast_spell); return 1; }
        SaveChar& c = sg.chars[cast_do - 1];
        auto hp_of = [](const SaveChar& sc) {
            return (uint16_t)(sc.raw[kCharHpCur22] | (sc.raw[kCharHpCur22 + 1] << 8));
        };
        uint16_t hp_before = hp_of(c);
        std::string verb = apply_spell_effect(c, *sp);
        if (verb.empty()) {
            fprintf(stderr, "lof: spell %d ('%s') has no derived character effect\n",
                    cast_spell, sp->name.c_str());
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        fprintf(stderr, "lof: cast '%s' on character %d (%s); hp %u -> %u\n",
                sp->name.c_str(), cast_do, verb.c_str(), hp_before, hp_of(c));
        return 0;
    }
    if (spells_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --spells needs a valid --save\n"); return 1; }
        if (spells_do - 1 < 0 || spells_do - 1 >= (int)sg.chars.size()) {
            fprintf(stderr, "lof: --spells %d: no such character\n", spells_do);
            return 1;
        }
        auto slots = spell_slots(sg.chars[spells_do - 1]);
        if (slots.empty()) {
            printf("lof: character %d has no memorised spells\n", spells_do);
            return 0;
        }
        printf("lof: character %d memorised spells:", spells_do);
        for (auto& sl : slots) {
            const SpellRecord* sp = spell_by_index(sl.index);
            printf(" [%d] %s (x%d)", sl.index, sp ? sp->name.c_str() : "?", sl.charges);
        }
        printf("\n");
        return 0;
    }
    if (train_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --train needs a valid --save\n"); return 1; }
        if (train_do - 1 < 0 || train_do - 1 >= (int)sg.chars.size() ||
            sg.chars[train_do - 1].present == 0) {
            fprintf(stderr, "lof: --train %d: no such character\n", train_do);
            return 1;
        }
        LevelUpResult lr = level_up(sg.chars[train_do - 1], train_hp);
        if (!amulet_out.empty() &&
            !write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        // Engine level-up text (image 0x9144..0x9459): "<name> enters the %ld
        // rank." (ds:0x4EA6), then per improved skill "<name> profits from
        // training." (ds:0x4EBC) and "<skill> improves!" (ds:0x4ED4), each on
        // its own line.
        const std::string& nm = sg.chars[train_do - 1].name;
        printf("lof: %s enters the %d rank.\n", nm.c_str(), lr.new_level);
        for (auto& s : lr.improved)
            printf("%s profits from training.\n%s improves!\n", nm.c_str(), s.c_str());
        return 0;
    }
    if (house_train_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --house-train needs a valid --save\n"); return 1; }
        if (house_train_do - 1 < 0 || house_train_do - 1 >= (int)sg.chars.size()) {
            fprintf(stderr, "lof: --house-train %d: no such character\n", house_train_do);
            return 1;
        }
        TrainResult tr = train_character(sg, house_train_do - 1,
                                         house_train_payer - 1, house_train_hp);
        if (tr.xp_short) {
            printf("lof: character %d needs %u more experience points to climb to "
                   "level %d\n", house_train_do, tr.xp_needed - tr.xp_have,
                   sg.chars[house_train_do - 1].raw[0x17] + 1);
            return 0;
        }
        if (tr.gold_short) {
            printf("lof: cannot afford %u gold to train character %d\n",
                   tr.gold_cost, house_train_do);
            return 0;
        }
        if (!tr.ok) {
            fprintf(stderr, "lof: --house-train %d: not a present character\n",
                    house_train_do);
            return 1;
        }
        if (!amulet_out.empty() &&
            !write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        // House success text: "The Grand Board of Trades decides that " precedes
        // the level-up rank line; then the per-skill training lines.
        const std::string& nm = sg.chars[house_train_do - 1].name;
        printf("lof: The Grand Board of Trades decides that %s enters the %d rank.\n",
               nm.c_str(), tr.level.new_level);
        for (auto& s : tr.level.improved)
            printf("%s profits from training.\n%s improves!\n", nm.c_str(), s.c_str());
        return 0;
    }
    if (house_lang_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --house-language needs a valid --save\n"); return 1; }
        if (house_lang_do - 1 < 0 || house_lang_do - 1 >= (int)sg.chars.size() ||
            sg.chars[house_lang_do - 1].present == 0) {
            fprintf(stderr, "lof: --house-language %d: no such character\n", house_lang_do);
            return 1;
        }
        LearnLanguageResult lr = learn_language(sg, house_lang_do - 1,
                                                house_lang_payer - 1, nullptr,
                                                house_lang_roll);
        if (!amulet_out.empty() &&
            !write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        const std::string& nm = sg.chars[house_lang_do - 1].name;
        std::vector<std::string> langs = language_names();
        std::string lname = (lr.slot >= 0 && lr.slot < (int)langs.size())
                                ? langs[lr.slot] : "";
        if (lr.full) {
            printf("lof: %s has great command of all languages that we teach, "
                   "send another scholar.\n", nm.c_str());
        } else if (lr.gold_short) {
            printf("lof: cannot afford %u gold to teach %s a language\n",
                   lr.cost, nm.c_str());
        } else if (lr.ok) {
            printf("lof: %s is now able to %s.\n", nm.c_str(), lname.c_str());
        } else {
            printf("lof: %s fails on learning the spells through insufficient "
                   "concentration!\n", nm.c_str());
        }
        return 0;
    }
    if (time_tick_n > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --time-tick needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --time-tick needs --amulet-out\n"); return 1; }
        for (int i = 0; i < time_tick_n; ++i) world_tick(sg);
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        printf("lof: advanced %d tick(s), time of day now %d\n",
               time_tick_n, sg.time_of_day);
        return 0;
    }
    if (sell_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --sell needs a valid --save\n"); return 1; }
        if (sell_do - 1 < 0 || sell_do - 1 >= (int)sg.chars.size() ||
            !sg.chars[sell_do - 1].present) {
            fprintf(stderr, "lof: --sell %d: no such character\n", sell_do);
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --sell needs --amulet-out\n"); return 1; }
        if (!sell_item(sg.chars[sell_do - 1], sell_slot, (uint32_t)sell_manual_price)) {
            fprintf(stderr, "lof: --sell %d slot %d: empty or invalid\n",
                    sell_do, sell_slot);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        printf("lof: character %d sold slot %d for %d gold\n",
               sell_do, sell_slot, sell_manual_price);
        return 0;
    }
    if (sell_auto_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --sell-auto needs a valid --save\n"); return 1; }
        if (sell_auto_do - 1 < 0 || sell_auto_do - 1 >= (int)sg.chars.size() ||
            !sg.chars[sell_auto_do - 1].present) {
            fprintf(stderr, "lof: --sell-auto %d: no such character\n", sell_auto_do);
            return 1;
        }
        SaveChar& c = sg.chars[sell_auto_do - 1];
        if (sell_auto_slot < 0 || sell_auto_slot >= (int)kCharInvCount) {
            fprintf(stderr, "lof: --sell-auto: bad slot %d\n", sell_auto_slot); return 1;
        }
        uint8_t* p = &c.raw[kCharInv82 + sell_auto_slot * kCharInvStride];
        int item = p[0];
        if (item == 0) {
            fprintf(stderr, "lof: --sell-auto %d slot %d: empty\n", sell_auto_do, sell_auto_slot);
            return 1;
        }
        int cond = p[3];
        int price = sell_price(item, cond);
        uint16_t wmax = (uint16_t)(c.raw[kCharWeight64] | (c.raw[kCharWeight64 + 1] << 8));
        uint16_t wcur = (uint16_t)(c.raw[kCharWeight66] | (c.raw[kCharWeight66 + 1] << 8));
        if ((uint32_t)wcur + (uint32_t)price > wmax) {
            fprintf(stderr, "lof: --sell-auto: too heavy (gold would exceed carry weight)\n");
            return 1;
        }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --sell-auto needs --amulet-out\n"); return 1; }
        if (!sell_item(c, sell_auto_slot, (uint32_t)price)) {
            fprintf(stderr, "lof: --sell-auto %d slot %d: failed\n", sell_auto_do, sell_auto_slot);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        printf("lof: character %d sold slot %d (item %d, cond %d) for %d gold\n",
               sell_auto_do, sell_auto_slot, item, cond, price);
        return 0;
    }
    if (repair_do > 0) {
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        if (!have_sg) { fprintf(stderr, "lof: --repair needs a valid --save\n"); return 1; }
        if (amulet_out.empty()) { fprintf(stderr, "lof: --repair needs --amulet-out\n"); return 1; }
        if (repair_do - 1 < 0 || repair_do - 1 >= (int)sg.chars.size() ||
            sg.chars[repair_do - 1].present == 0) {
            fprintf(stderr, "lof: --repair %d: no such character\n", repair_do);
            return 1;
        }
        if (repair_slot < 0 || repair_slot >= (int)kCharInvCount) {
            fprintf(stderr, "lof: --repair slot %d out of range\n", repair_slot);
            return 1;
        }
        const uint8_t* p = &sg.chars[repair_do - 1].raw[kCharInv82 + repair_slot * kCharInvStride];
        int item = p[0];
        int cond_before = p[3];
        if (item == 0) { fprintf(stderr, "lof: --repair: slot %d is empty\n", repair_slot); return 1; }
        const ItemRecord* it = item_by_index(item);
        int cost = it ? repair_cost(item, cond_before) : 0;
        int payer0 = (repair_payer > 0) ? repair_payer - 1 : -1;
        if (!repair_item(sg, repair_do - 1, repair_slot, payer0)) {
            fprintf(stderr, "lof: cannot repair slot %d ('%s', condition %d)\n",
                    repair_slot, it ? it->name.c_str() : "?", cond_before);
            return 1;
        }
        if (!write_save_file(amulet_out, build_save(sg))) {
            fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
            return 1;
        }
        int payer1 = (repair_payer > 0) ? repair_payer : repair_do;
        fprintf(stderr, "lof: repaired '%s' (condition %d -> 100) for %d gold, paid by character %d (gold now %u)\n",
                it->name.c_str(), cond_before, cost, payer1, char_gold(sg.chars[payer1 - 1]));
        return 0;
    }
    if (charsheet_flag) {
        std::string err;
        Screen s;
        SaveGame bsg;
        bool have_sg = false;
        if (!save.empty()) { bsg = load_save(save); have_sg = bsg.ok; }
        if (!compose_charsheet_screen(dir, bsg, have_sg, charsheet_member, s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    if (town_flag || emporium_flag || emporium_buy_flag || bank_flag || house_flag || temple_flag ||
        inn_rest_flag || inn_rest_pay_flag || temple_heal_flag || temple_revive_flag) {
        std::string err;
        Screen s;
        SaveGame bsg;
        const SaveGame* sgptr = nullptr;
        if (!save.empty()) { bsg = load_save(save); if (bsg.ok) sgptr = &bsg; }
        if (emporium_buy_flag && !sgptr) {
            fprintf(stderr, "lof: --emporium-buy needs a valid --save\n");
            return 1;
        }
        bool ok = temple_heal_flag   ? compose_temple_prompt(dir, "Whose wounds should",
                                                             "we heal (1-6)?", s, err, sgptr)
                  : temple_revive_flag ? compose_temple_prompt(dir, "Who should be revived",
                                                             "(1-6)?", s, err, sgptr)
                  : inn_rest_flag      ? compose_inn_rest_screen(dir, s, err, sgptr)
                  : inn_rest_pay_flag  ? compose_inn_rest_pay_screen(dir, inn_rest_pay_cost, s, err, sgptr)
                  : temple_flag  ? compose_temple_screen(dir, s, err, sgptr)
                  : house_flag    ? compose_house_screen(dir, s, err, sgptr)
                  : bank_flag   ? compose_bank_screen(dir, s, err, sgptr)
                  : emporium_flag ? compose_emporium_screen(dir, s, err, sgptr)
                  : emporium_buy_flag ? compose_emporium_buy_screen(
                        dir, emporium_buy_char - 1, *sgptr, load_shop(dir + "/ROST/SHOP"), s, err)
                                : compose_town_screen(dir, town_name_from_save(save), s, err, sgptr);
        if (!ok) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    if (automap_flag) {
        std::string err;
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) { sg = load_save(save); have_sg = sg.ok; }
        Screen s;
        if (!compose_automap_screen(dir, sg, have_sg, s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    if (encounter_flag) {
        std::string err;
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) {
            sg = load_save(save);
            have_sg = sg.ok;
        }
        std::vector<SnsRecord> roster = monster_roster(dir, 0);
        int sprite_ch = dungeon_room_art_number(dir, 0, encounter_groups[0].rec);
        if (sprite_ch < 0) sprite_ch = 0;
        std::string intro = combat_intro_names().at(0);
        Screen s;
        if (!compose_encounter_screen(dir, intro.c_str(), encounter_groups, roster,
                                      sprite_ch, sg, have_sg, s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    if (amulet_flag) {
        std::string err;
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) {
            sg = load_save(save);
            have_sg = sg.ok;
        }
        if (amulet_give > 0) {
            if (!have_sg) { fprintf(stderr, "lof: --amulet-give needs --save\n"); return 1; }
            int idx = amulet_give - 1;
            if (idx < 0 || idx >= (int)sg.chars.size() || sg.chars[idx].present == 0) {
                fprintf(stderr, "lof: --amulet-give %d: no present character\n", amulet_give);
                return 1;
            }
            if (amulet_out.empty()) { fprintf(stderr, "lof: --amulet-give needs --amulet-out\n"); return 1; }
            int slot = give_item(sg.chars[idx], kItemAmulet);
            if (slot < 0) { fprintf(stderr, "lof: inventory full\n"); return 1; }
            if (!write_save_file(amulet_out, build_save(sg))) {
                fprintf(stderr, "lof: cannot write %s\n", amulet_out.c_str());
                return 1;
            }
            fprintf(stderr, "lof: gave %s to character %d (slot %d)\n",
                    item_by_index(kItemAmulet)->name.c_str(), amulet_give, slot);
        }
        Screen s;
        if (!compose_amulet_screen(dir, sg, have_sg, s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    // --fight: resolve one melee round for the save's party against a synthetic
    // defender group, print the table and (with --shot) render it.  The round
    // model is the derived one (port/combat.h).
    if (fight_flag) {
        std::string err;
        if (save.empty()) { fprintf(stderr, "lof: --fight needs --save\n"); return 1; }
        SaveGame sg = load_save(save);
        if (!sg.ok) { fprintf(stderr, "lof: --fight needs a valid --save\n"); return 1; }
        // The defender row comes from the NSC record's own combat record
        // (defender_row(), builder 0x27A1E), so the hit score uses the
        // engine's data instead of a measured constant.
        PartyRow def_row = encounter_defender_row(dir, fight_monster_scen,
                                                 fight_monster_rec, fight_hp);
        std::vector<Combatant> party =
            build_party_combatants(sg, fight_hit_score, def_row);
        std::vector<Combatant> defenders = build_defenders(fight_count, fight_hp);
        for (Combatant& d : defenders) d.melee.xp_mult = 0;
        // The defenders' XP multiplier is their NSC record's +0x2c byte (the
        // builder at 0x1195A copies the 78-byte record into the combat record,
        // so +0x2c == stats[6]).  `--monster SCEN:REC` selects the record;
        // the default is the pinned oracle's Mercenary (NSC00 record 12).
        {
            char p[32];
            snprintf(p, sizeof p, "/SYST/NSC%02d", fight_monster_scen);
            auto recs = load_nsc(dir + p);
            if (fight_monster_rec >= 1 &&
                fight_monster_rec <= (int)recs.size()) {
                int xm = xp_per_damage(recs[fight_monster_rec - 1].stats[6]);
                for (Combatant& d : defenders) d.melee.xp_mult = xm;
            }
        }
        std::vector<uint32_t> exp_before;
        for (const Combatant& m : party) exp_before.push_back(m.exp);
        CombatRng rng;
        rng.seed = fight_seed;
        RoundResult rr = resolve_round(rng, party, defenders);
        printf("round seed=%u defenders=%d hp=%d\n", fight_seed, fight_count, fight_hp);
        for (size_t i = 0; i < party.size(); i++) {
            const CombatRoundRow& r = rr.rows[i];
            printf("  %d %-10s hp %3d/%3d  %+4d  %s  WPB=%d%d%d\n", (int)i + 1,
                   party[i].name.c_str(), party[i].hp, party[i].max_hp,
                   r.hp_delta,
                   r.attack == 2 ? "out of action"
                                 : (r.attack == 1 ? "Passed" : "Failed"),
                   r.w ? 1 : 0, r.p ? 1 : 0, r.b ? 1 : 0);
        }
        for (const Combatant& d : defenders)
            printf("  defender %-10s hp %3d/%3d %s\n", d.name.c_str(), d.hp,
                   d.max_hp, d.hp > 0 ? "" : "(down)");
        for (size_t i = 0; i < party.size(); i++)
            if (party[i].exp != exp_before[i])
                printf("  xp %-10s +%u\n", party[i].name.c_str(),
                       (unsigned)(party[i].exp - exp_before[i]));
        if (!shot.empty()) {
            std::vector<RoundRow> rows;
            for (const CombatRoundRow& cr : rr.rows) {
                RoundRow row;
                row.hp_delta = cr.hp_delta;
                row.w = cr.w;
                row.p = cr.p;
                row.b = cr.b;
                row.attack = cr.attack;
                rows.push_back(row);
            }
            int sprite_ch = dungeon_room_art_number(dir, 0, 12);
            if (sprite_ch < 0) sprite_ch = 24;
            Screen s;
            if (!compose_round_result_screen(dir, sprite_ch, sg, true, rows, s, err)) {
                fprintf(stderr, "lof: %s\n", err.c_str());
                return 1;
            }
            if (!save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        }
        return 0;
    }
    if (decision_flag) {
        std::string err;
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) {
            sg = load_save(save);
            have_sg = sg.ok;
        }
        if (!have_sg) { fprintf(stderr, "lof: --decision needs a valid --save\n"); return 1; }
        // The encounter that precedes the decision screen: the oracle capture
        // shows the same viewport as ref/oracle/combat.png (the Mercenary
        // encounter, SYST/NSC00 record 12 -> CHAR0/CH24).
        int sprite_ch = dungeon_room_art_number(dir, 0, 12);
        if (sprite_ch < 0) {
            fprintf(stderr, "lof: --decision needs SYST/NSC00 record 12\n");
            return 1;
        }
        Screen s;
        if (!compose_decision_screen(dir, sprite_ch, sg, have_sg, s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    if (round_result_flag) {
        std::string err;
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) {
            sg = load_save(save);
            have_sg = sg.ok;
        }
        if (!have_sg) { fprintf(stderr, "lof: --round-result needs a valid --save\n"); return 1; }
        // The table is drawn over the encounter that produced the round; the
        // oracle frame follows the same Mercenary encounter as --decision.
        int sprite_ch = dungeon_room_art_number(dir, 0, 12);
        if (sprite_ch < 0) {
            fprintf(stderr, "lof: --round-result needs SYST/NSC00 record 12\n");
            return 1;
        }
        Screen s;
        if (!compose_round_result_screen(dir, sprite_ch, sg, have_sg, round_rows,
                                         s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }
    if (!play.empty()) {
        std::string err;
        // "auto" picks the view tile from the save's location (EGA/D<ones>/
        // DP001), so a save slot can be rendered without naming the directory.
        SaveGame sg;
        bool have_sg = false;
        if (!save.empty()) {
            sg = load_save(save);
            have_sg = sg.ok;
        }
        if (play == "auto") {
            if (!have_sg) { fprintf(stderr, "lof: --play auto needs a valid --save\n"); return 1; }
            std::string vd = dungeon_view_dir(save_location(sg));
            if (vd.empty()) { fprintf(stderr, "lof: save has no view directory\n"); return 1; }
            play = vd + "/DP001";
        }
        Screen s;
        if (tiled && have_sg) {
            uint16_t location = save_location(sg);
            Dungeon d;
            DungeonPos pos;
            if (!load_dungeon(dir + "/DNGS/" + dungeon_map_name(location), d, &err)) {
                fprintf(stderr, "lof: %s\n", err.c_str());
                return 1;
            }
            place_party_from_save(d, sg, pos);
            const char* ov = getenv("LOF_TILEDPOS");
            if (ov) {
                int ox, oy, of;
                if (sscanf(ov, "%d,%d,%d", &ox, &oy, &of) == 3) {
                    pos.x = ox; pos.y = oy; pos.facing = of;
                }
            }
            if (!compose_play_screen(dir, "", sg, true, s, err, /*with_view=*/false)) {
                fprintf(stderr, "lof: %s\n", err.c_str());
                return 1;
            }
            uint8_t codes[22];
            dungeon_view_codes(d, pos, codes);
            render_dungeon_tiled(s, dir, location, codes, pos.facing == 1 || pos.facing == 3);
        } else if (!compose_play_screen(dir, play, sg, have_sg, s, err)) {
            fprintf(stderr, "lof: %s\n", err.c_str());
            return 1;
        }
        if (have_cursor) draw_cursor(s, cur_x, cur_y);
        if (have_shot && !save_png(shot, s)) { fprintf(stderr, "lof: cannot write %s\n", shot.c_str()); return 1; }
        if (!headless) present_sdl(s, "Legend of Faerghail");
        return 0;
    }

    // LOF's intro sequence (from the asset table at image offset 0x35EC8):
    // title graphic (EGA/IN/TITL) -> credits still (EGA/IN/CRED) -> main menu,
    // which is the menu background (EGA/UP/MSCR) with the menu frame
    // (EGA/UP/MENU) composited at (7,4).  Screen positions were recovered by
    // template-matching the decoded assets against DOSBox captures.
    std::string err;
    std::vector<Screen> frames;

    Screen title;
    title.resize(320, 200);
    title.clear(0);
    if (show_ega(title, dir + "/EGA/IN/TITL", true, &err)) frames.push_back(title);

    Screen cred;
    cred.resize(320, 200);
    cred.clear(0);
    if (show_ega(cred, dir + "/EGA/IN/CRED", false, &err)) frames.push_back(cred);

    // Main menu.
    Screen menu;
    if (compose_menu_screen(dir, menu, err)) frames.push_back(menu);

    if (frames.empty()) { fprintf(stderr, "lof: %s\n", err.c_str()); return 1; }
    if (shot_frame >= 0 && (size_t)shot_frame < frames.size()) scr = frames[shot_frame];
    else scr = frames.back();
    if (have_cursor) draw_cursor(scr, cur_x, cur_y);

    if (have_shot && !save_png(shot, scr)) {
        fprintf(stderr, "lof: cannot write %s\n", shot.c_str());
        return 1;
    }
    if (!headless) present_sdl_frames(frames, "Legend of Faerghail");
    return 0;
}
