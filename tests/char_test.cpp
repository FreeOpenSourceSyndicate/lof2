// Self-test for the character / item / scenario data readers (workstream B).
//
// The synthetic part always runs (no game data required) and checks the SPEC
// record layout and field decoding.  When the game data is present it also
// checks the real SYST/SPEC0 and ROST/ROST files against known values.
#include "char.h"
#include "combat.h"
#include "data.h"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace lofport;

static std::vector<uint8_t> slurp(const std::string& path) {
    std::vector<uint8_t> out;
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return out;
    uint8_t buf[4096];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0)
        out.insert(out.end(), buf, buf + n);
    std::fclose(f);
    return out;
}

static void put16(std::vector<uint8_t>& v, size_t off, uint16_t val) {
    v[off] = (uint8_t)(val & 0xff);
    v[off + 1] = (uint8_t)(val >> 8);
}

static void putstr(std::vector<uint8_t>& v, size_t off, const char* s, size_t limit) {
    size_t n = std::strlen(s);
    assert(n < limit);
    std::memcpy(&v[off], s, n);
    v[off + n] = 0;
}

// The ROST per-record integrity fold (asm 0x1BF18): alternating ADD/XOR with a
// seed of 1, NUL bytes counted as 1.  Hand-computed cases pin the algorithm.
static void synthetic_rost_checksum() {
    std::vector<uint8_t> rec(410, 0);
    // All-zero record: every byte becomes 1.  Even indices (205 of them) ADD 1,
    // odd indices (205) XOR 1; the alternating fold lands on 411 (0x19b).
    assert(rost_record_checksum(rec.data()) == 411u);

    // rec[0] is an even index: 0 -> 1, then 5, so the fold adds 4 -> 415.
    rec[0] = 5;
    assert(rost_record_checksum(rec.data()) == 415u);

    // rec[1] is an odd index: the byte XORs 3 instead of 1, shifting the fold
    // by -2 -> 413.
    rec[1] = 3;
    assert(rost_record_checksum(rec.data()) == 413u);

    // The high word stays 0 for these inputs, so the trailer is a 16-bit value.
    assert((rost_record_checksum(rec.data()) >> 16) == 0);
}

// load_rost() must surface the trailer check through `intact`.  Round-trip a
// synthetic one-record file: a correct trailer is intact; flipping a payload
// byte (leaving the trailer) must clear it.
static void synthetic_rost_load() {
    std::vector<uint8_t> img(1 + kRostRecordSize, 0);
    img[0] = 1;                      // one record
    uint8_t* rec = img.data() + 1;
    rec[0x00] = 1;                   // present flag
    std::memcpy(rec + 0x01, "Tester", 6);
    uint32_t ck = rost_record_checksum(rec);
    for (int b = 0; b < 4; b++) rec[410 + b] = (uint8_t)(ck >> (8 * b));

    const char* path = "char_test_rost.tmp";
    auto write = [&] {
        FILE* f = fopen(path, "wb");
        assert(f);
        fwrite(img.data(), 1, img.size(), f);
        fclose(f);
    };
    write();
    auto a = load_rost(path);
    assert(a.size() == 1 && a[0].name == "Tester" && a[0].intact);

    img[1 + 5] ^= 0xff;              // tamper a payload byte, keep the trailer
    write();
    auto b = load_rost(path);
    assert(b.size() == 1 && !b[0].intact);
    std::remove(path);
}

// Build a one-record SPEC image with recognisable field values and confirm the
// parser recovers every field.
static void synthetic_spec() {
    std::vector<uint8_t> img(1 + kSpecRecordSize, 0);
    img[0] = 1;
    uint8_t* r = &img[1];

    // keyword / text_a / text_b
    putstr(img, 1 + 0x00, "Swordfish", 0x0e);
    putstr(img, 1 + 0x0e, "Hello world", 0x4a - 0x0e);
    putstr(img, 1 + 0x50, "A big pile of bones.", 0xc6 - 0x50);

    r[0x4b] = 1;
    put16(img, 1 + 0x4c, 0x1234);
    put16(img, 1 + 0x4e, (uint16_t)(int16_t)-4);
    r[0xc9] = 7;
    put16(img, 1 + 0xda, 321);
    put16(img, 1 + 0xe2, 25);   // SPEC_TYPE_ELEMENTAL
    put16(img, 1 + 0xe4, 9);
    put16(img, 1 + 0xe6, 111);
    put16(img, 1 + 0xe8, 222);

    SpecTable t;
    assert(parse_spec(img, t));
    assert(t.ok);
    assert(t.declared_count == 1);
    assert(t.records.size() == 1);

    const SpecRecord& rec = t.records[0];
    assert(rec.keyword == "Swordfish");
    assert(rec.text_a == "Hello world");
    assert(rec.text_b == "A big pile of bones.");
    assert(rec.flag_4b == 1);
    assert(rec.arg_4c == 0x1234);
    assert(rec.arg_4e == -4);
    assert(rec.index_c9 == 7);
    assert(rec.has_index());
    assert(rec.arg_da == 321);
    assert(rec.type == SPEC_TYPE_ELEMENTAL);
    assert(rec.counter == 9);
    assert(rec.arg_e6 == 111);
    assert(rec.arg_e8 == 222);

    // A record with the 0xff "no index" sentinel.
    img[1 + 0xc9] = 0xff;
    assert(parse_spec(img, t));
    assert(t.records[0].index_c9 == 0xff);
    assert(!t.records[0].has_index());

    // Truncated buffers must be rejected, not read out of bounds.
    SpecTable bad;
    std::vector<uint8_t> trunc(1 + kSpecRecordSize - 1, 0);
    trunc[0] = 1;
    assert(!parse_spec(trunc, bad));
    assert(!bad.ok && bad.records.empty());

    std::vector<uint8_t> empty;
    assert(!parse_spec(empty, bad));   // no count byte at all

    // A count byte of 0 is valid and yields no records.
    std::vector<uint8_t> none(1, 0);
    assert(parse_spec(none, bad));
    assert(bad.ok && bad.records.empty());

    // Dispatch-type names (oracle-derived): the handler set the disassembly
    // keys off must all have stable labels, and unknown values must not crash.
    assert(std::string(spec_type_name(0)) == "text");
    assert(std::string(spec_type_name(1)) == "recruit");
    assert(std::string(spec_type_name(7)) == "door");
    assert(std::string(spec_type_name(9)) == "sign");
    assert(std::string(spec_type_name(0x0c)) == "button");
    assert(std::string(spec_type_name(0x0e)) == "challenge");
    assert(std::string(spec_type_name(0x11)) == "puzzle");
    assert(std::string(spec_type_name(0x19)) == "elemental");
    assert(std::string(spec_type_name(9999)) == "unknown");

    // SNSC -> character seed mapping (analysis/lof.asm 1DA8E..1DCBB): a synthetic
    // class record with distinct bytes at the mapped offsets must decode to the
    // documented character-struct fields, including the 100-n fold on 0x1d/0x1e.
    SnsRecord sns;
    sns.singular = "Tester";
    sns.plural = "Testers";
    sns.stats[kSnsIndex2a - 38] = 1;
    sns.stats[kSnsBody2d - 38] = 10;
    sns.stats[kSnsBody2e - 38] = 65;
    sns.stats[kSnsSpeed36 - 38] = 4;
    sns.stats[kSnsField3a - 38] = 18;
    sns.stats[kSnsClass4c - 38] = 2;
    // Four (value, level) skill pairs, distinct so the stride-2 mapping is checked.
    for (int n = 0; n < 4; ++n) {
        sns.stats[kSnsSkill3b + 2 * n - 38] = (uint8_t)(10 + n);
        sns.stats[kSnsSkill3c + 2 * n - 38] = (uint8_t)(1 + n);
    }
    CharSeed s = sns_char_seed(sns);
    assert(s.c18 == 2);
    assert(s.c1c == 65);
    assert(s.c1d == 90 && s.c1e == 90);   // 100 - 10
    assert(s.c56 == 4);
    assert(s.c14 == 18);                  // rec[0x3a] -> char +0x14 word
    assert(s.c1b == 0x0c && s.c64 == 0x1324 && s.c4e == 100);  // constants
    assert(s.c7a_index == 1);
    for (int n = 0; n < 4; ++n) {
        assert(s.c142[n] == (uint8_t)(10 + n));
        assert(s.c143[n] == (uint8_t)(1 + n));
    }

    // decode_char(): the 410-byte struct projection.  Build one with distinct
    // values at every mapped offset and confirm each lands in the right field.
    // The offsets are grounded in analysis/lof.asm: the sheet builder (0x2676E)
    // prints +0x45/+0x44/+0x46/+0x47/+0x48 as Str/Con/Dex/Int/Wis, the level-up
    // routine (0x9144) increments +0x17 ("enters the %ld rank"), the init
    // routine (1BA40) writes +0x1d from the Dexterity at +0x46, and the SNSC
    // seed writes +0x18/+0x1c/+0x1e/+0x56.
    std::vector<uint8_t> chr(410, 0);
    chr[kCharPresent] = 1;
    putstr(chr, kCharName, "Tester", 14);
    put16(chr, kCharFlags10, (uint16_t)(int16_t)-1);
    put16(chr, kCharCounter12, 7);
    chr[kCharLevel17] = 3;
    chr[kCharClass18] = 1;
    chr[kCharBase1c] = 65;
    chr[kCharStat1d] = 15;
    chr[kCharStat1e] = 90;
    put16(chr, kCharHpMax20, 40);
    put16(chr, kCharHpCur22, 10);
    // 32-bit experience: low word +0x6c, high word +0x6e.
    put16(chr, kCharExp6c, 0x1234);
    put16(chr, kCharExp6c + 2, 0x0001);
    chr[kCharCon44] = 14;
    chr[kCharStr45] = 19;
    chr[kCharDex46] = 16;
    chr[kCharInt47] = 12;
    chr[kCharWis48] = 15;
    chr[kCharSpeed56] = 2;
    CharSheet ch = decode_char(chr.data());
    assert(ch.present == 1 && ch.name == "Tester");
    assert(ch.flags10 == -1 && ch.counter12 == 7);
    assert(ch.level17 == 3);
    assert(ch.class18 == 1 && ch.base1c == 65 && ch.stat1d == 15 &&
           ch.stat1e == 90);
    assert(ch.hp_max == 40 && ch.hp_cur == 10 && ch.hp_percent() == 25);
    assert(ch.exp == 0x00011234u);   // low +0x6c, high +0x6e
    assert(ch.con44 == 14 && ch.str45 == 19 && ch.dex46 == 16 &&
           ch.int47 == 12 && ch.wis48 == 15);
    assert(ch.speed56 == 2);
    // Party-status fields (builder at image offset 0x2D436): body state +0x24,
    // the attribute modifiers +0x5b/+0x5c/+0x5e/+0x5f, the hp-mod gate +0x6a
    // and the status flag +0x0f.
    chr[kCharBody24] = 2;
    chr[kCharFlg5b] = 3;
    chr[kCharFlg5c] = 4;
    chr[kCharFlg5e] = 5;
    chr[kCharFlg5f] = 6;
    chr[kCharFlag6a] = 1;
    chr[kCharFlg0f] = 0;
    ch = decode_char(chr.data());
    assert(ch.body24 == 2);
    assert(ch.mod5b == 3 && ch.mod5c == 4 && ch.mod5e == 5 && ch.mod5f == 6);
    assert(ch.flag6a == 1 && ch.flag0f == 0);
    // Display row: hp_pct = 100*10/40 = 25; hp_mod = (10>>3) + 50 = 51;
    // attr_a = 100 - (3 + 90) = 7, then -10 (flag0f == 0) = 253 (byte wrap);
    // attr_b = 4 + 65 = 69; attr_c = 6 + 3 = 9.
    assert(ch.hp_pct() == 25 && ch.hp_mod() == 51);
    assert(ch.attr_a() == (uint8_t)(7 - 10) && ch.attr_b() == 69 &&
           ch.attr_c() == 9);
    // With flag0f non-zero the -10 is skipped: attr_a == 7.
    chr[kCharFlg0f] = 1;
    ch = decode_char(chr.data());
    assert(ch.attr_a() == 7);
    // +0x1d is derived from Dexterity: 5*16 - 65 == 15, matching stat1d above.
    assert(ch.stat1d == char_stat1d_from_dex(ch.dex46));
    // Magic points: +0x68 is the MAXIMUM, +0x69 the CURRENT; see kCharMagMax68.
    chr[kCharMagMax68] = 7;
    chr[kCharMagCur69] = 9;
    ch = decode_char(chr.data());
    assert(ch.mag_max68 == 7 && ch.mag_cur69 == 9);
    // Inventory array: 48 four-byte slots at +0x82
    // (item/equipped/charges/condition).
    chr[kCharInv82 + 0] = 13; chr[kCharInv82 + 1] = 1;
    chr[kCharInv82 + 2] = 0;  chr[kCharInv82 + 3] = 100;
    chr[kCharInv82 + 4 * 3] = 34; chr[kCharInv82 + 4 * 3 + 3] = 92;
    chr[kCharLoad25] = 10;
    ch = decode_char(chr.data());
    assert(ch.load25 == 10);
    assert(ch.inv[0].item == 13 && ch.inv[0].equipped == 1 &&
           ch.inv[0].charges == 0 && ch.inv[0].condition == 100);
    assert(ch.inv[0].is_equipped());
    assert(ch.inv[3].item == 34 && ch.inv[3].condition == 92 &&
           !ch.inv[3].is_equipped());
    assert(ch.inv[1].item == 0 && ch.inv[47].item == 0);
    // Carried-weight pair +0x64/+0x66 (see kCharWeight64): the max is seeded
    // from Strength, the current is the gold base plus the item-weight sum.
    // The helper sums item +0x14 over the slots (slot 0 = item #13 "Short
    // sword" -> 50, slot 3 = item #34 "Small shield" -> 50).
    put16(chr, kCharWeight64, 5300);
    put16(chr, kCharWeight66, 100);
    ch = decode_char(chr.data());
    assert(ch.weight_max == 5300 && ch.weight_cur == 100);
    assert(carried_item_weight(ch) == 100);
    // The carried total's base term is 10*rations(+0x70) + gold low word(+0x72).
    put16(chr, kCharGold72, 43);
    put16(chr, kCharGold72 + 2, 0);
    chr[kCharRations70] = 0;
    ch = decode_char(chr.data());
    assert(ch.gold == 43 && ch.rations70 == 0);
    assert(weight_base(ch) == 43);
    // Each ration weighs 10 units.
    chr[kCharRations70] = 2;
    ch = decode_char(chr.data());
    assert(weight_base(ch) == 20 + 43);
    // Gold is 32-bit: the high word (+0x74) extends the low word (+0x72).
    put16(chr, kCharGold72, 0x1234);
    put16(chr, kCharGold72 + 2, 0x9abc);
    ch = decode_char(chr.data());
    assert(ch.gold == 0x9abc1234u);
    // An empty slot and an out-of-range index contribute nothing.
    chr[kCharInv82 + 0] = 0;
    chr[kCharInv82 + 4 * 3] = 200;  // > kItemCount
    ch = decode_char(chr.data());
    assert(carried_item_weight(ch) == 0);

    printf("char_test: synthetic SPEC ok\n");
}

// Verify the real data, when present.  Verifies record counts and a known
// string from SPEC0 and a known roster name.
static int real_data() {
    const char* dir = "game";
    std::string p0 = std::string(dir) + "/SYST/SPEC0";
    FILE* f = fopen(p0.c_str(), "rb");
    if (!f) {
        printf("char_test: game data absent, skipping real-data checks\n");
        return 0;
    }
    fclose(f);

    SpecTable t = load_spec(p0);
    assert(t.ok);
    assert(t.declared_count == 24);
    assert(t.records.size() == 24);
    // SPEC0[0] is the Woodkeeper recruit (verified against the game file and
    // the oracle's own event dispatcher, which prints text_b at +0x50).
    assert(t.records[0].text_a == "He shakes his head.");
    assert(t.records[0].text_b.rfind("A Woodkeeper plants himself", 0) == 0);
    assert(t.records[0].type == SPEC_TYPE_RECRUIT);
    // +0xeb is a rarely-set SNSC class index (0xff = none); SPEC0[8] sets it to
    // 2 (Ihl Kazar) and the engine reads SNSC stats[0x0a] for that class.
    assert(t.records[8].class_eb == 2 && t.records[8].has_class());
    assert(t.records[0].class_eb == 0xff && !t.records[0].has_class());
    // +0x00 is a keyword/password (region 0x00..0x0e); the four elemental
    // guardians answer "Fire"/"Daughter"/"Echo"/"Eyes", the recruit slots "Y".
    assert(t.records[1].keyword == "Y" && t.records[8].keyword == "Y");
    assert(t.records[15].keyword == "Fire");
    assert(t.records[16].keyword == "Daughter");
    assert(t.records[17].keyword == "Echo");
    assert(t.records[18].keyword == "Eyes");
    assert(t.records[0].keyword.empty());

    // SPEC0[15..18] are the four elemental guardians (type 25); the engine's
    // 0x19 handler reads index_c9 (+0xc9) to pick which one.  The observed
    // indices 6,7,8,9 correspond to Water, Earth, Air, Fire in text order.
    assert(t.records[15].type == SPEC_TYPE_ELEMENTAL);
    assert(t.records[15].index_c9 == 6);
    assert(t.records[15].text_b.rfind("A Water Elemental appears", 0) == 0);
    assert(t.records[16].index_c9 == 7);
    assert(t.records[17].index_c9 == 8);
    assert(t.records[18].type == SPEC_TYPE_ELEMENTAL);
    assert(t.records[18].index_c9 == 9);
    assert(t.records[18].text_b.rfind("A Fire Elemental appears", 0) == 0);

    // Every record's type lies in the observed set 0..25 (no gaps above 22
    // except 23; 23 never appears in this release).
    for (const auto& r : t.records)
        assert(r.type <= 25 && r.type != (SpecType)23);

    // 665 records across the eight scenario files (stable for this release).
    size_t total = 0, unset_4e = 0;
    for (int n = 0; n <= 7; n++) {
        char p[64];
        snprintf(p, sizeof p, "%s/SYST/SPEC%d", dir, n);
        SpecTable tt = load_spec(p);
        assert(tt.ok);
        total += tt.records.size();
        for (const auto& r : tt.records)
            if (r.arg_4e < 0) unset_4e++;  // -1 == "unset" (engine handler
                                           // gates the text window on it)
    }
    assert(total == 665);
    // arg_4e (offset 0x4e, read signed by the event dispatcher) is -1 in all
    // but six records in this release.
    assert(unset_4e == 659);

    // The four words the effect handlers read (record 0xda..0xe0; the
    // dispatcher copies them into a local array at 0x1F520..0x1F552 before
    // jumping through the type table).  The copy is *filtered*: 0x1F53C keeps
    // only 1 <= value < 0xba (186) and the local stays 0 otherwise.  Across the
    // release exactly one word trips that filter -- SPEC2 record 15, args[0] =
    // 47760, a type-0 text record that never dispatches -- so the filter is
    // live behaviour, not a defensive no-op.  `args[0]` must equal `arg_da`.
    size_t with_args = 0, out_of_range = 0;
    for (int n = 0; n <= 7; n++) {
        char p[64];
        snprintf(p, sizeof p, "%s/SYST/SPEC%d", dir, n);
        SpecTable tt = load_spec(p);
        assert(tt.ok);
        for (size_t ri = 0; ri < tt.records.size(); ri++) {
            const auto& r = tt.records[ri];
            assert(r.args[0] == r.arg_da);
            bool any = false;
            for (uint16_t a : r.args) {
                if (!a) continue;
                any = true;
                if (a >= 186) {
                    out_of_range++;
                    assert(n == 2 && ri == 15 && r.type == SPEC_TYPE_TEXT);
                }
            }
            if (any) with_args++;
        }
    }
    assert(with_args == 263);
    assert(out_of_range == 1);

    // The type word selects the effect: values 7..23 index the 17-entry jump
    // table at image 0x21B9A; 0..6 take the "plain text" path at 0x1F5C4 and
    // are by far the commonest (type 0 is 146 of SPEC4's 151 records).
    SpecTable t4 = load_spec(std::string(dir) + "/SYST/SPEC4");
    assert(t4.ok && t4.records.size() == 151);
    size_t text4 = 0;
    for (const auto& r : t4.records)
        if (r.type == SPEC_TYPE_TEXT) text4++;
    assert(text4 == 146);

    // SPEC6 has 182 records; SPEC7 has 41 (the counts are stable per file).
    SpecTable t6 = load_spec(std::string(dir) + "/SYST/SPEC6");
    assert(t6.ok && t6.records.size() == 182);
    SpecTable t7 = load_spec(std::string(dir) + "/SYST/SPEC7");
    assert(t7.ok && t7.records.size() == 41);

    auto roster = load_rost(std::string(dir) + "/ROST/ROST");
    assert(roster.size() == 11);
    assert(roster[0].name == "Connar");
    assert(roster[10].name == "Siegurd");
    assert(roster[0].present == 1);
    // The 4-byte trailing value the loader reads separately (410..413).
    assert(roster[0].tail == 0x68a);
    assert(roster[10].tail == 0x592);
    for (size_t i = 0; i < roster.size(); i++)
        assert(roster[i].present == 1);  // all 11 slots hold a character
    // Every shipped record carries a valid integrity trailer (BLK-B005).
    for (size_t i = 0; i < roster.size(); i++)
        assert(roster[i].intact);
    // The two owner-supplied saves (secured as fixtures) are also intact — the
    // engine rewrites the trailer on every save, so both verify clean.
    {
        auto r1 = load_rost("ref/rost/ROST1.cheat");
        assert(r1.size() == 6);
        for (size_t i = 0; i < r1.size(); i++) assert(r1[i].intact);
        auto r2 = load_rost("ref/rost/ROST2.banked");
        assert(r2.size() == 6);
        for (size_t i = 0; i < r2.size(); i++) assert(r2[i].intact);
    }

    // Carried-weight pair (see kCharWeight64): the saved total (+0x66) is the
    // sum of the inventory items' weights (item +0x14) plus the per-character
    // base 10*rations(+0x70) + gold(+0x72); the max (+0x64) is the
    // Strength-derived value (Connar Str 19 -> 5300).  Verified for Connar
    // against ROST.
    CharSheet connar = decode_char(roster[0].raw.data());
    assert(connar.name == "Connar");
    assert(connar.weight_max == 5300);
    assert(connar.weight_cur == 289);
    assert(connar.rations70 == 1 && connar.gold == 29);
    assert(weight_base(connar) == 39);  // 10*1 + 29
    assert(carried_item_weight(connar) + weight_base(connar) == connar.weight_cur);
    // Every shipped record whose carried total is *fresh* reconstructs exactly;
    // Gorth's stored +0x66 is a stale snapshot the engine has not recomputed
    // (same class of staleness as the +0x1e AC snapshot), so it is skipped.
    for (const auto& rr : roster) {
        CharSheet c = decode_char(rr.raw.data());
        if (c.name == "Gorth") continue;
        assert(carried_item_weight(c) + weight_base(c) == c.weight_cur);
    }
    // An empty-inventory character carries only the base (Siegurd: 23).
    CharSheet siegurd = decode_char(roster[10].raw.data());
    assert(siegurd.name == "Siegurd" && carried_item_weight(siegurd) == 0);
    assert(siegurd.weight_cur == 23 && siegurd.weight_max == 4900);

    // Total defence (see defense_from_items): the engine's armour routine
    // (image 0x210E8) recomputes +0x1e from the Dexterity stat plus every
    // EQUIPPED item's AC (item f3 scaled by condition) whenever the slot flag
    // word +0x10 == -1, so the helper must reproduce the stored +0x1e exactly
    // for those members.  Siegurd (+0x10 == 0) is a stale snapshot the engine
    // leaves alone, so it is skipped.
    for (const auto& rr : roster) {
        if (rr.raw[0x10] != 0xff || rr.raw[0x11] != 0xff) continue;
        CharSheet cs = decode_char(rr.raw.data());
        assert(defense_from_items(cs) == cs.stat1e);
    }
    // Grounded anchors: Gorth's worn armour gives 50, Merlin's 20, while the
    // lightly-equipped Connar stays at his Dexterity stat 10.
    assert(defense_from_items(decode_char(roster[4].raw.data())) == 50);
    assert(defense_from_items(decode_char(roster[7].raw.data())) == 20);
    assert(defense_from_items(connar) == 10);

    // Weapon hand slots (image 0x1398B..0x13A5D): the scan takes the first
    // class-1 (melee) item, then the next class-1 item as the second hand, and
    // falls back to class 5 (staff) when there is no melee weapon at all.
    {
        int melee1 = -1, melee2 = -1, staff = -1;
        for (size_t i = 1; i <= items().size(); ++i) {
            const ItemRecord* it = item_by_index((int)i);
            if (!it) continue;
            if (it->item_class == 1) {
                if (melee1 < 0) melee1 = (int)i;
                else if (melee2 < 0) melee2 = (int)i;
            } else if (it->item_class == 5 && staff < 0) {
                staff = (int)i;
            }
        }
        assert(melee1 > 0 && melee2 > 0 && staff > 0);

        CharSheet w = siegurd;               // empty inventory
        assert(!weapon_slots(w).has_weapon());

        w.inv[0].item = (uint8_t)melee1;     // one melee weapon
        WeaponSlots ws = weapon_slots(w);
        assert(ws.slot[0] == 0 && ws.slot[1] == -1);
        assert(ws.damage[0] == item_by_index(melee1)->damage);

        w.inv[2].item = (uint8_t)melee2;     // both hands
        ws = weapon_slots(w);
        assert(ws.slot[0] == 0 && ws.slot[1] == 2);
        assert(ws.damage[1] == item_by_index(melee2)->damage);

        CharSheet s2 = siegurd;              // staff fallback, no second hand
        s2.inv[1].item = (uint8_t)staff;
        ws = weapon_slots(s2);
        assert(ws.slot[0] == 1 && ws.slot[1] == -1);
        assert(ws.damage[0] == item_by_index(staff)->damage);
    }

    // Defender rows (builder 0x27A1E): the row is copied field by field from
    // the monster's combat record, i.e. the 78-byte SYST/NSC00 record.
    {
        auto recs = load_nsc(std::string(dir) + "/SYST/NSC00");
        assert(recs.size() > 12);
        const SnsRecord& merc = recs[12];           // "Mercenary"
        assert(merc.singular == "Mercenary");
        assert(merc.stats[6] == 2);                 // +0x2c, the XP index
        PartyRow d = defender_row(merc, 0, 8, 8);
        assert(d.body24 == 1);                      // +0x05 = group + 1
        assert(d.attr_a == merc.stats[7]);          // +0x07 = record +0x2d = 20
        assert(d.attr_a == 20);
        assert(d.attr_b == merc.stats[8]);          // +0x08 = record +0x2e = 100
        assert(d.attr_b == 100);
        assert(d.attr_c == merc.stats[10]);         // +0x09 = record +0x30
        assert(d.hp_cur == 8);
        assert(d.hp_pct == 50);                     // 100*8 / (8*2)
        // +0x06 is the rebuild's `0 - 10*(4 - rec[+0x29])`, not the 0/0x32 the
        // setup builder writes into a different row: the live round capture
        // reads 0xEC for the Mercenary (rec[+0x29] == 2 -> 4-2 = 2 -> 20).
        assert(merc.stats[0x29 - 0x26] == 2);
        assert(d.hp_mod == 0xEC);
        PartyRow g2 = defender_row(merc, 1, 16, 16);
        assert(g2.body24 == 2 && g2.hp_pct == 100);
    }

    // Type-7 door destination (0x20AD7..0x20B13): +0xe4/+0xe6/+0xe8 become
    // (location, map, cell) and the pending flag is raised.
    {
        SpecRecord r;
        r.type = SPEC_TYPE_DOOR;
        r.counter = 1;      // +0xe4
        r.arg_e6 = 1;       // +0xe6
        r.arg_e8 = 572;     // +0xe8 = row 15, col 32
        DoorTarget t = door_target(r);
        assert(t.location == 1 && t.map == 1 && t.cell == 572 && t.pending);
        r.arg_e6 = 0xFFFF;  // sign-extended into the engine's dword
        assert(door_target(r).map == -1);
    }

    // Type-16 latch (0x1FA8F / 0x1F639): visit -> set, next visit -> "arise",
    // and other types never touch it.
    {
        CoffinLatch c;
        assert(!c.visit(16) && c.armed);      // first visit sets the latch
        assert(c.visit(16) && !c.armed);      // second visit clears it
        assert(!c.visit(16) && c.armed);      // and it re-arms
        assert(!c.visit(7) && c.armed);       // other types leave it alone
    }

    // Profession (+0x1b): an index into kProfessionNames; the display routine
    // (image 0x2FB4A) rejects values > 0x0b, and the init routine seeds 0x0c
    // ("no profession"), so 12 must map to an empty name.  Verified against the
    // GAME1 party: Cassandra 10 -> Healer, Merlin 7 -> Magician, Connar 0.
    assert(connar.prof1b == 0 && connar.profession() == "Warrior");
    CharSheet cass = decode_char(roster[6].raw.data());
    assert(cass.name == "Cassandra" && cass.prof1b == 10 &&
           cass.profession() == "Healer");
    CharSheet merlin_rost = decode_char(roster[7].raw.data());
    assert(merlin_rost.name == "Merlin" && merlin_rost.prof1b == 7 &&
           merlin_rost.profession() == "Magician");
    assert(siegurd.prof1b == 12 && siegurd.profession().empty());

    ShopData shop = load_shop(std::string(dir) + "/ROST/SHOP");
    assert(shop.ok);
    // Per-item stock, parallel to the item table order.  The shipped shop
    // carries items 1..44 only: 0 = not carried, 0xFF = unlimited (e.g. Short
    // sword, Plate mail, Short arrows), 1..254 = finite stock (Club 246, Hand
    // axe 252, Full plate 248).  Items 45+ are all 0.
    assert(shop.stock[0] == 246 && shop.stock[1] == 254 && shop.stock[12] == 0xff);
    assert(shop.stock[32] == 248 && shop.stock[44] == 0);
    assert(shop.carries(1) && shop.carries(44) && !shop.carries(45));
    assert(shop.unlimited(13) && !shop.unlimited(1));  // Short sword vs Club
    assert(shop.trailer == 0x1606);

    // Saved games ("gamestandings"): header 0x00 'F' 'O' 'L' + 410-byte
    // character records.  The engine opens GAMES\GAME%d (string in LOF.EXE).
    SaveGame sv = load_save(std::string(dir) + "/GAMES/GAME1");
    assert(sv.ok);
    assert(sv.header[0] == 0x00 && sv.header[1] == 'F' &&
           sv.header[2] == 'O' && sv.header[3] == 'L');
    // Six slots, not 32.  4 + 6*410 == 0x9a0, which is exactly where the world
    // state starts, so a 7th "record" would be the party cell.  The old
    // 32-slot walk made the rations total 38 where the oracle prints 19.
    assert(sv.chars.size() == kSaveCharCount);
    assert(sv.chars[0].present == 1 && sv.chars[0].name == "Decker");
    assert(sv.chars[1].name == "Siegurd");
    assert(sv.chars[5].name == "Assanla");
    // World state and the per-cell array are preserved verbatim.
    assert(sv.world.size() == kSaveChecksum - kSaveCharsEnd);
    assert(sv.map.size() == kSaveMapCells);
    assert(sv.world[0] == (uint8_t)(sv.party_pos & 0xff));   // +0x9a0

    // Rations: the oracle's play screen prints 19 for this save.  Summing over
    // all parsed records gave 38 because the world-state byte at 0x9a0 is 125
    // (truthy) and sits where a 7th record would begin.
    long rations = 0;
    for (size_t i = 0; i < sv.chars.size(); i++)
        if (sv.chars[i].present) rations += sv.chars[i].raw[kCharRations70];
    assert(rations == 19);

    // The save is sealed with the same fold as the ROST trailer, over the first
    // 0x2e3a bytes.  Round-tripping must reproduce the file byte-for-byte.
    assert(save_checksum_ok(slurp(std::string(dir) + "/GAMES/GAME1")));
    {
        std::vector<uint8_t> in = slurp(std::string(dir) + "/GAMES/GAME1");
        std::vector<uint8_t> out = build_save(sv);
        assert(out.size() == kSaveSize);
        assert(out == in);
        assert(save_checksum_ok(out));
    }

    // The seal is a weak fold, and the test must assert what it ACTUALLY does,
    // not what one would wish it did.  Because NUL is substituted with 1 before
    // folding, 0 <-> 1 changes are completely invisible: measured on this save,
    // all 11225 zero bytes and all 326 one-bytes can be flipped without the seal
    // noticing.  Any other single-byte change is caught.  So the writer's seal
    // protects against corruption/editing of *meaningful* bytes (stats, names,
    // position) but not against setting a zero flag.
    {
        std::vector<uint8_t> in = slurp(std::string(dir) + "/GAMES/GAME1");
        // The blind spot, asserted explicitly so nobody "fixes" the fold later.
        {
            std::vector<uint8_t> blind = in;
            size_t z = 0;
            while (z < kSaveChecksum && blind[z] != 0) z++;
            assert(z < kSaveChecksum);
            blind[z] = 1;
            assert(save_checksum_ok(blind));   // NOT detected - by design
        }
        // Meaningful-byte changes are detected: the party cell and facing are
        // what the port edits, and they must break the seal if edited by hand.
        for (size_t off : {kSavePartyPos, kSavePartyPos + 1, kSaveFacing}) {
            std::vector<uint8_t> bad = in;
            bad[off] ^= 0x40;   // a bit that is not the 0<->1 blind spot
            if (bad[off] == in[off]) continue;
            if (in[off] == 0 && bad[off] == 1) continue;
            assert(!save_checksum_ok(bad));
        }
        // A changed world byte must survive a rebuild with the seal restored.
        SaveGame g2 = sv;
        save_set_party(g2, 455, 3);
        std::vector<uint8_t> moved = build_save(g2);
        assert(save_checksum_ok(moved));
        assert(moved[kSavePartyPos] == 455 % 256);
        assert(moved[kSaveFacing] == 3);
        // Everything except the two edited fields and the seal is untouched.
        for (size_t i = 0; i < moved.size(); i++) {
            if (i >= kSavePartyPos && i < kSavePartyPos + 2) continue;
            if (i == kSaveFacing) continue;
            if (i >= kSaveChecksum && i < kSaveChecksum + 4) continue;
            assert(moved[i] == in[i]);
        }
        // ...and a real write-then-read through a file gives the new position
        // back.  (Assigning g2 to h would prove nothing.)
        const std::string tmp = "/tmp/lof_save_roundtrip.sav";
        assert(write_save_file(tmp, moved));
        SaveGame h = load_save(tmp);
        assert(h.ok);
        assert(h.sealed);
        assert(h.party_pos == 455 && h.facing == 3);
        assert(h.chars.size() == kSaveCharCount);
        assert(h.chars[0].name == "Decker");
        // The writer refuses to emit an unsealed image.
        std::vector<uint8_t> bad = moved;
        bad[kSavePartyPos] ^= 0x40;   // a covered byte the fold does notice
        assert(!save_checksum_ok(bad));
        assert(!write_save_file(tmp + ".bad", bad));
        std::remove((tmp + ".bad").c_str());
        std::remove(tmp.c_str());
    }

    // A tampered save must be reported, not silently accepted.  Built from
    // slot 5's own bytes so the check does not depend on which fixture the
    // working tree happens to hold there.
    {
        std::string p5 = std::string(dir) + "/GAMES/GAME5";
        std::vector<uint8_t> b5 = slurp(p5);
        if (!b5.empty()) {
            std::vector<uint8_t> t = b5;
            t[kSavePartyPos] ^= 0x40;
            std::string tmp = std::string(dir) + "/GAMES/GAME5.tamper";
            FILE* f = fopen(tmp.c_str(), "wb");
            assert(f);
            assert(fwrite(t.data(), 1, t.size(), f) == t.size());
            fclose(f);
            SaveGame g5 = load_save(tmp);
            assert(g5.ok);
            assert(!g5.sealed);          // flagged as tampered
            assert(!save_checksum_ok(t));
            std::vector<uint8_t> fixed = build_save(g5);
            assert(save_checksum_ok(fixed));   // writing re-seals it
            std::remove(tmp.c_str());
        }
    }

    // Character-struct offsets the engine's init/erase routines use directly
    // (analysis/lof.asm 1B9C2..1BA7E).  Live slots carry word10 == -1.
    assert((int16_t)(sv.chars[0].raw[kCharFlags10] |
                     (sv.chars[0].raw[kCharFlags10 + 1] << 8)) == -1);
    assert(sv.chars[0].raw[kCharStat1d] == 0x0a);
    // Decker: level/rank 1, Dexterity 14 (the stat +0x1d derives from).
    assert(sv.chars[0].raw[kCharLevel17] == 0x01);
    assert(sv.chars[0].raw[kCharDex46] == 0x0e);

    // The play-screen panel's profession line comes from byte 0x1b, indexing
    // profession_names() (LOF.EXE table at 0x41e98).  GAME1's Decker is a
    // Paladin (9) and Handy a Smith (3); Siegurd carries 12, one past the
    // 12-entry table, so the panel prints two '?' glyphs there.
    assert(sv.chars[0].raw[kCharProf1b] == sv.chars[0].profession);
    assert(sv.chars[0].profession == 9 && profession_names()[9] == "Paladin");
    assert(sv.chars[2].profession == 3 && profession_names()[3] == "Smith");
    assert(sv.chars[1].profession == 12 && sv.chars[1].profession >= kProfessionCount);

    // The panel's dark-gray stat number is record byte 0x1e printed with "%d"
    // (disassembly 2EEC2: mov al, byte [bx+di+0x1e]); the oracle shows
    // 50/90/50/20/40/65 for Decker..Assanla.
    assert(sv.chars[0].panel_stat == 50 && sv.chars[0].raw[0x1e] == 50);
    assert(sv.chars[1].panel_stat == 90);
    assert(sv.chars[2].panel_stat == 50);
    assert(sv.chars[3].panel_stat == 20);
    assert(sv.chars[4].panel_stat == 40);
    assert(sv.chars[5].panel_stat == 65);

    // The party's location is two digit bytes: ones at save offset 0x9a2 and
    // tens at 0x9a4 (verified by patching each and watching the emulator open
    // the matching map).  They name the dungeon map (DNGS/DNG<tt><oo>) and the
    // view-tile directory (EGA/D<ones>).  GAME1 starts in the Temple:
    // location 5 -> DNGS/DNG05, view tiles in EGA/D5.  GAME2 is the wilderness:
    // location 10 -> DNGS/DNG10, view tiles in EGA/D0.
    assert(sv.loc_ones == 5 && sv.loc_tens == 0);
    assert(save_location(sv) == 5);
    assert(dungeon_map_name(5) == "DNG05");
    assert(dungeon_view_dir(5) == "D5");
    SaveGame sv2 = load_save(std::string(dir) + "/GAMES/GAME2");
    assert(sv2.ok && sv2.loc_ones == 0 && sv2.loc_tens == 1);
    assert(save_location(sv2) == 10);
    assert(dungeon_map_name(10) == "DNG10");
    assert(dungeon_view_dir(10) == "D0");
    assert(dungeon_view_dir(11) == "D1");    // DNG11 -> ega/d1
    assert(dungeon_view_dir(8).empty());     // no EGA/D8
    assert(dungeon_map_name(100).empty());   // out of range

    // Time-of-day and morale are stored in the save: the dword at 0x9b6 is the
    // time index and the word at 0x9ba the morale index.  The loader copies
    // 0x9b6 -> global 0x3b0c and 0x9ba -> global 0x3b10 (image 0x1c952 /
    // 0x1c9xx region), and the status box indexes ds:0x0f04 / ds:0x0f24 with
    // them.  GAME2 stores 7 (Evening) and 0 (Good).
    assert(sv2.time_of_day == 7);
    assert(sv2.morale == 0);
    assert(time_of_day_names()[sv2.time_of_day] == "       Evening");
    assert(morale_names()[sv2.morale] == "Good");

    // The party's facing is a separate digit byte at save offset 0x9a6 (0=N,
    // 1=E, 2=S, 3=W), printed by the status box with facing_names().  GAME1
    // faces South and GAME2 North; the DOSBox play capture (slot 2) shows
    // "Facing North", matching.  The status-box title is the location's
    // scenario (ones digit indexes scenario_names()): 5 -> The Temple,
    // 10 -> Valley of Faerghail, both matching their oracles.
    assert(sv.facing == 2 && sv2.facing == 0);
    assert(facing_names()[sv2.facing] == "    Facing North");
    assert(facing_names()[sv.facing] == "    Facing South");
    assert(scenario_names()[save_location(sv) % 10] == "     The Temple");
    assert(scenario_names()[save_location(sv2) % 10] == " Valley of Faerghail");

    // The checks below that describe the *wilderness* party state (Handy
    // wounded at 9/11 HP, Decker's pack carrying a Short sword, the experience
    // totals) come from GAME2; GAME1 is the Temple start and carries a
    // different party state.  Decode the wilderness characters once.
    CharSheet wdecker = decode_char(sv2.chars[0].raw.data());
    CharSheet wsieg   = decode_char(sv2.chars[1].raw.data());
    CharSheet whandy  = decode_char(sv2.chars[2].raw.data());

    // Item table (transcribed from LOF.EXE; no data file carries it).
    const auto& it = items();
    assert(it.size() == kItemCount);
    assert(kItemCount == 185);
    assert(it[0].name == "Club" && it[0].item_class == 1);
    assert(it[12].name == "Short sword" && it[12].f0 == 1 &&
           it[12].price == 10 && it[12].weight == 50 && it[12].damage == 6);
    // Item price (+0x12): the equipment list prints it as `%4d$` (image 0xc474)
    // and the shop buy/sell routines read the same field; see ItemRecord::price.
    assert(it[0].name == "Club" && it[0].price == 5 && it[0].damage == 5);
    assert(it[13].name == "Broadsword" && it[13].price == 18 &&
           it[13].damage == 8);
    // Item weight (+0x14): the value the engine sums into a character's carried
    // total, and the equipment list shows it divided by 10 as pounds.
    // Grounded in the weight routine (image 0x21030) and the load check at
    // image 0x19B54 / 0x2965f; see ItemRecord::weight.
    assert(it[0].name == "Club" && it[0].weight == 100);
    assert(it[32].name == "Full plate" && it[32].weight == 650);
    // Item quantity/charges (+0x17, the high byte of f3): the item-add routine
    // copies it into the inventory slot's count byte (+0x84, image 0xbf5d),
    // and the armour routine reads only the LOW byte of f3 (image 0x2116b).
    assert(it[0].name == "Club" && it[0].charges == 0);
    assert(it[20].name == "Short arrows" && it[20].charges == 10);
    assert(it[35].name == "Tinderbox" && it[35].charges == 200);
    assert(it[63].name == "Striking staff" && it[63].charges == 23 &&
           (it[63].f3 & 0xff) == 0);
    // Weapon damage is the high byte of f4 (+0x18); armour has 0 there.
    assert(it[0x1a].name == "Leather armour" && it[0x1a].item_class == 2 &&
           it[0x1a].damage == 0);
    // Paired-item index f5 (+0x1a) is 1-based: Short bow (idx 19) <-> arrows (20).
    assert(it[19].name == "Short bow" && it[19].f5 == 21);
    assert(it[20].name == "Short arrows" && it[20].f5 == 20);
    assert(it[184].name == "The Staff");
    // The trailing byte is a use-effect index (0 for plain gear), not a slot.
    assert(it[0x21].name == "Small shield" && it[0x21].item_class == 3 &&
           it[0x21].effect == 0);
    assert(it[0x2e].name == "Healing potion" && it[0x2e].item_class == 9 &&
           it[0x2e].effect == 10);
    assert(it[0x48].name == "Lightbringer" && it[0x48].item_class == 1 &&
           it[0x48].effect == 33);
    // 1-based lookup: index 13 is "Short sword"; out-of-range is null.
    assert(item_by_index(13) && item_by_index(13)->name == "Short sword");
    assert(item_by_index(185) && item_by_index(185)->name == "The Staff");
    assert(item_by_index(0) == nullptr && item_by_index(186) == nullptr);
    // Every profession-eligibility mask fits the 12 professions.
    for (const auto& r : it) assert(r.f6 >= 0 && r.f6 <= 0xfff);
    // Class-name table is in SNSC order (14 entries).
    assert(kClassCount == 14 && std::string(kClassName[0]) == "Siegurd" &&
           std::string(kClassName[13]) == "Werewolf");
    // Full plate (idx 33) f6 = 0x027B: bits 0,1,3,4,5,6,9 (Warrior, Barbarian,
    // Smith, Scout, Priest, Druid, Paladin) -- tested against the profession
    // index (image 0xc553), so the Rogue (2) and Monk (11) may not.
    assert(item_usable_by_class(33, 0) && item_usable_by_class(33, 9));
    assert(!item_usable_by_class(33, 2));   // not the Rogue
    assert(!item_usable_by_class(33, 11));  // not the Monk
    assert(!item_usable_by_class(0, 0) && !item_usable_by_class(186, 0));
    assert(!item_usable_by_class(33, 12));  // out of range (only 12 professions)
    // Use-effect names + reverse lookup by effect value.
    assert(std::string(item_effect_name(0)) == "none");
    assert(std::string(item_effect_name(10)) == "healing");
    assert(std::string(item_effect_name(255)) == "none");
    auto heals = items_with_effect(10);
    assert(heals.size() == 1 && it[heals[0]].name == "Healing potion");
    assert(items_with_effect(10)[0] == 0x2e);
    assert(items_with_effect(200).empty());
    // The values the engine's own dispatch/messages ground (see notes-b.md).
    assert(std::string(item_effect_name(1)) == "enchant weapon");
    assert(std::string(item_effect_name(2)) == "enchant armour");
    assert(std::string(item_effect_name(3)) == "poison I");
    assert(std::string(item_effect_name(23)) == "poison II");
    assert(std::string(item_effect_name(30)) == "antidote I");
    assert(std::string(item_effect_name(31)) == "antidote II");

    // Item use (spell casting).  The engine has no separate item-use table:
    // the use routine takes the item's +0x18 byte as a 1-based *spell* index
    // and reads the spell record's first parameter byte, which is
    // `spells()[spell-1].data[0]` (see port/char.h).  Item indices here are the
    // 1-based `item_by_index` indices, so 37 = "Torch" (items()[36]).
    assert(item_use_index(1) == 0);        // Club casts nothing
    assert(item_use_index(37) == 2);       // Torch -> spell 2 ("Light")
    assert(item_use_index(47) == 80);      // Healing potion -> spell 80
    assert(item_use_index(0) == 0 && item_use_index(186) == 0);
    // The gate byte is the spell record's data[0].
    assert(item_use_flags(37) == 0x02);    // Torch -> "Light" data[0]
    assert(item_use_flags(47) == 0x04);    // Healing potion -> "Healing I"
    assert(item_use_flags(1) == 0);        // Club: no spell
    assert(item_use_flags(0) == 0 && item_use_flags(186) == 0);
    // "usable" = a potion (class 9) or the spell's data[0] has bits 0/1/2 set.
    assert(item_is_usable(37) && item_is_usable(47) && item_is_usable(58));
    assert(!item_is_usable(1));            // Club
    assert(!item_is_usable(70));           // Rod of fear: staff, data[0]==0x10
    assert(item_is_usable(57));            // Heroes' drink: potion -> usable
    assert(!item_is_usable(0) && !item_is_usable(186));
    assert(item_spell(47) && item_spell(47)->name == "Healing I");
    assert(item_spell(1) == nullptr);
    int usable_items = 0;
    for (int i = 1; i <= (int)kItemCount; i++)
        if (item_is_usable(i)) usable_items++;
    assert(usable_items == 24);            // see docs/notes-b.md

    // Spell table (141 x 36 bytes, also transcribed from LOF.EXE).
    const auto& sp = spells();
    assert(sp.size() == kSpellCount && kSpellCount == 141);
    assert(sp[0].name == "Burning hands");
    assert(sp[0].data[0] == 0x20 && sp[0].data[10] == 0x03 &&
           sp[0].data[13] == 0x00);
    assert(sp[130].name == "Drachenatem I");
    assert(spell_by_index(1) && spell_by_index(1)->name == "Burning hands");
    assert(spell_by_index(141) && spell_by_index(141)->name == "Drachenatem II");
    assert(spell_by_index(0) == nullptr && spell_by_index(142) == nullptr);
    // Spell effect code = data byte 8 (0x0f = healing family).
    assert(kSpellEffectByte == 8);
    assert(std::string(spell_effect_name(0x0f)) == "healing");
    assert(std::string(spell_effect_name(0x37)) == "map");
    assert(std::string(spell_effect_name(0xff)) == "special");
    auto heal = spells_with_effect(0x0f);
    assert(heal.size() == 7 && sp[heal[0]].name == "Healing I" &&
           sp[heal[6]].name == "Healing III");
    assert(spells_with_effect(0x01).empty());

    // Character-generation name tables.
    auto sexes = sex_names();
    auto races = race_names();
    auto profs = profession_names();
    auto aligns = alignment_names();
    auto skills = skill_names();
    auto langs = language_names();
    assert(sexes.size() == kSexCount && sexes[0] == "Female" && sexes[1] == "Male");
    assert(races.size() == kRaceCount && races[0] == "Human" &&
           races[5] == "Half-Orc");
    assert(profs.size() == kProfessionCount && profs[0] == "Warrior" &&
           profs[11] == "Monk");
    assert(aligns.size() == kAlignmentCount && aligns[0] == "Lawful" &&
           aligns[1] == "Chaotic");
    assert(skills.size() == kSkillCount && skills[0] == "Negotiating" &&
           skills[8] == "Lock picking");
    assert(langs.size() == kLanguageCount && langs[0] == "Common tongue" &&
           langs[7] == "Magic tongue");
    auto stat_short = status_short_names();
    auto stat_long = status_long_names();
    assert(stat_short.size() == kStatusCount && stat_short[0] == "Good" &&
           stat_short[3] == "Poisn" && stat_short[7] == "Dead");
    assert(stat_long.size() == kStatusCount && stat_long[3] == "Poisoned" &&
           stat_long[6] == "Stoned");
    auto gp = gender_profession_names();
    auto ra = race_adjective_names();
    auto al = alignment_lower_names();
    auto pp = profession_padded_names();
    auto ac = action_names();
    auto mo = morale_names();
    assert(gp.size() == kGenderProfessionCount && gp[0] == "female Warrior" &&
           gp[5] == "Priestess");
    assert(ra.size() == kRaceAdjectiveCount && ra[0] == "Human-" &&
           ra[5] == "Half-Orc-");
    assert(al.size() == kAlignmentLowerCount && al[0] == "lawful " &&
           al[1] == "chaotic ");
    assert(pp.size() == kProfessionDisplayCount && pp[0] == "Warrior" &&
           pp[12] == "??");
    assert(ac.size() == kActionCount && ac[0] == "Defends" &&
           ac[4] == "Cast Spell");
    assert(mo.size() == kMoraleCount && mo[0] == "Good" && mo[4] == "Bad");
    auto ca = combat_abbrev_names();
    auto sc = scenario_names();
    assert(ca.size() == kCombatAbbrevCount && ca[0] == "KIL" && ca[3] == "RET");
    assert(sc.size() == kScenarioCount && sc[0] == " Valley of Faerghail" &&
           sc[7] == "    The Mountain");
    auto fa = facing_names();
    auto td = time_of_day_names();
    assert(fa.size() == kFacingCount && fa[0] == "    Facing North" &&
           fa[3] == "    Facing West");
    assert(td.size() == kTimeOfDayCount && td[0] == "      Midnight" &&
           td[7] == "       Evening");

    // Monster rosters (SYST/NSC0n, same 78-byte layout as SNSC).  NSC00 holds
    // 25 scenario-0 monsters; the first is the Ape.
    auto m0 = monster_names(dir, 0);
    assert(m0.size() == 25 && m0[0] == "Ape");
    assert(monster_names(dir, kMonsterScenarioCount).empty());
    assert(monster_names(dir, -1).empty());
    // The encounter prints the record's *plural* name; scenario-0 record 12 is
    // Mercenary/Mercenaries, which the first combat met as "Mercenaries".
    auto r0 = monster_roster(dir, 0);
    assert(r0.size() == 25 && r0[12].singular == "Mercenary" &&
           r0[12].plural == "Mercenaries");
    assert(monster_roster(dir, kMonsterScenarioCount).empty());

    // Combat / encounter strings (LOF.EXE only; compiled in via char_names.inc).
    // The first wandering-monster encounter in the wilderness met four
    // Mercenaries drawn from NSC00, and the screen's text matches these
    // verbatim (ref/oracle/combat.png).
    auto ci = combat_intro_names();
    assert(ci.size() == kCombatIntroCount &&
           ci[0] == "You unknowingly meet" &&
           ci[1] == "Without warning you meet" &&
           ci[2] == "You are surprised by:" &&
           ci[3] == "You still see in front of you:");
    auto can = combat_action_names();
    assert(can.size() == kCombatActionCount &&
           can[0] == "(A)ttack" && can[1] == "(G)reet your opponents" &&
           can[2] == "(T)alk to them" && can[3] == "(W)ithdraw at once");
    auto cp = combat_prompt_names();
    assert(cp.size() == kCombatPromptCount && cp[0] == "What will you do ?");
    auto crh = combat_round_header();
    assert(crh.size() == kCombatRoundHeaderCount &&
           crh[0] == "The result of this round:" &&
           crh[1] == "Name       HP   W P B Attack");
    auto cwh = combat_withdraw_header();
    assert(cwh.size() == kCombatWithdrawHeaderCount &&
           cwh[0] == "The result of this round:" &&
           cwh[1] == "Name       Gld. Rt Exp. HP   ");
    // The per-character combat config menu (shown after choosing (A)ttack at
    // the encounter).  Its 5 actions are in `action_names()` order, so index i
    // is the value the engine stores in the character's action byte (+0x0f).
    // Grounded in the emulator: (D)efend set char0 +0x0f 1 -> 0.
    auto cca = combat_config_action_names();
    assert(cca.size() == kCombatConfigActionCount &&
           cca[0] == "(D)efend" && cca[1] == "(A)ttack" && cca[2] == "(S)neak" &&
           cca[3] == "(U)se object" && cca[4] == "(P)erform magic");
    auto an = action_names();
    assert(an.size() == kCombatConfigActionCount);
    assert(an[0] == "Defends" && an[1] == "Attacks" && an[2] == "Stalks" &&
           an[3] == "Use object" && an[4] == "Cast Spell");
    auto ccr = combat_config_rank_names();
    assert(ccr.size() == kCombatConfigRankCount &&
           ccr[0] == "(1)Enter Kill-Rank" &&
           ccr[1] == "(2)Enter Attack-Rank" &&
           ccr[2] == "(3)Enter Defence-Rank" &&
           ccr[3] == "(4)Enter Retreat-Rank");
    auto cco = combat_continue_names();
    assert(cco.size() == kCombatContinueCount && cco[0] == "(C)ontinue");
    auto cam = combat_aim_names();
    assert(cam.size() == kCombatAimCount && cam[0] == "Who has " &&
           cam[1] == " aimed at  (1-6) ?");
    // The count/rank line the encounter prints for an enemy group.
    assert(combat_group_line(3, "Ogres", 1) == "3 Ogres (Rnk 1)");
    assert(combat_group_line(4, "Mercenaries", 2) == "4 Mercenaries (Rnk 2)");

    // SNSC statistics block -> character-struct seed (analysis/lof.asm
    // 1DA8E..1DCBB).  Verified byte-for-byte against the shipped save: SNSC
    // class 0 is "Siegurd" and GAME1's Siegurd was built from it.
    auto snsc = load_snsc(std::string(dir) + "/SYST/SNSC");
    assert(snsc.size() == kClassCount);
    assert(snsc[0].singular == "Siegurd" && snsc[0].plural == "Siegurd");
    CharSeed seed = sns_char_seed(snsc[0]);
    // The record's own bytes the mapping reads (record offsets 0x2a..0x4c).
    const uint8_t* st = snsc[0].stats;
    assert(seed.c18 == st[kSnsClass4c - 38]);   // char +0x18
    assert(seed.c1c == st[kSnsBody2e - 38]);    // char +0x1c
    assert(seed.c1d == (uint8_t)(100 - st[kSnsBody2d - 38]));  // char +0x1d
    assert(seed.c1e == seed.c1d);               // char +0x1e mirrors +0x1d
    assert(seed.c56 == st[kSnsSpeed36 - 38]);   // char +0x56
    assert(seed.hp_seed == st[kSnsHp2c - 38]);  // seeds char +0x20/+0x22
    assert(seed.c14 == st[kSnsField3a - 38]);   // char +0x14
    assert(seed.c7a_index == st[kSnsIndex2a - 38]);
    // Seeded constants the routine writes verbatim.
    assert(seed.c00 == 1 && seed.c1b == 0x0c && seed.c64 == 0x1324 &&
           seed.c4e == 100);
    // And they equal the live character's fields (Siegurd == SNSC class 0).
    // Note: char +0x1d is written from the same 100-n value here, but the
    // Dexterity rule at 1BA40 then overrides it (Siegurd's Dexterity is 0, so
    // it keeps 0x0a; Decker's Dexterity is 0x0e, still below 16 -> 0x0a).
    const uint8_t* ch = sv.chars[1].raw.data();  // GAME1 slot 1 = Siegurd
    assert(ch[kCharClass18] == seed.c18);
    assert(ch[kCharBase1c] == seed.c1c);
    assert(ch[kCharStat1e] == seed.c1e);
    assert(ch[kCharSpeed56] == seed.c56);
    assert(ch[kCharStat1d] == 0x0a);   // overridden by the 1BA40 Dexterity rule
    assert(ch[kCharSeed7a + seed.c7a_index] == 2);
    assert(seed.c18 == 1 && seed.c1c == 65 && seed.c1d == 90 && seed.c56 == 4);
    // Monsters carry class 2 (e.g. the Dragon) and a distinct body value.
    CharSeed dseed = sns_char_seed(snsc[4]);
    assert(dseed.c18 == 2 && dseed.c1c == 45 && dseed.c56 == 4);

    // Skill pairs: the classes that carry skill data (2 = Ihl Kazar, 3 = Mask
    // Bearer) seed char +0x142/+0x143 with stride 2 straight from rec[0x3b..].
    CharSeed kseed = sns_char_seed(snsc[2]);
    const uint8_t* kst = snsc[2].stats;
    for (int n = 0; n < 4; ++n) {
        assert(kseed.c142[n] == kst[kSnsSkill3b + 2 * n - 38]);
        assert(kseed.c143[n] == kst[kSnsSkill3c + 2 * n - 38]);
    }
    assert(kseed.c142[0] == 28 && kseed.c143[0] == 2);   // Ihl Kazar

    // decode_char() projects the fields the engine reads directly.  The HP pair
    // (+0x20 max / +0x22 current) is proven by the sheet builder at 28054/28067
    // (100 * cur / max as a percentage); every live character satisfies
    // cur <= max.  Siegurd's max HP (96) is exactly the value 1BA40 writes.
    CharSheet cs = decode_char(sv.chars[1].raw.data());
    assert(cs.present == 1);
    assert(cs.name == "Siegurd");
    assert(cs.class18 == 1 && cs.base1c == 65 && cs.stat1e == 90);
    assert(cs.hp_max == 96 && cs.hp_cur == 96);
    assert(cs.hp_percent() == 100);
    assert(cs.mag_max68 == 0 && cs.mag_cur69 == 0);  // template: no magic
    assert(cs.inv[0].item == 0);                      // template: empty pack
    assert(cs.level17 == 0 && cs.speed56 == 4);   // Siegurd: rank 0
    // +0x1d is the Dexterity-derived stat (1BA40): <16 -> 10, else 5*dex-65.
    assert(cs.stat1d == char_stat1d_from_dex(cs.dex46));
    assert(char_stat1d_from_dex(0) == 10 && char_stat1d_from_dex(15) == 10);
    assert(char_stat1d_from_dex(16) == 15 && char_stat1d_from_dex(19) == 30);
    // The five primary attributes sit at +0x44..+0x48 (Con, Str, Dex, Int, Wis),
    // verified against the sheet builder (0x2676E) and the training routine
    // (0x95B0): Siegurd is the un-rolled template (all zero); Decker is a real
    // character (Con 14, Str 19, Dex 14, Int 12, Wis 15).
    assert(cs.con44 == 0 && cs.str45 == 0 && cs.dex46 == 0 &&
           cs.int47 == 0 && cs.wis48 == 0);
    CharSheet dkr = decode_char(sv.chars[0].raw.data());
    assert(dkr.con44 == 14 && dkr.str45 == 19 && dkr.dex46 == 14 &&
           dkr.int47 == 12 && dkr.wis48 == 15);
    // The 32-bit experience accumulator (+0x6c low / +0x6e high).  The
    // wilderness save holds non-zero, distinct values per character (Decker
    // 379, Siegurd 699, Handy 231); they are small so the high word stays 0,
    // and the accumulator must not borrow from a neighbour.  Siegurd is the
    // un-rolled template, but its experience is still set.
    assert(wdecker.exp == 379);
    assert(wsieg.exp == 699);
    assert(whandy.exp == 231);
    // Every in-use character: current HP never exceeds the maximum, the HP
    // percentage matches the integer-division formula, and +0x1d is consistent
    // with the Dexterity rule.  The save carries spare/garbage slots too (the
    // engine sets +0x00 == 1 for a used slot), so only check those.
    for (const auto& sc : sv.chars) {
        if (sc.present != 1) continue;
        CharSheet c = decode_char(sc.raw.data());
        assert(!c.name.empty());
        assert(c.hp_cur <= c.hp_max);
        assert(c.hp_percent() == (c.hp_max ? 100 * c.hp_cur / c.hp_max : 0));
        assert(c.stat1d == char_stat1d_from_dex(c.dex46));
        // +0x6b equals the number of non-empty inventory slots.
        unsigned used = 0;
        for (const InvSlot& sl : c.inv) if (sl.item) ++used;
        assert(c.inv_used == used);
    }
    // A damaged character still projects consistently (wilderness Handy: 9 of
    // 11 HP; the Temple-start GAME1 Handy is undamaged at 11/11).
    CharSheet dk = decode_char(sv2.chars[2].raw.data());
    assert(dk.name == "Handy" && dk.hp_cur == 9 && dk.hp_max == 11);
    assert(dk.hp_percent() == 81);   // 100*9/11, integer division

    // Inventory array (+0x82, 48 x 4-byte slots).  The wilderness Decker
    // (GAME2) carries Leather armour (27), Small shield (34), Short sword (13)
    // and The Amulet (120); Handy carries Leather armour (27) then Warhammer
    // (8) etc.  The first slot's condition byte is 100 except for worn armour
    // (96/92).
    CharSheet dki = decode_char(sv2.chars[0].raw.data());
    assert(dki.inv[0].item == 27 && dki.inv[0].equipped == 1 &&
           dki.inv[0].condition == 100);
    assert(dki.inv[1].item == 34 && dki.inv[1].condition == 92);
    assert(dki.inv[2].item == 13 && dki.inv[2].condition == 100);
    assert(dki.inv[3].item == 120 && dki.inv[3].equipped == 0);
    assert(dki.inv[4].item == 0);                     // rest empty
    // +0x6b is the used-slot count; the engine's armour routine loops only
    // these, so it equals the number of non-empty slots (Decker 4, Handy 6).
    assert(dki.inv_used == 4 && dk.inv_used == 6);
    // The slot byte is a 1-based index into the 185-item table (0 = empty), the
    // same base item_by_index() uses: 27 -> Leather armour, not Studded leather.
    assert(dki.inv[0].item && item_by_index(dki.inv[0].item) &&
           item_by_index(dki.inv[0].item)->name == "Leather armour");
    assert(item_by_index(0) == nullptr);              // 0 is the empty marker
    assert(dk.inv[0].item == 27 && dk.inv[0].condition == 96);
    assert(dk.inv[1].item == 8 && dk.inv[2].item == 43);
    // +0x25 is the load/carry byte (10 for the shipped party; 15 for Cassandra).
    assert(dki.load25 == 10 && dk.load25 == 10);
    assert(decode_char(sv.chars[4].raw.data()).load25 == 15);
    // Magic points (+0x68 max / +0x69 cur).  Merlin (profession 7, level 1,
    // Int 19, Wis 12) stores 3/3 -- the per-(profession,level) table lookup
    // plus the Int bonus; Handy (profession 3) stores 1/1.  Equal at rest.
    CharSheet mrl = decode_char(sv.chars[3].raw.data());
    assert(mrl.name == "Merlin" && mrl.mag_max68 == 3 && mrl.mag_cur69 == 3);
    assert(dk.mag_max68 == 1 && dk.mag_cur69 == 1);
    // The MP table is a 12 x 16 byte block in LOF.EXE (port/char_magic.inc),
    // indexed by profession (+0x1b) and level (+0x17).  Spot values and the
    // out-of-range guards (profession 12 = "none", level >= 16 -> 0).
    assert(kMagicProfCount == 12 && kMagicLevels == 16);
    assert(magic_table_value(7, 1) == 1 && magic_table_value(3, 1) == 1);
    assert(magic_table_value(10, 1) == 1 && magic_table_value(9, 1) == 0);
    assert(magic_table_value(7, 15) == 20);
    assert(magic_table_value(12, 1) == 0 && magic_table_value(7, 16) == 0);
    // magic_max() recomputes the fill routine's value from the stats and
    // matches the stored maximum for every live character in the save.
    for (const auto& sc : sv.chars) {
        if (sc.present != 1) continue;
        CharSheet c = decode_char(sc.raw.data());
        assert(c.magic_max() == c.mag_max68);
    }
    assert(mrl.magic_max() == 3 && dk.magic_max() == 1);
    // Every in-use character: no slot points past the 185-item table.
    for (const auto& sc : sv.chars) {
        if (sc.present != 1) continue;
        CharSheet c = decode_char(sc.raw.data());
        for (const auto& sl : c.inv) assert(sl.item <= 185);
    }

    // Party-status fields on the real save: the fresh characters carry zeroed
    // attribute modifiers (+0x5b/+0x5c/+0x5e/+0x5f); the body state (+0x24) and
    // flag (+0x6a) hold the values the character generator wrote (Handy body 1
    // flag 1, Merlin body 2 flag 2).  `dk`/`merlin` are the wilderness
    // characters decoded above.
    assert(dk.body24 == 1 && dk.mod5b == 0 && dk.mod5c == 0 &&
           dk.mod5e == 0 && dk.mod5f == 0 && dk.flag6a == 1);
    CharSheet merlin = decode_char(sv2.chars[3].raw.data());
    assert(merlin.name == "Merlin" && merlin.body24 == 2 && merlin.flag6a == 2);

    // Party-status display row for Handy (hp 9/11, +0x1c=100, +0x1e=50,
    // +0x17=1, all modifiers 0, +0x6a=1, +0x0f=1): hp_pct 81, hp_mod 51,
    // attr_a 50, attr_b 100, attr_c 1.
    assert(dk.flag0f == 1);
    assert(dk.hp_pct() == 81 && dk.hp_mod() == 51);
    assert(dk.attr_a() == 50 && dk.attr_b() == 100 && dk.attr_c() == 1);

    // The whole-party projection: only the six live slots, in order, each row
    // carrying the same bytes the builder would pack.
    std::vector<PartyRow> party = party_status(sv2);
    assert(party.size() == 6);
    for (size_t i = 0; i < party.size(); i++) assert(party[i].index == i);
    assert(party[0].hp_pct == 100 && party[0].body24 == 0);
    assert(party[2].hp_pct == 81 && party[2].body24 == 1 &&
           party[2].hp_mod == 51 && party[2].hp_cur == 9);

    // The panel's dark stat number is decimal(+0x1e) + '%' (pixel-exact vs the
    // DOSBox play-screen capture for all six shipped characters).
    static const char* kPanelStat[6] = {"50%", "90%", "50%",
                                        "20%", "40%", "65%"};
    for (size_t i = 0; i < 6; i++)
        assert(panel_stat_text(decode_char(sv.chars[i].raw.data()).stat1e) ==
               kPanelStat[i]);

    // Combat decision screen (image 0x18734): each row's three-letter code is
    // kCombatAbbrevNames[+0x24], and the action word is
    // action_names()[+0x0f].  GAME2's six members carry ranks [0,0,1,2,2,2]
    // and action 1 ("Attacks"), which reproduces the oracle column
    // KIL KIL ATK DEF DEF DEF.  The row guard is +0x1f < 5; +0x49 overrides
    // the action column with "is out of action." (image 0x16b29).
    static const uint8_t kRanks[6] = {0, 0, 1, 2, 2, 2};
    static const char* const kAbbrev[6] = {"KIL", "KIL", "ATK",
                                           "DEF", "DEF", "DEF"};
    for (size_t i = 0; i < 6; i++) {
        const auto& raw = sv2.chars[i].raw;
        assert(raw[kCharBody24] == kRanks[i]);
        assert(combat_abbrev_names()[raw[kCharBody24]] ==
               std::string(kAbbrev[i]));
        assert(raw[kCharFlg0f] == 1);
        assert(action_names()[raw[kCharFlg0f]] == "Attacks");
        assert(raw[0x1f] < 5);
        // +0x49 is the "is out of action." override; these members are fine.
        assert(raw[0x49] == 0);
        // The trailing field: +0x16 == 0xff selects the "+0x0d + 1" branch,
        // which prints 1 for every row here (so all six show a single '1').
        assert(raw[0x16] == 0xff && raw[0x0d] + 1 == 1);
    }

    printf("char_test: real SPEC/ROST/SHOP/GAMES/items/spells/names ok\n");
    return 0;
}

static void print_char(FILE* out, const CharSheet& c, size_t i) {
    fprintf(out, "[%2zu] %-12s present=%d class=%d base=%d stat1d=%d "
                 "stat1e=%d hp=%d/%d (%d%%) rnk=%d con=%d str=%d dex=%d "
                 "int=%d wis=%d spd=%d exp=%u body=%d mods=%d/%d/%d/%d "
                 "mood=%d flag0f=%d row=[%d %d %d %d %d]\n",
            i, c.name.empty() ? "<none>" : c.name.c_str(), c.present, c.class18,
            c.base1c, c.stat1d, c.stat1e, c.hp_cur, c.hp_max, c.hp_percent(),
            c.level17, c.con44, c.str45, c.dex46, c.int47, c.wis48, c.speed56,
            c.exp, c.body24, c.mod5b, c.mod5c, c.mod5e, c.mod5f, c.flag6a,
            c.flag0f, c.hp_pct(), c.body24, c.hp_mod(), c.attr_a(), c.attr_b());
}

static void test_combine_item() {
    // Emerald(94)+Corona(95) -> Keystaff(96); result index = max(a,b)+1.
    SaveChar c{};
    c.present = 1;
    int a = give_item(c, 94);
    int b = give_item(c, 95);
    assert(a >= 0 && b >= 0);
    assert(combine_item(c, a));
    bool keystaff=false, emerald=false, corona=false;
    for (int i=0;i<(int)kCharInvCount;i++){int idx=c.raw[kCharInv82+i*4];
        if(idx==96)keystaff=true; if(idx==94)emerald=true; if(idx==95)corona=true;}
    assert(keystaff && !emerald && !corona);
    assert(c.raw[kCharInvUsed6b] == 1);
    // No partner -> false, inventory unchanged.
    SaveChar d{}; d.present=1;
    int e = give_item(d, 94);
    assert(e >= 0);
    assert(!combine_item(d, e));
    assert(d.raw[kCharInv82 + e*4] == 94);
}

static void test_use_artefact() {
    // Exploration 'u' path (image 0xdcb1): lantern(39) needs tinderbox(36) +
    // flask of oil(38); with both it consumes one flask of oil.
    SaveChar c{}; c.present = 1;
    give_item(c, 39); give_item(c, 36); give_item(c, 38);
    UseArtefactResult r = use_artefact(c, 39);
    assert(r.ok && r.consumed_oil);
    bool oil = false;
    for (int i = 0; i < (int)kCharInvCount; i++)
        if (c.raw[kCharInv82 + i * 4] == 38) oil = true;
    assert(!oil);
    // Missing tinderbox -> "needs a tinderbox.".
    SaveChar d{}; d.present = 1; give_item(d, 39); give_item(d, 38);
    UseArtefactResult rd = use_artefact(d, 39);
    assert(rd.needs_tinderbox && !rd.ok);
    // Missing oil -> "needs a bottle of oil to fill the lantern.".
    SaveChar e{}; e.present = 1; give_item(e, 39); give_item(e, 36);
    UseArtefactResult re = use_artefact(e, 39);
    assert(re.needs_oil && !re.ok);
}

static void test_use_scroll() {
    // Effect 27 (Scroll of power): restore cur MP (+0x69) to max (+0x68) when
    // max>0 and cur<max; otherwise no effect (image 0xE268..0xE3A2).
    int scroll = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* x = item_by_index(i);
        if (x && x->effect == 27) { scroll = i; break; }
    }
    assert(scroll > 0);
    SaveChar c{}; c.raw[kCharMagMax68] = 20; c.raw[kCharMagCur69] = 5;
    std::string v = use_item_effect(c, scroll);
    assert(c.raw[kCharMagCur69] == 20);
    assert(v.find("restores magic") != std::string::npos);
    SaveChar d{}; d.raw[kCharMagMax68] = 20; d.raw[kCharMagCur69] = 20;
    assert(use_item_effect(d, scroll) == "has no effect");
    assert(d.raw[kCharMagCur69] == 20);
    SaveChar e{}; e.raw[kCharMagMax68] = 0; e.raw[kCharMagCur69] = 0;
    assert(use_item_effect(e, scroll) == "has no effect");
}

static void test_use_special() {
    // Effects 4 (Gunpowder), 5 (Crystal ball), 17 (Death mask), 39 (maps): the
    // engine prints a message / performs a transient display and changes no
    // character/save field (none are consumed outside the death-mask quest cell).
    int gunpowder = -1, crystal = -1, mask = -1, map = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* x = item_by_index(i);
        if (!x) continue;
        if (x->effect == 4 && gunpowder < 0) gunpowder = i;
        if (x->effect == 5 && crystal < 0) crystal = i;
        if (x->effect == 17 && mask < 0) mask = i;
        if (x->effect == 39 && map < 0) map = i;
    }
    assert(gunpowder > 0 && crystal > 0 && mask > 0 && map > 0);
    SaveChar c{}; c.raw[kCharHpCur22] = 5;
    assert(use_item_effect(c, gunpowder).find("stars before their eyes") != std::string::npos);
    assert(c.raw[kCharHpCur22] == 5);
    assert(use_item_effect(c, crystal).find("goes blank") != std::string::npos);
    assert(use_item_effect(c, mask) == "has no effect");
    assert(use_item_effect(c, map) == "reads the map");
}

static void test_recruit_join() {
    // 0x1D99A full NSC init: present=1 + class fields from the SNSC 40-byte stats
    // block; per-character stats (+0x44..) stay 0 (the `??` sheet).  Verified
    // field-for-field against owner GAME4 Siegurd except the RNG rolls.
    SnsRecord rec;
    rec.singular = "Siegurd";
    for (int i = 0; i < 40; i++) rec.stats[i] = 0;
    rec.stats[6] = 12;    // HP roll max  -> roll 6..12, HP = +0x1c(65)+roll
    rec.stats[7] = 10;    // -> +0x1d/+0x1e = 90
    rec.stats[8] = 65;    // -> +0x1c
    rec.stats[0x10] = 4;  // -> +0x56
    rec.stats[0x14] = 18; // -> +0x14 (word)
    rec.stats[0x26] = 1;  // -> +0x18
    SaveGame g; g.chars.resize(kSaveCharCount);
    CombatRng rng;
    assert(recruit_join(g, rec, &rng));
    SaveChar& c = g.chars[0];
    assert(c.present == 1 && c.raw[0] == 1);
    assert(c.name == "Siegurd");
    assert(c.raw[0x1b] == 12);
    assert(c.raw[0x1c] == 65);
    assert(c.raw[0x1d] == 90 && c.raw[0x1e] == 90);
    assert(c.raw[0x18] == 1);
    assert((c.raw[0x14] | (c.raw[0x15] << 8)) == 18);
    assert(c.raw[0x56] == 4);
    assert((c.raw[0x4e] | (c.raw[0x4f] << 8)) == 100);
    assert((c.raw[0x50] | (c.raw[0x51] << 8)) == 0);
    assert((c.raw[0x64] | (c.raw[0x65] << 8)) == 0x1324);
    int hp = c.raw[0x20] | (c.raw[0x21] << 8);
    // HP = +0x1c (65) + the roll (6..12) -> 71..77 (GAME4 Siegurd was 72).
    assert(hp >= 71 && hp <= 77 && hp == (c.raw[0x22] | (c.raw[0x23] << 8)));
    assert(c.raw[0x70] >= 1 && c.raw[0x70] <= 5);
    for (int k = 0; k < 5; k++) assert(c.raw[0x44 + k] == 0);  // stats stay 0 (??)
    for (auto& ch : g.chars) ch.present = 1;                   // full party
    assert(!recruit_join(g, rec, &rng));
    printf("char_test: recruit join ok (full NSC init: present=1, class fields, stats=0)\n");
}


static void test_is_nsc() {
    // NSC = profession byte +0x1b == 12 (the recruit-init constant).  A ROST edit
    // that resets it to 0 (GAME5) makes the member a normal character again.
    SaveChar c{};
    c.raw[0x1b] = 12; assert(is_nsc(c));
    c.raw[0x1b] = 0;  assert(!is_nsc(c));
    c.raw[0x1b] = 5;  assert(!is_nsc(c));
    printf("char_test: is_nsc ok (+0x1b==12)\n");
}

static void test_equip_item() {
    // Equip/unequip toggles the slot's worn flag (record +0x82 + slot*4 + 1).  An
    // NSC (profession +0x1b==12) cannot equip; empty/out-of-range slots are refused.
    SaveChar c{};
    c.raw[0x82] = 5;            // slot 0 holds item 5
    c.raw[0x82 + 1] = 0;
    assert(equip_item(c, 0, true) && c.raw[0x83] == 1);
    assert(equip_item(c, 0, false) && c.raw[0x83] == 0);
    assert(!equip_item(c, 1, true));   // empty slot
    assert(!equip_item(c, 99, true));  // out of range
    c.raw[0x1b] = 12;                  // NSC
    assert(!equip_item(c, 0, true));
    printf("char_test: equip ok (toggle + no-equip NSC)\n");
}

static void test_learn_language() {
    // House (A)nother language (0x8E9E..0x9E58): first free +0x7a slot, cost
    // (slot+1)*10, pay first, then Concentration(+0x2b) >= rand(100) decides.
    SaveGame g;
    g.chars.resize(kSaveCharCount);
    SaveChar& c = g.chars[0];
    c.present = 1; c.raw[0] = 1; c.name = "Lara";
    c.raw[kCharSkillConcentration2b] = 50;
    c.raw[kCharGold72] = 100;  // payer = self
    auto gold = [&](SaveChar& s) { return s.raw[kCharGold72] | (s.raw[kCharGold72 + 1] << 8); };
    // slot 0, cost 10; roll 30 <= 50 -> success, flag set, gold 100->90.
    LearnLanguageResult r = learn_language(g, 0, 0, nullptr, 30);
    assert(r.ok && r.slot == 0 && r.cost == 10 && !r.failed);
    assert(c.raw[kCharSeed7a + 0] == 1 && gold(c) == 90);
    // slot 1, cost 20; roll 60 > 50 -> fail, gold still spent, flag stays 0.
    LearnLanguageResult r2 = learn_language(g, 0, 0, nullptr, 60);
    assert(r2.failed && r2.slot == 1 && r2.cost == 20);
    assert(c.raw[kCharSeed7a + 1] == 0 && gold(c) == 70);
    // all eight known -> full (no charge).
    for (int n = 0; n < 8; ++n) c.raw[kCharSeed7a + n] = 1;
    LearnLanguageResult r3 = learn_language(g, 0, 0, nullptr, 0);
    assert(r3.full);
    // payer short of the fee -> gold_short, no change.
    SaveChar& d = g.chars[1];
    d.present = 1; d.raw[0] = 1; d.name = "Poor";
    d.raw[kCharGold72] = 5;  // < 10
    LearnLanguageResult r4 = learn_language(g, 1, 1, nullptr, 0);
    assert(r4.gold_short && d.raw[kCharSeed7a + 0] == 0 && gold(d) == 5);
    printf("char_test: learn_language ok (slot/cost, concentration, full, gold)\n");
}

static void test_world_tick() {
    // world_tick: clock phase +1 wrap >7->0 (0x25C01), timer +0x57=4, MP regen
    // max(1,MPmax>>3) clamped, HP unchanged (docs/notes-clock.md).
    SaveGame g;
    g.world.assign(kSaveChecksum - kSaveCharsEnd, 0);
    const int idx = (int)kSaveTimeOfDay - (int)kSaveCharsEnd;   // clock word index
    g.world[idx] = 6;
    g.time_of_day = 6;
    SaveChar c{};
    c.raw[0] = 1;                       // present
    c.raw[kCharMagMax68] = 24;          // MP max
    c.raw[kCharMagCur69] = 0;           // MP cur
    c.raw[kCharHpMax20] = 20; c.raw[kCharHpMax20 + 1] = 0;
    c.raw[kCharHpCur22] = 5; c.raw[kCharHpCur22 + 1] = 0;
    g.chars.push_back(c);

    // Tick 1: 6 -> 7; MP 0 -> max(1,24>>3=3) = 3; HP untouched; timer = 4.
    world_tick(g);
    assert(g.time_of_day == 7);
    assert(g.world[idx] == 7);
    assert(g.chars[0].raw[kCharMagCur69] == 3);
    assert((g.chars[0].raw[kCharHpCur22] | (g.chars[0].raw[kCharHpCur22 + 1] << 8)) == 5);
    assert(g.chars[0].raw[0x57] == 4);

    // Tick 2: 7 -> 0 (wrap); MP 3 -> 6.
    world_tick(g);
    assert(g.time_of_day == 0);
    assert(g.world[idx] == 0);
    assert(g.chars[0].raw[kCharMagCur69] == 6);

    // MP regen clamps at max: push cur near max and tick.
    g.chars[0].raw[kCharMagCur69] = 22;
    world_tick(g);
    assert(g.chars[0].raw[kCharMagCur69] == 24);

    // MP max 0 -> no regen at all.
    g.chars[0].raw[kCharMagMax68] = 0;
    g.chars[0].raw[kCharMagCur69] = 5;
    world_tick(g);
    assert(g.chars[0].raw[kCharMagCur69] == 5);

    // build_save() persists the advanced clock (world covers save offset 0x9b6).
    std::vector<uint8_t> bytes = build_save(g);
    assert(bytes[kSaveTimeOfDay] == g.world[idx]);
}

static void test_remove_sell() {
    // remove_item: shift later 4-byte slots down, clear last, inv_count-- (image
    // 0x212f:0x7b6e).  sell_item: gold dword += price then remove (0x611A).
    SaveChar c{};
    c.present = 1;
    for (int i = 0; i < 3; ++i) {
        c.raw[kCharInv82 + i * 4 + 0] = (uint8_t)(i + 1);   // items 1,2,3
        c.raw[kCharInv82 + i * 4 + 1] = (uint8_t)(10 + i);  // charges
        c.raw[kCharInv82 + i * 4 + 3] = 100;                // condition
    }
    c.raw[kCharInvUsed6b] = 3;

    // Removing the middle slot compacts slot 2 down into slot 1.
    assert(remove_item(c, 1));
    assert(c.raw[kCharInvUsed6b] == 2);
    assert(c.raw[kCharInv82 + 0 * 4] == 1);
    assert(c.raw[kCharInv82 + 1 * 4] == 3);   // item that was in slot 2
    assert(c.raw[kCharInv82 + 1 * 4 + 1] == 12);
    assert(c.raw[kCharInv82 + 2 * 4] == 0);   // vacated tail cleared
    // The last physical slot (47) is cleared too.
    assert(c.raw[kCharInv82 + (int)kCharInvCount * 4 - 4] == 0);

    // Removing an empty slot is refused.
    assert(!remove_item(c, 5));

    // sell_item: gold += price, item gone, compaction, used count--.
    SaveChar d{};
    d.present = 1;
    d.raw[kCharInv82 + 0 * 4] = 1;
    d.raw[kCharInv82 + 1 * 4] = 2;
    d.raw[kCharInvUsed6b] = 2;
    uint32_t gold0 = (uint32_t)d.raw[kCharGold72] | ((uint32_t)d.raw[kCharGold72 + 1] << 8) |
                     ((uint32_t)d.raw[kCharGold72 + 2] << 16) |
                     ((uint32_t)d.raw[kCharGold72 + 3] << 24);
    assert(sell_item(d, 0, 500));
    uint32_t gold1 = (uint32_t)d.raw[kCharGold72] | ((uint32_t)d.raw[kCharGold72 + 1] << 8) |
                     ((uint32_t)d.raw[kCharGold72 + 2] << 16) |
                     ((uint32_t)d.raw[kCharGold72 + 3] << 24);
    assert(gold1 == gold0 + 500);
    assert(d.raw[kCharInvUsed6b] == 1);
    assert(d.raw[kCharInv82 + 0 * 4] == 2);    // slot 1's item moved down
    assert(d.raw[kCharInv82 + 1 * 4] == 0);
    // Selling an empty slot is refused (no gold change).
    uint32_t before = gold1;
    assert(!sell_item(d, 5, 1000));
    uint32_t after = (uint32_t)d.raw[kCharGold72] | ((uint32_t)d.raw[kCharGold72 + 1] << 8) |
                     ((uint32_t)d.raw[kCharGold72 + 2] << 16) |
                     ((uint32_t)d.raw[kCharGold72 + 3] << 24);
    assert(after == before);
}

static void test_give_item() {
    // The Amulet -> first empty slot (0), condition 100, charges from the
    // record, used-slot count incremented (engine add routine 0x69e2..0x6c5f).
    SaveChar c{};
    c.present = 1;
    int slot = give_item(c, kItemAmulet);
    assert(slot == 0);
    assert(c.raw[kCharInv82 + 0] == kItemAmulet);
    assert(c.raw[kCharInv82 + 2] == item_by_index(kItemAmulet)->charges);
    assert(c.raw[kCharInv82 + 3] == 100);
    assert(c.raw[kCharInvUsed6b] == 1);

    // A second add takes slot 1 and bumps the used count again.
    assert(give_item(c, kItemAmulet) == 1);
    assert(c.raw[kCharInvUsed6b] == 2);

    // Invalid indices are rejected and change nothing.
    assert(give_item(c, 0) == -1);
    assert(give_item(c, (int)kItemCount + 5) == -1);
    assert(c.raw[kCharInvUsed6b] == 2);

    // A heavy item refreshes the carried weight (+0x66); the empty base char has
    // rations/gold 0, so the total equals the item's own weight.
    int heavy = 1;
    while (heavy <= (int)kItemCount && item_by_index(heavy)->weight == 0) heavy++;
    if (heavy <= (int)kItemCount) {
        SaveChar h{};
        h.present = 1;
        assert(give_item(h, heavy) == 0);
        uint16_t w = (uint16_t)(h.raw[kCharWeight66] |
                                (h.raw[kCharWeight66 + 1] << 8));
        assert(w == (uint16_t)item_by_index(heavy)->weight);
    }

    // A full inventory (all 48 slots occupied) is refused.
    SaveChar full{};
    full.present = 1;
    for (int i = 0; i < (int)kCharInvCount; i++) full.raw[kCharInv82 + i * 4] = 1;
    assert(give_item(full, kItemAmulet) == -1);
}

static void test_rest_effect() {
    // Inn-rest cost + effect (image 0x820a..0x8680).
    SaveGame g;
    g.chars.resize(kSaveCharCount);
    SaveChar& a = g.chars[0];
    a.present = 1; a.raw[0] = 1;
    a.raw[kCharLevel17] = 3;
    a.raw[kCharCon44] = 18;              // Con bonus +4
    a.raw[kCharHpMax20] = 30;            // hp 10 / 30
    a.raw[kCharHpCur22] = 10;
    a.raw[kCharMagMax68] = 16;           // mag 0 / 16
    a.raw[kCharMagCur69] = 0;
    a.raw[kCharGold72] = 100;            // gold 100
    a.raw[kCharWeight64] = 100;          // spare (100-0)/10 = 10
    a.raw[kCharWeight66] = 0;

    // Cost: 1 member -> 2; with rations -> 2 + 3*10 = 32.
    assert(rest_cost(g, false) == 2);
    assert(rest_cost(g, true) == 32);

    // Pay deducts from the gold dword; a short payer is rejected.
    assert(pay_gold(a, 2));
    assert((a.raw[kCharGold72] | (a.raw[kCharGold72 + 1] << 8)) == 98);
    SaveChar poor{};
    poor.raw[0] = 1;
    poor.raw[kCharGold72] = 5;
    assert(!pay_gold(poor, 6));
    assert(poor.raw[kCharGold72] == 5);

    // HP heals by 2*level + (Con-14) = 10 per rest, clamped to hp_max (30);
    // magic heals by max(1, mag_max>>3) = 2 per rest, clamped to mag_max (16).
    for (int i = 0; i < 8; ++i) rest_party(g, false);
    assert((a.raw[kCharHpCur22] | (a.raw[kCharHpCur22 + 1] << 8)) == 30);
    assert(a.raw[kCharMagCur69] == 16);
    assert(a.raw[kCharRations70] == 0);  // no rations option
    assert(g.time_of_day == 2);          // clock advance: Early morning (0x871A)

    // Out-of-action countdown: 2 -> 1 -> 0 clears status +0x1f and +0x4b.
    SaveChar& o = g.chars[1];
    o.present = 1; o.raw[0] = 1;
    o.raw[kCharOutOfAction49] = 2; o.raw[kCharStatus1f] = 7; o.raw[0x4b] = 1;
    rest_party(g, false);
    assert(o.raw[kCharOutOfAction49] == 1);
    assert(o.raw[kCharStatus1f] == 7);
    rest_party(g, false);
    assert(o.raw[kCharOutOfAction49] == 0);
    assert(o.raw[kCharStatus1f] == 0);
    assert(o.raw[0x4b] == 0);

    // The "replenished rations" option sets +0x70 = 14.
    SaveChar& r = g.chars[2];
    r.present = 1; r.raw[0] = 1; r.raw[kCharRations70] = 3;
    rest_party(g, true);
    assert(r.raw[kCharRations70] == 14);
}

static void test_temple_heal() {
    // Temple (H)eal: cost = max(1, (hp_max-hp_cur)*level/2); effect hp_cur=hp_max.
    SaveChar c{};
    c.raw[0] = 1; c.raw[kCharLevel17] = 2;
    c.raw[kCharHpMax20] = 24; c.raw[kCharHpCur22] = 20;   // missing 4, level 2 -> 4
    assert(temple_heal_cost(c) == 4);
    SaveChar full{};
    full.raw[0] = 1; full.raw[kCharHpMax20] = 10; full.raw[kCharHpCur22] = 10;
    assert(temple_heal_cost(full) == 0);
    SaveChar m1{};  // missing 1, level 1 -> 0 -> clamped to 1
    m1.raw[0] = 1; m1.raw[kCharLevel17] = 1; m1.raw[kCharHpMax20] = 10; m1.raw[kCharHpCur22] = 9;
    assert(temple_heal_cost(m1) == 1);
    c.raw[kCharStatus1f] = 3;   // a condition is also cured
    temple_heal_apply(c);
    assert((c.raw[kCharHpCur22] | (c.raw[kCharHpCur22 + 1] << 8)) == 24);
    assert(c.raw[kCharStatus1f] == 0);
    assert(c.raw[0x55] == 1);
}

static void test_temple_revive() {
    // Temple (R)evive: cost = level*300; success iff CON!=0 && CON*4+5 >= roll.
    // On success it also adds the XP boost
    //   (Con_after * training_cost(prof) * 2^(level-1)) / +0x60.
    assert(training_cost(0) == 2000);   // prof_base table == training_cost
    SaveChar c{};
    c.raw[0] = 1; c.raw[kCharLevel17] = 2; c.raw[kCharCon44] = 10;
    c.raw[kCharProf1b] = 0; c.raw[kCharBaseCon60] = 10;   // +0x60 == base Con
    c.raw[kCharHpMax20] = 20; c.raw[kCharHpCur22] = 0; c.raw[kCharStatus1f] = 7;
    assert(temple_revive_cost(c) == 600);
    // roll 45 == CON*4+5 -> success; CON 10->9; status 7->0; hp_cur 0->1.
    assert(temple_revive(c, 45) == true);
    assert(c.raw[kCharCon44] == 9);
    assert(c.raw[kCharStatus1f] == 0);
    assert((c.raw[kCharHpCur22] | (c.raw[kCharHpCur22 + 1] << 8)) == 1);
    // XP boost: (9 * 2000 * 2^1) / 10 = 3600.
    uint32_t exp = c.raw[kCharExp6c] | (c.raw[kCharExp6c + 1] << 8) |
                   (c.raw[kCharExp6c + 2] << 16) | (c.raw[kCharExp6c + 3] << 24);
    assert(exp == 3600);
    // roll 46 > 45 -> failure; body decays (hp_max = hp_cur = 0).
    SaveChar d{};
    d.raw[0] = 1; d.raw[kCharCon44] = 10; d.raw[kCharHpMax20] = 20; d.raw[kCharHpCur22] = 0;
    assert(temple_revive(d, 46) == false);
    assert((d.raw[kCharHpMax20] | (d.raw[kCharHpMax20 + 1] << 8)) == 0);
    // CON == 0 always fails.
    SaveChar z{};
    z.raw[0] = 1; z.raw[kCharCon44] = 0;
    assert(temple_revive(z, 1) == false);
}

static void test_bank() {
    // Deposit moves gold (+0x72) -> account (+0x76); withdraw moves it back.
    SaveChar c{};
    c.raw[0] = 1;
    c.raw[kCharGold72] = 100;
    assert(char_gold(c) == 100 && char_bank(c) == 0);
    assert(bank_deposit(c, 40));
    assert(char_gold(c) == 60 && char_bank(c) == 40);
    assert(!bank_deposit(c, 1000));      // not enough gold
    assert(char_gold(c) == 60 && char_bank(c) == 40);
    assert(bank_withdraw(c, 40));
    assert(char_gold(c) == 100 && char_bank(c) == 0);
    assert(!bank_withdraw(c, 1));        // empty account
    assert(char_gold(c) == 100 && char_bank(c) == 0);
}

static void test_joint_deposit() {
    // Joint deposit pools every present member's gold into the recipient.
    SaveGame g;
    g.chars.resize(3);
    for (int i = 0; i < 3; i++) {
        g.chars[i].present = 1;
        g.chars[i].raw[kCharWeight64] = 0xff;  // weight_max = 65535
        g.chars[i].raw[kCharWeight64 + 1] = 0xff;
    }
    g.chars[0].raw[kCharGold72] = 10;
    g.chars[1].raw[kCharGold72] = 20;
    g.chars[2].raw[kCharGold72] = 30;
    assert(joint_deposit(g, 1));
    assert(char_gold(g.chars[0]) == 0);
    assert(char_gold(g.chars[1]) == 60);
    assert(char_gold(g.chars[2]) == 0);
    SaveGame h;
    h.chars.resize(1);
    h.chars[0].present = 1;
    assert(!joint_deposit(h, 0));  // no gold at all
}

static void test_sell_price() {
    // Shop sell price (image 0x5C24..0x5CA3): max(1, price*condition/100 -
    // price/25).  Grounded by the emulator sell screen: Leather armour (price
    // 15, condition 100%) offers exactly 15 gold.
    int leather = -1, studded = -1, scale = -1;
    for (int i = 1; i <= kItemCount; i++) {
        const ItemRecord* it = item_by_index(i);
        if (!it) break;
        if (it->name == "Leather armour") leather = i;
        else if (it->name == "Studded leather") studded = i;
        else if (it->name == "Scale mail") scale = i;
    }
    assert(leather > 0 && studded > 0 && scale > 0);
    assert(sell_price(leather, 100) == 15);   // 15 - 15/25(=0)  [emulator-verified]
    assert(sell_price(studded, 100) == 24);   // 25 - 25/25(=1)
    assert(sell_price(scale, 100) == 53);     // 55 - 55/25(=2)
    assert(sell_price(scale, 50) == 25);      // 55*50/100(=27) - 2
    assert(sell_price(scale, 0) == 1);        // floor to 1
    assert(sell_price(0, 100) == 0);          // invalid item
}

static void test_repair() {
    // Emporium repair (image 0x6172): cost = price - (condition*price)/100,
    // magic items (spell != 0) and pristine items (condition >= 100) refused,
    // condition restored to 100, fee paid from the chosen payer.
    int item = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* it = item_by_index(i);
        if (it && it->spell == 0 && it->price > 0) { item = i; break; }
    }
    if (item < 0) return;
    const ItemRecord* it = item_by_index(item);
    int price = it->price;
    // Formula: condition 40 -> cost = price - price*40/100.
    int cost40 = price - (40 * price) / 100;
    assert(repair_cost(item, 40) == cost40);
    assert(repair_cost(item, 0) == price);       // no durability -> full price
    assert(repair_cost(item, 100) == 0);         // pristine -> free

    SaveGame g;
    g.chars.resize(1);
    g.chars[0].present = 1;
    uint32_t gold = (uint32_t)(cost40 + 7);
    g.chars[0].raw[kCharGold72] = gold & 0xff;
    g.chars[0].raw[kCharGold72 + 1] = (gold >> 8) & 0xff;
    uint8_t* p = &g.chars[0].raw[kCharInv82];   // slot 0
    p[0] = (uint8_t)item;
    p[3] = 40;                                   // worn to 40
    assert(repair_item(g, 0, 0, -1));
    assert(char_gold(g.chars[0]) == 7);          // paid cost40
    assert(p[3] == 100);                         // restored to pristine

    // Pristine item: refused, gold unchanged.
    SaveGame h; h.chars.resize(1); h.chars[0].present = 1;
    h.chars[0].raw[kCharGold72] = 50;
    uint8_t* q = &h.chars[0].raw[kCharInv82];
    q[0] = (uint8_t)item; q[3] = 100;
    assert(!repair_item(h, 0, 0, -1));
    assert(char_gold(h.chars[0]) == 50);

    // Magic item (spell != 0): refused.
    int magic = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* m = item_by_index(i);
        if (m && m->spell != 0) { magic = i; break; }
    }
    if (magic > 0) {
        SaveGame k; k.chars.resize(1); k.chars[0].present = 1;
        k.chars[0].raw[kCharGold72] = 0xff; k.chars[0].raw[kCharGold72 + 1] = 0xff;
        uint8_t* r = &k.chars[0].raw[kCharInv82];
        r[0] = (uint8_t)magic; r[3] = 50;
        assert(!repair_item(k, 0, 0, -1));
    }

    // Cannot afford: refused, condition unchanged.
    SaveGame u; u.chars.resize(1); u.chars[0].present = 1;
    u.chars[0].raw[kCharGold72] = 0; u.chars[0].raw[kCharGold72 + 1] = 0;
    uint8_t* s = &u.chars[0].raw[kCharInv82];
    s[0] = (uint8_t)item; s[3] = 10;
    if (repair_cost(item, 10) > 0) {
        assert(!repair_item(u, 0, 0, -1));
        assert(s[3] == 10);
    }
}

static void test_buy_item() {
    // The item table is compiled-in; pick a cheap, light, in-stock item.
    int item = -1, price = 0;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* it = item_by_index(i);
        if (it && it->price > 0 && it->price <= 50 && it->weight <= 100) {
            item = i; price = it->price; break;
        }
    }
    if (item < 0) return;
    SaveGame g;
    g.chars.resize(1);
    g.chars[0].present = 1;
    g.chars[0].raw[kCharWeight64] = 0xff;
    g.chars[0].raw[kCharWeight64 + 1] = 0xff;
    uint32_t gold = (uint32_t)(price + 10);
    g.chars[0].raw[kCharGold72] = gold & 0xff;
    g.chars[0].raw[kCharGold72 + 1] = (gold >> 8) & 0xff;
    ShopData shop; shop.ok = true; shop.stock[item - 1] = 5;
    assert(buy_item(g, 0, item, &shop));
    assert(char_gold(g.chars[0]) == 10);          // paid item.price
    assert(shop.stock[item - 1] == 4);            // stock decremented
    assert(g.chars[0].raw[kCharInv82] == (uint8_t)item);  // item in slot 0
    SaveGame h; h.chars.resize(1); h.chars[0].present = 1;
    assert(!buy_item(h, 0, item, nullptr));        // cannot afford
    ShopData empty; empty.ok = true;               // carries nothing
    SaveGame k; k.chars.resize(1); k.chars[0].present = 1;
    k.chars[0].raw[kCharGold72] = 0xff; k.chars[0].raw[kCharGold72 + 1] = 0xff;
    assert(!buy_item(k, 0, item, &empty));
}

static void test_use_item() {
    // Effect 10 (healing potion): a healing spell (effect 15) heals its block
    // byte 6 (image 0x2718, handler 0xf848), else the charge count; clamped to
    // hp_max.  The Healing potion casts spell 80 (Healing I), byte 6 = 8.
    int heal = -1, charges = 0;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* x = item_by_index(i);
        if (x && x->effect == 10 && x->charges > 0) { heal = i; charges = x->charges; break; }
    }
    if (heal > 0) {
        SaveChar c{};
        c.raw[kCharHpMax20] = 40;
        c.raw[kCharHpCur22] = 20;
        std::string v = use_item_effect(c, heal);
        assert(v == "heals");
        int amt = charges;
        const SpellRecord* sp = item_spell(heal);
        if (sp && sp->data[kSpellEffectByte] == 15) amt = sp->data[6];
        int expect = 20 + amt; if (expect > 40) expect = 40;
        assert((c.raw[kCharHpCur22] | (c.raw[kCharHpCur22 + 1] << 8)) == expect);
    }
    // Explicit: the Healing potion (spell 80, Healing I) heals exactly 8.
    {
        const SpellRecord* s80 = spell_by_index(80);
        assert(s80 && s80->data[kSpellEffectByte] == 15 && s80->data[6] == 8);
    }
    // Effect 3 (poison): hp -= charges and the poisoned state is set.
    int poison = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* x = item_by_index(i);
        if (x && x->effect == 3) { poison = i; break; }
    }
    if (poison > 0) {
        const ItemRecord* px = item_by_index(poison);
        // Poison I carries damage (+0x19) = 15; the effect-3 magnitude is the
        // damage byte, not the charge count (1).
        assert(px && px->name == "Poison I" && px->damage == 15);
        SaveChar p{};
        p.raw[kCharHpCur22] = 50; p.raw[kCharHpCur22 + 1] = 0;
        assert(use_item_effect(p, poison) == "poisons");
        assert((p.raw[kCharHpCur22] | (p.raw[kCharHpCur22 + 1] << 8)) == 35);
        assert(p.raw[kCharStatus1f] == 3);
    }
    // Effect 30 (antidote): clears the poisoned state 3.
    int cure = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* x = item_by_index(i);
        if (x && x->effect == 30) { cure = i; break; }
    }
    if (cure > 0) {
        SaveChar q{};
        q.raw[kCharStatus1f] = 3; q.raw[0x57] = 4; q.raw[0x58] = 0x12;
        assert(use_item_effect(q, cure) == "cures the poison");
        assert(q.raw[kCharStatus1f] == 0 && q.raw[0x57] == 0 && q.raw[0x58] == 0);
    }
    // Effect 23 (Poison II): hp_cur -= item.damage (+0x19), status -> 4 (Ill)
    // (handler image 0xEB4E; string 0x5e3e).  "Poison II" carries damage 24.
    int poison2 = -1;
    for (int i = 1; i <= (int)kItemCount; i++) {
        const ItemRecord* x = item_by_index(i);
        if (x && x->effect == 23) { poison2 = i; break; }
    }
    if (poison2 > 0) {
        const ItemRecord* x = item_by_index(poison2);
        assert(x && x->name == "Poison II" && x->damage == 24);
        SaveChar c{};
        c.raw[kCharHpCur22] = 50; c.raw[kCharHpCur22 + 1] = 0;
        assert(use_item_effect(c, poison2) ==
               "doesn't take much to it, and goes green in the face");
        assert((c.raw[kCharHpCur22] | (c.raw[kCharHpCur22 + 1] << 8)) == 26);
        assert(c.raw[kCharStatus1f] == 4);
    }
}

static void test_apply_spell_effect() {
    // Effect 15 (healing): heal = spell block byte 6, capped (handler 0xf848).
    // Healing I (spell 80) has data[6]=8.
    const SpellRecord* s80 = spell_by_index(80);
    assert(s80 && s80->data[kSpellEffectByte] == 15 && s80->data[6] == 8);
    {
        SaveChar c{};
        c.raw[kCharHpMax20] = 40;
        c.raw[kCharHpCur22] = 20;
        assert(apply_spell_effect(c, *s80) == "heals");
        assert((c.raw[kCharHpCur22] | (c.raw[kCharHpCur22 + 1] << 8)) == 28);
    }
    // Effect 1 (drain): hp_max -= 5, min 0, hp_cur clamped (handler 0xf5f2).
    {
        SpellRecord d{}; d.data[kSpellEffectByte] = 1;
        SaveChar c{};
        c.raw[kCharHpMax20] = 20; c.raw[kCharHpMax20 + 1] = 0;
        c.raw[kCharHpCur22] = 20; c.raw[kCharHpCur22 + 1] = 0;
        assert(apply_spell_effect(c, d) == "drains");
        assert((c.raw[kCharHpMax20] | (c.raw[kCharHpMax20 + 1] << 8)) == 15);
        assert((c.raw[kCharHpCur22] | (c.raw[kCharHpCur22 + 1] << 8)) == 15);
        // Floor at zero when hp_max < 5.
        SaveChar z{};
        z.raw[kCharHpMax20] = 3; z.raw[kCharHpCur22] = 3;
        assert(apply_spell_effect(z, d) == "drains");
        assert((z.raw[kCharHpMax20] | (z.raw[kCharHpMax20 + 1] << 8)) == 0);
        assert((z.raw[kCharHpCur22] | (z.raw[kCharHpCur22 + 1] << 8)) == 0);
    }
    // Effect 14: target +0x12 word set to 6 (handler 0xf7f6).
    {
        SpellRecord e{}; e.data[kSpellEffectByte] = 14;
        SaveChar c{};
        assert(apply_spell_effect(c, e) == "affects");
        assert((c.raw[0x12] | (c.raw[0x13] << 8)) == 6);
    }
}

static void test_spell_slots() {
    // Memorised-spell slots at +0x142+2n (index) / +0x143+2n (level).  The cast
    // routine reads slot 0's index; the stored level equals the spell record's
    // byte 9 (e.g. Healing I = spell 80 has data[9] == 10).
    SaveChar c{};
    c.raw[kCharSkill142 + 0] = 80;  // Healing I
    c.raw[kCharSkill142 + 1] = 10;
    c.raw[kCharSkill142 + 2] = 0;   // empty slot
    c.raw[kCharSkill142 + 3] = 0;
    c.raw[kCharSkill142 + 4] = 1;   // spell 1
    c.raw[kCharSkill142 + 5] = 8;
    auto s = spell_slots(c);
    assert(s.size() == 2);
    assert(s[0].slot == 0 && s[0].index == 80 && s[0].charges == 10);
    assert(s[1].slot == 2 && s[1].index == 1 && s[1].charges == 8);
    // The stored charge count matches the spell record's byte 9 for Healing I.
    const SpellRecord* h = spell_by_index(80);
    assert(h && h->data[9] == 10 && h->data[kSpellEffectByte] == 15);
}

static void test_spell_slot_helpers() {
    // Physical-slot addressing (image 0x12A1E reads +0x142 + 2*slot) and the
    // "(P)erform magic" target kind (image 0x19646/0x19698/0x19775).
    SaveChar c{};
    c.raw[kCharSkill142 + 0] = 0;    // slot 0 empty
    c.raw[kCharSkill142 + 2] = 0;
    c.raw[kCharSkill142 + 4] = 92;   // slot 2: Healing II
    c.raw[kCharSkill142 + 5] = 5;
    assert(spell_index_at_slot(c, 2) == 92);
    assert(spell_index_at_slot(c, 0) == 0);
    assert(spell_index_at_slot(c, 4) == 0);   // out of range
    assert(spell_slot_of_index(c, 92) == 2);
    assert(spell_slot_of_index(c, 80) == -1);
    assert(spell_slot_of_index(c, 0) == -1);

    // Real spell flags: Light (2) and Word of weakening (10) are self-directed
    // (0x02 / 0x10); Healing I (80) and Enchant weapon (60) ask for a target
    // (0x04 / 0x01); Word of sleep (5, 0x08) and Magic arrow (3, 0x20) take the
    // 0x18cea selector path.
    assert(spell_by_index(2)->data[0] == 2);
    assert(spell_target_kind(2) == SpellTargetKind::Self);
    assert(spell_by_index(10)->data[0] == 16);
    assert(spell_target_kind(10) == SpellTargetKind::Self);
    assert(spell_by_index(80)->data[0] == 4);
    assert(spell_target_kind(80) == SpellTargetKind::Target);
    assert(spell_by_index(60)->data[0] == 1);
    assert(spell_target_kind(60) == SpellTargetKind::Target);
    assert(spell_by_index(5)->data[0] == 8);
    assert(spell_target_kind(5) == SpellTargetKind::Other);
    assert(spell_by_index(3)->data[0] == 32);
    assert(spell_target_kind(3) == SpellTargetKind::Other);
}

static void test_consume_spell_slot() {
    // Casting a slot decrements +0x143; the spell is forgotten (+0x142 = 0)
    // when the count reaches 0 (image 0x12A1E).
    SaveChar c{};
    c.raw[kCharSkill142 + 0] = 80;  // Healing I, 2 casts
    c.raw[kCharSkill142 + 1] = 2;
    consume_spell_slot(c, 0);
    assert(c.raw[kCharSkill142 + 0] == 80 && c.raw[kCharSkill142 + 1] == 1);
    consume_spell_slot(c, 0);
    assert(c.raw[kCharSkill142 + 0] == 0 && c.raw[kCharSkill142 + 1] == 0);
    // Consuming an empty slot is a no-op.
    consume_spell_slot(c, 0);
    assert(c.raw[kCharSkill142 + 0] == 0);
}

static void test_spell_memorisation() {
    // Rest refreshes each spell slot's casts (+0x143+2s) to spell data[9], with
    // the spell index = school_base(spell_school(prof)) + s (image 0x841E..0x8487).
    // spell_school (image 0x2a6a6): prof 5 -> school 3 (base 80), 7 -> 0 (base 1).
    assert(spell_school(5) == 3);
    assert(spell_school(7) == 0);
    assert(spell_school(10) == 4);
    assert(spell_school(0) == -1 && spell_school(12) == -1);
    // Lara-like: prof 5, four slots 80..83 with casts drained to 0.
    SaveChar c{};
    c.raw[kCharProf1b] = 5;
    c.raw[kCharFlag6a] = 4;                 // four spell slots
    for (int s = 0; s < 4; s++) {
        c.raw[kCharSkill142 + 2 * s] = (uint8_t)(80 + s);
        c.raw[kCharSkill142 + 2 * s + 1] = 0;
    }
    refresh_spell_casts(c);
    assert(c.raw[kCharSkill142 + 1] == 10);  // spell 80 data[9]
    assert(c.raw[kCharSkill142 + 3] == 8);   // spell 81
    assert(c.raw[kCharSkill142 + 5] == 8);   // spell 82
    assert(c.raw[kCharSkill142 + 7] == 7);   // spell 83
    // A non-caster is untouched.
    SaveChar n{};
    n.raw[kCharProf1b] = 0;
    n.raw[kCharFlag6a] = 0;
    n.raw[kCharSkill142 + 1] = 3;
    refresh_spell_casts(n);
    assert(n.raw[kCharSkill142 + 1] == 3);
}

static void test_level_up() {
    // Level-up routine (image 0x9144..0x99F7), fully traced (docs/notes-b.md):
    //  1. level +0x17 += 1; HP cur/max += rand(10)+1;
    //  2. two ability picks per level: rand(9) -> index, re-roll while
    //     table[profession*9+idx]==0 (ds:0x9c2), then the cs jump table at
    //     image 0x933A dispatches to handler idx, and the nine handlers fall
    //     through so skills idx..8 each +1 (capped 100);
    //  3. when the new level is a multiple of 3, rand(4) grants one attribute
    //     (Con/Str/Dex/Wis) +1 capped 19.
    // The CombatRng seed-1 stream is 41,18467,6334,... and below(n) = r % n.
    const int kSkillOff[9] = {0x25, 0x27, 0x28, 0x2b, 0x2d, 0x30, 0x32, 0x34, 0x36};

    // --- Warrior (prof 0): table {.,1,1} -> picks idx 1 then 2 (seed 1).
    CombatRng rng;
    rng.seed = 1;
    SaveChar c{};
    c.raw[kCharProf1b] = 0;
    c.raw[kCharLevel17] = 1;
    c.raw[0x22] = 10; c.raw[0x23] = 0;     // hp cur = 10
    c.raw[0x20] = 20; c.raw[0x21] = 0;     // hp max = 20
    const uint8_t kStart[9] = {10, 20, 30, 40, 50, 60, 70, 80, 90};
    for (int n = 0; n < 9; n++) c.raw[kSkillOff[n]] = kStart[n];
    c.raw[kCharCon44] = 11; c.raw[kCharStr45] = 12;
    c.raw[kCharDex46] = 13; c.raw[kCharWis48] = 14;
    LevelUpResult lr = level_up(c, 5, &rng);
    assert(lr.new_level == 2);
    assert(lr.hp_gain == 2);               // 41 % 10 + 1
    assert((c.raw[0x22] | (c.raw[0x23] << 8)) == 12);  // hp cur 10 + 2
    assert((c.raw[0x20] | (c.raw[0x21] << 8)) == 22);  // hp max 20 + 2
    assert(lr.improved.size() == 2);
    assert(lr.improved[0] == "Attack" && lr.improved[1] == "Defence");
    // Cascade: the idx-1 pick rises Attack..Lock picking, the idx-2 pick rises
    // Defence..Lock picking, so Negotiating is untouched, Attack gains 1 and
    // every Defence-and-up byte gains 2.
    assert(c.raw[0x25] == 10);             // Negotiating: not learnable by prof 0
    assert(c.raw[0x27] == 21);             // Attack: 20 + 1
    assert(c.raw[0x28] == 32);             // Defence: 30 + 2
    assert(c.raw[0x2b] == 42);             // Concentration: 40 + 2
    assert(c.raw[0x2d] == 52);             // Pick-pocketing
    assert(c.raw[0x30] == 62);             // Stalking
    assert(c.raw[0x32] == 72);             // Trap detecting
    assert(c.raw[0x34] == 82);             // Trap disarming
    assert(c.raw[0x36] == 92);             // Lock picking
    assert(lr.skill_gain[0] == 0 && lr.skill_gain[1] == 1 && lr.skill_gain[2] == 2 &&
           lr.skill_gain[8] == 2);
    // New level 2 is not a multiple of 3: no attribute gain.
    assert(c.raw[kCharCon44] == 11 && c.raw[kCharStr45] == 12 &&
           c.raw[kCharDex46] == 13 && c.raw[kCharWis48] == 14);

    // --- Priest (prof 5): table {.,.,.,1,...} -> both picks idx 3; the capped
    // Trap-detecting byte stays 100 while Concentration-and-up rise by 2.
    CombatRng rng2;
    rng2.seed = 1;
    SaveChar d{};
    d.raw[kCharProf1b] = 5;
    d.raw[kCharLevel17] = 1;
    d.raw[0x2b] = 0; d.raw[0x2d] = 0; d.raw[0x30] = 0;
    d.raw[0x32] = 0x64; d.raw[0x34] = 0; d.raw[0x36] = 0;
    LevelUpResult ld = level_up(d, 5, &rng2);
    assert(ld.improved.size() == 2);
    assert(ld.improved[0] == "Concentration" && ld.improved[1] == "Concentration");
    assert(d.raw[0x2b] == 2 && d.raw[0x2d] == 2 && d.raw[0x30] == 2);
    assert(d.raw[0x32] == 0x64);           // capped at 100, not incremented
    assert(d.raw[0x34] == 2 && d.raw[0x36] == 2);

    // --- New level 2 -> 3 (multiple of 3): rand(4) selects Con in the seed-1
    // stream (after the HP roll and both idx-3 picks it yields selector 0).
    CombatRng rng3;
    rng3.seed = 1;
    SaveChar e{};
    e.raw[kCharProf1b] = 5;
    e.raw[kCharLevel17] = 2;
    e.raw[kCharCon44] = 10; e.raw[kCharStr45] = 12;
    e.raw[kCharDex46] = 13; e.raw[kCharWis48] = 14;
    LevelUpResult le = level_up(e, 5, &rng3);
    assert(le.new_level == 3);
    assert(e.raw[kCharCon44] == 11);       // Condition improves!
    assert(e.raw[kCharStr45] == 12 && e.raw[kCharDex46] == 13 &&
           e.raw[kCharWis48] == 14);
    assert(le.improved.size() == 3 && le.improved.back() == "Condition");

    // Derived-stat recompute (image 0x96F7..0x9901), verified vs every shipped
    // character's magic max (+0x68) and weight max (+0x64).
    SaveChar m{};
    m.raw[kCharProf1b] = 5;                 // wizard: school 3, base 80
    m.raw[0x17] = 3;                        // -> level 4
    m.raw[kCharStr45] = 12;
    m.raw[kCharWis48] = 19;                 // > 15
    m.raw[kCharInt47] = 12;                 // not > 15
    m.raw[kCharCon44] = 16;
    m.raw[kCharBaseCon60] = 10;            // < Con -> raised to 16
    m.raw[kCharHpMax20] = 30; m.raw[kCharHpCur22] = 30;
    m.raw[0x10] = 0xff; m.raw[0x11] = 0xff;  // PC marker (+0x10 == 0xFFFF)
    m.raw[kCharBase1c] = 100;              // base stat
    m.raw[kCharSpeed56] = 1;               // speed
    level_up(m, 5);
    // magic max: table[prof 5][level 4] = 4, +1 (Wis>15) = 5, then the Wis
    // bonus adds one more to the max => 6.  magic cur equals it.
    assert(m.raw[kCharMagMax68] == 6);
    assert(m.raw[kCharMagCur69] == 6);
    // weight max = Str 12 (<=15) * 350.
    assert((m.raw[kCharWeight64] | (m.raw[kCharWeight64 + 1] << 8)) == 4200);
    // base Con tracks Con.
    assert(m.raw[kCharBaseCon60] == 16);
    // base stat: prof 5 base-table 3, (level-1)=3 divides 3 -> -10.  speed:
    // prof 5 speed-table 5, level 4 does not divide 5 -> unchanged.
    assert(m.raw[kCharBase1c] == 90);
    assert(m.raw[kCharSpeed56] == 1);
}

static void test_recompute_high_level() {
    // New owner fixture (saves/dng01-Joanna-f969c0ed.sav): a party with level
    // 11-12 casters, validating the magic-max profession x level table + the
    // Wisdom/Intelligence bonuses well beyond the earlier level<=4 fixtures.
    // A single recompute reproduces only the ABSOLUTE fields (magic max +0x68,
    // weight max +0x64); speed (+0x56) and base stat (+0x1c) are cumulative
    // per-level nudges, so they are not asserted here.
    SaveGame g = load_save("saves/dng01-Joanna-f969c0ed.sav");
    if (g.chars.size() < 6) { printf("char_test: skip recompute_high_level (no fixture)\n"); return; }
    int checked = 0;
    for (auto& ch : g.chars) {
        uint8_t* r = ch.raw.data();
        if (r[0] == 0) continue;      // empty slot
        if (r[0x17] < 2) continue;    // level 1 = creation value, not this routine
        SaveChar t = ch;
        recompute_derived_stats(t);
        uint8_t* tr = t.raw.data();
        uint16_t got_w = tr[kCharWeight64] | (tr[kCharWeight64 + 1] << 8);
        uint16_t want_w = r[kCharWeight64] | (r[kCharWeight64 + 1] << 8);
        assert(tr[kCharMagMax68] == r[kCharMagMax68]);  // magic max reproduces
        assert(got_w == want_w);                        // weight max reproduces
        checked++;
    }
    assert(checked >= 3);  // Joanna (lvl 12), Skol (lvl 11), Elzndra (lvl 2)
}

static void test_training_cost() {
    // DOSBox-measured House-of-Trades fee by profession (level-independent);
    // see docs/notes-maintainer-state.md.
    static const uint16_t want[12] = {
        2000, 2000, 1500, 1500, 2000, 2250,
        2250, 2250, 2250, 2000, 1500, 1500};
    for (uint8_t p = 0; p < 12; p++) assert(training_cost(p) == want[p]);
    assert(training_cost(12) == 0);  // out of range
}

static void test_training_model() {
    // training_xp_needed = training_cost(prof) * 2^(level-1)  (image 0x8A20)
    assert(training_xp_needed(0, 1) == 2000);
    assert(training_xp_needed(0, 3) == 8000);    // 2000 * 4
    assert(training_xp_needed(5, 3) == 9000);    // 2250 * 4
    assert(training_xp_needed(10, 4) == 12000);  // 1500 * 8
    assert(training_xp_needed(0, 0) == 0);       // guard
    // train_character: XP gate (not deducted) then flat gold fee from the payer.
    auto set_dword = [](std::array<uint8_t, 410>& r, int off, uint32_t v) {
        for (int n = 0; n < 4; n++) r[off + n] = (uint8_t)(v >> (8 * n));
    };
    auto gold_of = [](const SaveChar& c) {
        return (uint32_t)c.raw[kCharGold72] | ((uint32_t)c.raw[kCharGold72 + 1] << 8) |
               ((uint32_t)c.raw[kCharGold72 + 2] << 16) |
               ((uint32_t)c.raw[kCharGold72 + 3] << 24);
    };
    SaveGame sg;
    sg.chars.resize(2);
    SaveChar& a = sg.chars[0];
    a.present = 1;
    a.raw[kCharProf1b] = 0;   // prof 0 -> cost 2000
    a.raw[0x17] = 3;          // level 3 -> need 8000
    a.raw[kCharHpMax20] = 0x40;
    SaveChar& p = sg.chars[1];
    p.present = 1;
    set_dword(p.raw, kCharGold72, 5000);

    // XP short: 7999 < 8000 -> refused, nothing changes.
    set_dword(a.raw, kCharExp6c, 7999);
    TrainResult r1 = train_character(sg, 0, 1, 5);
    assert(!r1.ok && r1.xp_short && !r1.gold_short);
    assert(a.raw[0x17] == 3);             // level unchanged
    assert(gold_of(p) == 5000);           // payer unchanged
    assert(r1.xp_needed == 8000 && r1.xp_have == 7999);

    // XP ok but payer gold short: expensive prof ($2250) vs 1000 available.
    SaveChar& c2 = sg.chars[0];
    c2.raw[kCharProf1b] = 5;              // cost 2250
    set_dword(c2.raw, kCharExp6c, 100000);
    set_dword(sg.chars[1].raw, kCharGold72, 1000);
    TrainResult r2 = train_character(sg, 0, 1, 5);
    assert(!r2.ok && !r2.xp_short && r2.gold_short);
    assert(c2.raw[0x17] == 3);
    assert(gold_of(sg.chars[1]) == 1000);

    // XP + gold ok: trains, payer charged the flat fee, XP NOT deducted.
    c2.raw[kCharProf1b] = 0;              // cost 2000
    set_dword(c2.raw, kCharExp6c, 9000);  // >= 8000
    set_dword(sg.chars[1].raw, kCharGold72, 5000);
    TrainResult r3 = train_character(sg, 0, 1, 5);
    assert(r3.ok && !r3.xp_short && !r3.gold_short);
    assert(c2.raw[0x17] == 4);            // leveled up
    assert(gold_of(sg.chars[1]) == 3000); // 5000 - 2000
    uint32_t xp_after = (uint32_t)c2.raw[kCharExp6c] |
                        ((uint32_t)c2.raw[kCharExp6c + 1] << 8) |
                        ((uint32_t)c2.raw[kCharExp6c + 2] << 16) |
                        ((uint32_t)c2.raw[kCharExp6c + 3] << 24);
    assert(xp_after == 9000);             // experience not spent
}

static void test_learn_spells() {
    // House-of-Trades learn-magic effect (image 0x9B7C..0x9CFD).  HEALER
    // (prof 10 -> school 4, base 100); emulator: learned 0, capacity 4 ->
    // "4 new spells 60$", fills slots 100..103, +0x6a = 4, +0x2b++.
    SaveChar c{};
    c.raw[kCharProf1b] = 10;
    c.raw[kCharFlag6a] = 0;
    assert(learn_cost(4, 0) == 60);
    assert(learn_cost(4, 4) == 0);
    assert(learn_spells(c, 4));
    assert(c.raw[kCharFlag6a] == 4);
    for (int s = 0; s < 4; s++) {
        int idx = 100 + s;
        assert(c.raw[kCharSkill142 + 2 * s] == idx);
        const SpellRecord* sp = spell_by_index(idx);
        assert(sp && c.raw[kCharSkill142 + 2 * s + 1] == sp->data[9]);
    }
    assert(c.raw[0x2b] == 1);   // success stat bumped from 0
    // A non-caster (warrior prof 0) has no school -> nothing learned.
    SaveChar w{};
    w.raw[kCharProf1b] = 0;
    assert(!learn_spells(w, 4));
    assert(w.raw[kCharFlag6a] == 0);
}

static void test_spell_capacity() {
    // spell_capacity (image 0x2A6C6): cap = max(1, kCap[class]*min(15,level+adj)/15),
    // class from the cs:0x9488 jump table, kCap {32,26,21,20,18,10,14} (DGROUP 0xc0f).
    SaveChar c{};
    c.raw[kCharProf1b] = 10; c.raw[0x17] = 4;   // HEALER lvl4 -> class4 (18)
    assert(spell_capacity(c) == 4);             // 18*4/15 == 4 (emulator: 4 spells)
    c.raw[kCharProf1b] = 7;  c.raw[0x17] = 2;   // MAGICIAN lvl2 -> class0 (32)
    assert(spell_capacity(c) == 4);             // 32*2/15 == 4
    c.raw[kCharProf1b] = 10; c.raw[0x17] = 15;
    assert(spell_capacity(c) == 18);            // 18*15/15
    c.raw[kCharProf1b] = 0;  c.raw[0x17] = 10;  // WARRIOR -> no class
    assert(spell_capacity(c) == 0);
    c.raw[kCharProf1b] = 4;  c.raw[0x17] = 4;   // prof4: level-5 < 0 -> 0
    assert(spell_capacity(c) == 0);
    c.raw[kCharProf1b] = 4;  c.raw[0x17] = 10;  // prof4: level10-5=5, 21*5/15 == 7
    assert(spell_capacity(c) == 7);
    c.raw[kCharProf1b] = 9;  c.raw[0x17] = 5;   // prof9: level5-3=2, 20*2/15 == 2
    assert(spell_capacity(c) == 2);
}

static void test_learn_magic_gate() {
    // Gate (image 0x8C33..0x8D3C): prof 3/4 OR item 40 in the bag, AND learned
    // (+0x6a) < spell_capacity.
    SaveChar p{};
    p.raw[kCharProf1b] = 3; p.raw[0x17] = 4;       // Paladin -> spellbook ok
    assert(learn_magic_gate(p) == LearnGate::Ok);   // cap 10*4/15=2, learned 0<2
    p.raw[kCharFlag6a] = 2;                         // learned 2 == cap
    assert(learn_magic_gate(p) == LearnGate::NoCapacity);
    SaveChar m{};
    m.raw[kCharProf1b] = 10; m.raw[0x17] = 4;       // HEALER, no items
    assert(learn_magic_gate(m) == LearnGate::NoSpellbook);
    m.raw[kCharInvUsed6b] = 1; m.raw[kCharInv82] = 40;  // carry item 40
    assert(learn_magic_gate(m) == LearnGate::Ok);   // cap 18*4/15=4, learned 0<4
}

int main(int argc, char** argv) {
    synthetic_spec();
    synthetic_rost_checksum();
    test_give_item();
    test_remove_sell();
    test_world_tick();
    test_combine_item();
    test_use_artefact();
    test_use_scroll();
    test_use_special();
    test_recruit_join();
    test_is_nsc();
    test_equip_item();
    test_learn_language();
    test_rest_effect();
    test_temple_heal();
    test_temple_revive();
    test_bank();
    test_joint_deposit();
    test_buy_item();
    test_repair();
    test_sell_price();
    test_use_item();
    test_apply_spell_effect();
    test_spell_slots();
    test_spell_slot_helpers();
    test_consume_spell_slot();
    test_spell_memorisation();
    test_learn_spells();
    test_spell_capacity();
    test_learn_magic_gate();
    test_level_up();
    test_recompute_high_level();
    test_training_cost();
    test_training_model();
    synthetic_rost_load();

    // --dump-spec prints the decoded tables (for eyeballing / the front-end).
    if (argc > 1 && std::string(argv[1]) == "--dump-spec") {
        for (int n = 0; n <= 7; n++) {
            char p[64];
            snprintf(p, sizeof p, "game/SYST/SPEC%d", n);
            SpecTable t = load_spec(p);
            if (t.ok) {
                char label[64];
                snprintf(label, sizeof label, "SYST/SPEC%d", n);
                dump_spec(stdout, t, label);
            }
        }
        return 0;
    }

    if (argc > 1 && std::string(argv[1]) == "--dump-items") {
        dump_items(stdout);
        return 0;
    }

    // --dump-char [FILE] prints decoded character sheets from a save (default
    // game/GAMES/GAME1) or a ROST file.
    if (argc > 1 && std::string(argv[1]) == "--dump-char") {
        const char* path = argc > 2 ? argv[2] : "game/GAMES/GAME1";
        std::string p(path);
        if (p.find("ROST") != std::string::npos) {
            auto ro = load_rost(p);
            for (size_t i = 0; i < ro.size(); i++)
                print_char(stdout, decode_char(ro[i].raw.data()), i);
        } else {
            SaveGame sv = load_save(p);
            for (size_t i = 0; i < sv.chars.size(); i++)
                print_char(stdout, decode_char(sv.chars[i].raw.data()), i);
        }
        return 0;
    }

    int rc = real_data();
    if (rc == 0) printf("char_test: ok\n");
    return rc;
}
