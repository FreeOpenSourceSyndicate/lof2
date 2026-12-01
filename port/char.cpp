#include "char.h"

#include <cstdio>
#include <cstring>

#include "combat.h"
#include "data.h"

namespace lofport {

#include "char_items.inc"
#include "char_spells.inc"
#include "char_magic.inc"
#include "char_names.inc"

namespace {

std::vector<uint8_t> read_file(const std::string& path) {
    std::vector<uint8_t> v;
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return v;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > 0) {
        v.resize(n);
        if (fread(v.data(), 1, n, f) != (size_t)n) v.clear();
    }
    fclose(f);
    return v;
}

uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t* p) {
    return (uint32_t)(p[0] | (p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24));
}

// Read a NUL-terminated string from `p`, at most `limit` bytes.
std::string cstr(const uint8_t* p, size_t limit) {
    size_t l = 0;
    while (l < limit && p[l]) l++;
    return std::string((const char*)p, l);
}

}  // namespace

// Case-insensitive keyword compare, matching the engine's folding at 0x1BE9F.
// The engine consults a case table and subtracts 0x20 from characters marked as
// lower case; the shipped keywords are all ASCII, so a plain tolower on ASCII is
// equivalent.  The comparison walks both strings to their NUL and requires equal
// length, exactly as 0x1BE70 does.
bool keyword_matches(const std::string& keyword, const std::string& answer) {
    if (keyword.empty()) return false;
    size_t i = 0;
    for (; i < keyword.size() && i < answer.size(); i++) {
        unsigned char a = (unsigned char)keyword[i];
        unsigned char b = (unsigned char)answer[i];
        if (a >= 'a' && a <= 'z') a = (unsigned char)(a - 0x20);
        if (b >= 'a' && b <= 'z') b = (unsigned char)(b - 0x20);
        if (a != b) return false;
    }
    return i == keyword.size() && i == answer.size();
}

DoorTarget door_target(const SpecRecord& r) {
    DoorTarget t;
    t.location = r.counter;
    t.map = (int)(int16_t)r.arg_e6;
    t.cell = r.arg_e8;
    t.pending = true;
    return t;
}

bool CoffinLatch::visit(uint16_t type) {
    if (type != 16) return false;
    if (armed) {
        armed = false;
        return true;
    }
    armed = true;
    return false;
}

AnswerEffect classify_answer(const SpecRecord& r, const std::string& answer) {
    if (r.keyword.empty()) return AnswerEffect::NoAnswerWanted;
    return keyword_matches(r.keyword, answer) ? AnswerEffect::Match
                                             : AnswerEffect::Mismatch;
}

bool answer_prints_outcome(const SpecRecord& r, AnswerEffect effect) {
    if (effect == AnswerEffect::NoAnswerWanted) return false;
    // Both branches gate on `+0x4b == 0` and then on `+0x0e != 0`.
    return r.flag_4b == 0 && !r.text_a.empty();
}

bool answer_fires_effect(AnswerEffect effect) {
    // A record with no keyword jumps straight to the type switch
    // (0x209CE: jmp 0x20AB8), so its effect fires unconditionally; only a
    // wrong answer suppresses it.
    return effect != AnswerEffect::Mismatch;
}

bool parse_spec(const std::vector<uint8_t>& data, SpecTable& out) {
    out = SpecTable{};
    if (data.empty()) return false;
    const size_t count = data[0];
    if (data.size() < 1 + count * kSpecRecordSize) return false;

    out.declared_count = (uint8_t)count;
    out.records.reserve(count);
    for (size_t i = 0; i < count; i++) {
        const uint8_t* r = data.data() + 1 + i * kSpecRecordSize;
        SpecRecord rec;
        std::memcpy(rec.raw.data(), r, kSpecRecordSize);

        rec.keyword = cstr(r + 0x00, 0x0e);
        rec.text_a = cstr(r + 0x0e, 0x4a - 0x0e);
        rec.text_b = cstr(r + 0x50, 0xc6 - 0x50);

        rec.flag_4b = r[0x4b];
        rec.arg_4c = rd16(r + 0x4c);
        rec.arg_4e = (int16_t)rd16(r + 0x4e);
        rec.index_c9 = r[0xc9];
        for (int i = 0; i < 4; i++) rec.args[i] = rd16(r + 0xda + 2 * i);
        rec.arg_da = rec.args[0];
        rec.type = (SpecType)rd16(r + 0xe2);
        rec.counter = rd16(r + 0xe4);
        rec.arg_e6 = rd16(r + 0xe6);
        rec.arg_e8 = rd16(r + 0xe8);
        rec.class_eb = r[0xeb];

        out.records.push_back(std::move(rec));
    }
    out.ok = true;
    return true;
}

SpecTable load_spec(const std::string& path) {
    SpecTable t;
    parse_spec(read_file(path), t);
    return t;
}

uint32_t rost_record_checksum(const uint8_t* rec410) {
    // Alternating ADD (even index) / XOR (odd index) fold seeded with 1; NUL
    // bytes count as 1.  See docs/notes-maintainer-rost.md (asm 0x1BF18).
    uint32_t acc = 1;
    for (size_t i = 0; i < 410; i++) {
        uint32_t c = rec410[i] ? rec410[i] : 1;
        acc = (i % 2 == 0) ? (acc + c) : (acc ^ c);
    }
    return acc;
}

std::vector<RostRecord> load_rost(const std::string& path) {
    std::vector<RostRecord> out;
    std::vector<uint8_t> d = read_file(path);
    if (d.empty()) return out;
    const size_t count = d[0];
    if (d.size() < 1 + count * kRostRecordSize) return out;
    out.reserve(count);
    for (size_t i = 0; i < count; i++) {
        const uint8_t* r = d.data() + 1 + i * kRostRecordSize;
        RostRecord rec;
        std::memcpy(rec.raw.data(), r, kRostRecordSize);
        rec.present = r[0x00];
        rec.name = cstr(r + 0x01, 14);
        rec.tail = (uint32_t)r[410] | ((uint32_t)r[411] << 8) |
                   ((uint32_t)r[412] << 16) | ((uint32_t)r[413] << 24);
        rec.intact = (rec.tail == rost_record_checksum(rec.raw.data()));
        out.push_back(std::move(rec));
    }
    return out;
}

SaveGame load_save(const std::string& path) {
    SaveGame g;
    std::vector<uint8_t> d = read_file(path);
    if (d.size() < kSaveHeaderSize) return g;
    std::memcpy(g.header, d.data(), kSaveHeaderSize);
    g.ok = std::memcmp(g.header, kSaveMagic, 4) == 0;
    if (!g.ok) return g;
    if (d.size() > kSaveLocOnes) g.loc_ones = d[kSaveLocOnes];
    if (d.size() > kSaveLocTens) g.loc_tens = d[kSaveLocTens];
    if (d.size() > kSavePartyPos + 1) {
        g.party_pos = (uint16_t)((uint16_t)d[kSavePartyPos] |
                                 ((uint16_t)d[kSavePartyPos + 1] << 8));
        // A cell index past the 36x36 grid cannot be a position; treat it as
        // absent so the caller falls back to the level's entry cell.
        if (g.party_pos >= 36 * 36) g.party_pos = kSavePartyPosInvalid;
    }
    if (d.size() > kSaveFacing) g.facing = d[kSaveFacing];
    // Both fields are dwords in the save: the loader copies 0x9b6 -> global
    // 0x3b0c and 0x9ba -> global 0x3b10 (image 0x1ca00 / 0x1ca1a, two 16-bit
    // moves each).  The status box indexes the tables by the low word.
    if (d.size() > kSaveTimeOfDay + 3) {
        uint32_t t = (uint32_t)d[kSaveTimeOfDay] |
                     ((uint32_t)d[kSaveTimeOfDay + 1] << 8) |
                     ((uint32_t)d[kSaveTimeOfDay + 2] << 16) |
                     ((uint32_t)d[kSaveTimeOfDay + 3] << 24);
        g.time_of_day = (int)t;
    }
    if (d.size() > kSaveMorale + 3) {
        uint32_t m = (uint32_t)d[kSaveMorale] |
                     ((uint32_t)d[kSaveMorale + 1] << 8) |
                     ((uint32_t)d[kSaveMorale + 2] << 16) |
                     ((uint32_t)d[kSaveMorale + 3] << 24);
        g.morale = (int)m;
    }
    // Exactly six records; the world state begins where they end, so parsing to
    // EOF would swallow it (see the layout comment in the header).
    size_t n = std::min(kSaveCharCount, (d.size() - kSaveHeaderSize) / 410);
    for (size_t i = 0; i < n; i++) {
        const uint8_t* r = d.data() + kSaveHeaderSize + i * 410;
        SaveChar c;
        std::memcpy(c.raw.data(), r, 410);
        c.present = r[0];
        c.profession = r[0x1b];
        c.panel_stat = r[0x1e];
        std::string nm;
        for (int k = 1; k < 15 && r[k]; k++) nm.push_back((char)r[k]);
        c.name = std::move(nm);
        g.chars.push_back(std::move(c));
    }
    if (d.size() > kSaveCharsEnd) {
        size_t end = std::min(d.size(), kSaveChecksum);
        g.world.assign(d.begin() + kSaveCharsEnd, d.begin() + end);
    }
    if (d.size() > kSaveMap)
        g.map.assign(d.begin() + kSaveMap, d.end());
    g.sealed = save_checksum_ok(d);
    return g;
}

uint32_t save_checksum(const uint8_t* data, size_t len) {
    // Identical fold to the ROST record trailer: seed 1, add on even index, xor
    // on odd, NUL counted as 1.
    uint32_t acc = 1;
    for (size_t i = 0; i < len; i++) {
        uint32_t c = data[i] ? data[i] : 1;
        acc = (i % 2 == 0) ? (acc + c) : (acc ^ c);
    }
    return acc;
}

std::vector<uint8_t> build_save(const SaveGame& g) {
    std::vector<uint8_t> out(kSaveSize, 0);
    std::memcpy(out.data(), g.header, kSaveHeaderSize);
    // Records: only the slots the caller actually holds.  A short party leaves
    // the remaining slots zeroed, which is what an empty slot looks like.
    for (size_t i = 0; i < g.chars.size() && i < kSaveCharCount; i++)
        std::memcpy(out.data() + kSaveHeaderSize + i * 410,
                    g.chars[i].raw.data(), 410);
    // World state, then the per-cell array, copied verbatim from the load.
    for (size_t i = 0; i < g.world.size() && kSaveCharsEnd + i < kSaveChecksum; i++)
        out[kSaveCharsEnd + i] = g.world[i];
    for (size_t i = 0; i < g.map.size() && kSaveMap + i < kSaveSize; i++)
        out[kSaveMap + i] = g.map[i];
    // Re-seal: the engine rejects a save whose trailer does not fold correctly.
    uint32_t sum = save_checksum(out.data(), kSaveChecksum);
    for (int i = 0; i < 4; i++)
        out[kSaveChecksum + i] = (uint8_t)((sum >> (8 * i)) & 0xff);
    return out;
}

bool save_checksum_ok(const std::vector<uint8_t>& bytes) {
    if (bytes.size() < kSaveChecksum + 4) return false;
    uint32_t stored = (uint32_t)bytes[kSaveChecksum] |
                      ((uint32_t)bytes[kSaveChecksum + 1] << 8) |
                      ((uint32_t)bytes[kSaveChecksum + 2] << 16) |
                      ((uint32_t)bytes[kSaveChecksum + 3] << 24);
    return stored == save_checksum(bytes.data(), kSaveChecksum);
}

bool write_save_file(const std::string& path, const std::vector<uint8_t>& bytes) {
    if (bytes.size() != kSaveSize) return false;
    if (!save_checksum_ok(bytes)) return false;   // never write an unsealed save
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    size_t n = std::fwrite(bytes.data(), 1, bytes.size(), f);
    return std::fclose(f) == 0 && n == bytes.size();
}

// Offset of a world-state field inside SaveGame::world.
static size_t world_off(size_t file_off) { return file_off - kSaveCharsEnd; }

void save_set_party(SaveGame& g, uint16_t cell, uint8_t facing) {
    g.party_pos = cell;
    g.facing = facing;
    if (g.world.size() > world_off(kSaveFacing)) {
        g.world[world_off(kSavePartyPos)] = (uint8_t)(cell & 0xff);
        g.world[world_off(kSavePartyPos) + 1] = (uint8_t)(cell >> 8);
        g.world[world_off(kSaveFacing)] = facing;
    }
}

void save_set_location(SaveGame& g, uint8_t tens, uint8_t ones) {
    g.loc_tens = tens;
    g.loc_ones = ones;
    if (g.world.size() > world_off(kSaveLocTens)) {
        g.world[world_off(kSaveLocOnes)] = ones;
        g.world[world_off(kSaveLocTens)] = tens;
    }
}

int give_item(SaveChar& c, int item_index) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it) return -1;
    int slot = -1;
    for (int i = 0; i < (int)kCharInvCount; ++i) {
        if (c.raw[kCharInv82 + i * 4] == 0) { slot = i; break; }
    }
    if (slot < 0) return -1;
    uint8_t* p = &c.raw[kCharInv82 + slot * 4];
    p[0] = (uint8_t)item_index;   // item index (image 0x6a4d)
    p[2] = it->charges;           // charges from item +0x13 (0x6a8e / 0x6ae2)
    p[3] = 100;                   // condition = 0x64 (0x6aad)
    c.raw[kCharInvUsed6b] += 1;   // used-slot count (0x6c2a)
    // Refresh the carried total the way the post-add recompute does.
    CharSheet sh = decode_char(c.raw.data());
    uint16_t w = (uint16_t)(weight_base(sh) + carried_item_weight(sh));
    c.raw[kCharWeight66]     = (uint8_t)(w & 0xff);
    c.raw[kCharWeight66 + 1] = (uint8_t)(w >> 8);
    return slot;
}

bool is_nsc(const SaveChar& c) { return c.raw[0x1b] == 12; }

bool equip_item(SaveChar& c, int slot_index, bool equip) {
    if (slot_index < 0 || slot_index >= 48) return false;
    if (is_nsc(c)) return false;
    int base = kCharInv82 + slot_index * 4;
    if (c.raw[base] == 0) return false;  // empty slot
    c.raw[base + 1] = equip ? 1 : 0;
    return true;
}

bool recruit_join(SaveGame& g, const SnsRecord& rec, CombatRng* rng) {
    CombatRng local;
    CombatRng& R = rng ? *rng : local;
    auto S = [&](int i) -> int { return (i >= 0 && i < 40) ? rec.stats[i] : 0; };
    for (SaveChar& c : g.chars) {
        if (c.present) continue;                 // first empty slot (present == 0)
        c.raw.fill(0);                           // 0x1D9C3 memset the whole slot
        std::string n = rec.singular.substr(0, 10);   // 0x1D9D6 copy the name (10 bytes)
        std::memcpy(c.raw.data() + 1, n.data(), n.size());
        const int half = S(6) / 2;               // HP roll, re-rolled while < half
        int hp = R.below(S(6)) + 1;
        for (int k = 0; k < 256 && hp < half; k++) hp = R.below(S(6)) + 1;
        if (hp < 1) hp = 1;
        auto w8 = [&](int o, int v) { c.raw[o] = (uint8_t)v; };
        auto w16 = [&](int o, int v) {
            c.raw[o] = (uint8_t)(v & 0xff); c.raw[o + 1] = (uint8_t)((v >> 8) & 0xff);
        };
        w8(0x18, S(0x26));
        w8(0x1b, 12);
        w8(0x1c, S(8));
        w8(0x1d, 100 - S(7));
        w8(0x1e, 100 - S(7));
        w16(0x14, S(0x14));
        // HP recompute: GAME4 Siegurd's max/cur HP is 72 = +0x1c (stats[8]=65)
        // + the HP roll (7).  The recruit init itself stores only the roll; a
        // recompute pass adds +0x1c.  The +0x20 has no other direct store in the
        // image besides the init and the level-up, so this pass is not statically
        // confirmed -- see GUESSWORK G-019.
        int full_hp = S(8) + hp;
        w16(0x20, full_hp);
        w16(0x22, full_hp);
        w16(0x4e, 100);
        w16(0x50, 0);
        w8(0x56, S(0x10));
        w16(0x64, 0x1324);
        w8(0x70, R.below(5) + 1);
        c.raw[0] = 1;                            // present (0x1DCB3)
        c.present = 1;
        c.name = n;
        c.profession = 12;
        c.panel_stat = S(8);
        return true;
    }
    return false;
}

bool combine_item(SaveChar& c, int slot) {
    if (slot < 0 || slot >= (int)kCharInvCount) return false;
    uint8_t* pa = &c.raw[kCharInv82 + slot * 4];
    int a_idx = pa[0];
    if (a_idx == 0) return false;
    const ItemRecord* a = item_by_index(a_idx);
    if (!a || (a->effect != 15 && a->effect != 40)) return false;
    int b_idx = a->f5;
    if (b_idx < 1) return false;
    int bslot = -1;
    for (int i = 0; i < (int)kCharInvCount; ++i) {
        if (i == slot) continue;
        if (c.raw[kCharInv82 + i * 4] == (uint8_t)b_idx) { bslot = i; break; }
    }
    if (bslot < 0) return false;  // partner not carried
    int c_idx = (a_idx > b_idx ? a_idx : b_idx) + 1;
    if (!item_by_index(c_idx)) return false;
    for (int k = 0; k < 4; ++k) {
        c.raw[kCharInv82 + slot * 4 + k] = 0;
        c.raw[kCharInv82 + bslot * 4 + k] = 0;
    }
    c.raw[kCharInvUsed6b] -= 2;
    give_item(c, c_idx);
    return true;
}

static uint16_t rd16(const uint8_t* r, int off) {
    return (uint16_t)(r[off] | (r[off + 1] << 8));
}
static void wr16(uint8_t* r, int off, uint16_t v) {
    r[off] = (uint8_t)(v & 0xff);
    r[off + 1] = (uint8_t)(v >> 8);
}
static uint32_t rd32(const uint8_t* r, int off) {
    return (uint32_t)r[off] | ((uint32_t)r[off + 1] << 8) |
           ((uint32_t)r[off + 2] << 16) | ((uint32_t)r[off + 3] << 24);
}
static void wr32(uint8_t* r, int off, uint32_t v) {
    r[off] = (uint8_t)(v & 0xff);
    r[off + 1] = (uint8_t)((v >> 8) & 0xff);
    r[off + 2] = (uint8_t)((v >> 16) & 0xff);
    r[off + 3] = (uint8_t)((v >> 24) & 0xff);
}

static void refresh_carried_weight(SaveChar& c) {
    CharSheet sh = decode_char(c.raw.data());
    uint16_t w = (uint16_t)(weight_base(sh) + carried_item_weight(sh));
    c.raw[kCharWeight66]     = (uint8_t)(w & 0xff);
    c.raw[kCharWeight66 + 1] = (uint8_t)(w >> 8);
}

bool remove_item(SaveChar& c, int slot) {
    if (slot < 0 || slot >= (int)kCharInvCount) return false;
    if (c.raw[kCharInv82 + slot * 4] == 0) return false;   // empty slot
    if (c.raw[kCharInvUsed6b] > 0) c.raw[kCharInvUsed6b] -= 1;
    // image 0x212f:0x7b6e: shift every later 4-byte slot down one, clear last.
    for (int i = slot; i < (int)kCharInvCount - 1; ++i) {
        uint8_t* cur = &c.raw[kCharInv82 + i * 4];
        uint8_t* nxt = &c.raw[kCharInv82 + (i + 1) * 4];
        for (int k = 0; k < 4; ++k) cur[k] = nxt[k];
    }
    uint8_t* last = &c.raw[kCharInv82 + (kCharInvCount - 1) * 4];
    for (int k = 0; k < 4; ++k) last[k] = 0;
    refresh_carried_weight(c);
    return true;
}

bool sell_item(SaveChar& c, int slot, uint32_t price) {
    if (slot < 0 || slot >= (int)kCharInvCount) return false;
    if (c.raw[kCharInv82 + slot * 4] == 0) return false;
    // image 0x611A: gold dword (+0x72) += price, then remove + compact (0x6145).
    wr32(c.raw.data(), kCharGold72, rd32(c.raw.data(), kCharGold72) + price);
    remove_item(c, slot);   // refreshes carried weight (gold adds weight too)
    return true;
}

int sell_price(int item_index, int condition) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it) return 0;
    int price = it->price < 0 ? 0 : it->price;
    if (condition < 0) condition = 0;
    if (condition > 100) condition = 100;
    // Image 0x5C24..0x5CA3: the shop's credited gold is the condition-adjusted
    // value `price*condition/100 - price/25`, floored to 1.  Verified against
    // the emulator (sell screen): Leather armour (price 15, condition 100%)
    // offers exactly 15 gold (15 - 15/25 = 15).  The haggle/random term in the
    // routine only drives a display variant, not the gold credited (0x611A).
    int v = (price * condition) / 100 - price / 25;
    return v < 1 ? 1 : v;
}

int rest_cost(const SaveGame& g, bool with_rations) {
    int members = 0;
    long sum = 0;
    for (const SaveChar& c : g.chars) {
        if (c.raw[0] == 0) continue;
        // (wmax - wcur) is an unsigned 16-bit divide in the engine (0x827b).
        uint16_t spare = (uint16_t)((uint16_t)(rd16(c.raw.data(), kCharWeight64) -
                                               rd16(c.raw.data(), kCharWeight66)) / 10);
        if (spare > 14) spare = 14;
        sum += spare;
        members++;
    }
    int cost = 2 * members;
    if (with_rations) cost += (int)(3 * sum);
    return cost;
}

bool pay_gold(SaveChar& c, int cost) {
    if (cost < 0) cost = 0;
    uint32_t gold = (uint32_t)c.raw[kCharGold72]
                  | ((uint32_t)c.raw[kCharGold72 + 1] << 8)
                  | ((uint32_t)c.raw[kCharGold72 + 2] << 16)
                  | ((uint32_t)c.raw[kCharGold72 + 3] << 24);
    if (gold < (uint32_t)cost) return false;
    gold -= (uint32_t)cost;
    c.raw[kCharGold72]     = (uint8_t)(gold & 0xff);
    c.raw[kCharGold72 + 1] = (uint8_t)((gold >> 8) & 0xff);
    c.raw[kCharGold72 + 2] = (uint8_t)((gold >> 16) & 0xff);
    c.raw[kCharGold72 + 3] = (uint8_t)((gold >> 24) & 0xff);
    // Gold weighs 0.1 lb each, so refresh the carried total (+0x66).
    CharSheet sh = decode_char(c.raw.data());
    uint16_t w = (uint16_t)(weight_base(sh) + carried_item_weight(sh));
    wr16(c.raw.data(), kCharWeight66, w);
    return true;
}

void rest_party(SaveGame& g, bool with_rations) {
    for (SaveChar& c : g.chars) {
        if (c.raw[0] == 0) continue;
        uint8_t* r = c.raw.data();
        if ((int8_t)r[kCharOutOfAction49] > 0) {
            r[kCharOutOfAction49]--;
            if (r[kCharOutOfAction49] == 0) {
                r[kCharStatus1f] = 0;
                r[0x4b] = 0;
            }
        }
        if (with_rations) r[kCharRations70] = 14;
        if (r[kCharStatus1f] == 0) {
            int hp = rd16(r, kCharHpCur22);
            hp += 2 * r[kCharLevel17];
            if (r[kCharCon44] > 14) hp += r[kCharCon44] - 14;
            int hp_max = rd16(r, kCharHpMax20);
            if (hp > hp_max) hp = hp_max;
            wr16(r, kCharHpCur22, (uint16_t)hp);
        }
        if (r[kCharMagMax68] != 0 && r[kCharMagCur69] < r[kCharMagMax68]) {
            int gain = r[kCharMagMax68] >> 3;
            if (gain < 1) gain = 1;
            int cur = r[kCharMagCur69] + gain;
            if (cur > r[kCharMagMax68]) cur = r[kCharMagMax68];
            r[kCharMagCur69] = (uint8_t)cur;
        }
        // Spell memorisation (image 0x841E..0x8487): restore every spell slot's
        // cast count from the spell's data byte 9.
        refresh_spell_casts(c);
    }
    // Clock advance (image 0x871A..0x8725): the rest wakes the party in the
    // Early morning -- time-of-day phase = 2, sub-phase 0 ([0x3b0c]=2,[0x3b0e]=0).
    const int tidx = (int)kSaveTimeOfDay - (int)kSaveCharsEnd;
    if (tidx >= 0 && (size_t)(tidx + 4) <= g.world.size())
        wr32(g.world.data(), tidx, 2);
    g.time_of_day = 2;
}

void world_tick(SaveGame& g) {
    // Clock: advance the phase dword (save 0x9b6 == g.world[0x16]) by 1, wrap
    // past 7 back to 0 (image 0x25C01..0x25C24).
    const int idx = (int)kSaveTimeOfDay - (int)kSaveCharsEnd;   // 0x9b6 - 0x9a0
    uint32_t phase = 0;
    bool have_world = idx >= 0 && (size_t)(idx + 4) <= g.world.size();
    if (have_world) phase = rd32(g.world.data(), idx);
    else if (g.time_of_day >= 0) phase = (uint32_t)g.time_of_day;
    phase += 1;
    if (phase > 7) phase = 0;
    if (have_world) wr32(g.world.data(), idx, phase);
    g.time_of_day = (int)phase;

    // Per-member regen (image 0x25C34..0x25D30): timer +0x57 = 4, magic only —
    // HP is untouched (the HP-regen array is always zero in this path).
    for (SaveChar& c : g.chars) {
        if (c.raw[0] == 0) continue;
        uint8_t* r = c.raw.data();
        r[0x57] = 4;
        if (r[kCharMagMax68] != 0 && r[kCharMagCur69] < r[kCharMagMax68]) {
            int gain = r[kCharMagMax68] >> 3;
            if (gain < 1) gain = 1;
            int cur = r[kCharMagCur69] + gain;
            if (cur > r[kCharMagMax68]) cur = r[kCharMagMax68];
            r[kCharMagCur69] = (uint8_t)cur;
        }
    }
}

int temple_heal_cost(const SaveChar& c) {
    const uint8_t* r = c.raw.data();
    int missing = rd16(r, kCharHpMax20) - rd16(r, kCharHpCur22);
    if (missing <= 0) return 0;
    long cost = (long)missing * r[kCharLevel17] / 2;
    return cost < 1 ? 1 : (int)cost;
}

void temple_heal_apply(SaveChar& c) {
    uint8_t* r = c.raw.data();
    wr16(r, kCharHpCur22, rd16(r, kCharHpMax20));  // hp_cur = hp_max
    if (r[kCharStatus1f] != 0) {                    // cure condition (0xab41)
        r[kCharStatus1f] = 0;
        r[0x55] = 1;
    }
}

int temple_revive_cost(const SaveChar& c) {
    return (int)c.raw[kCharLevel17] * 300;
}

bool temple_revive(SaveChar& c, int roll) {
    uint8_t* r = c.raw.data();
    int con = r[kCharCon44];
    bool ok = con != 0 && con * 4 + 5 >= roll;
    if (ok) {
        if (con > 1) r[kCharCon44] = (uint8_t)(con - 1);
        r[kCharStatus1f] = 0;
        // XP boost (image 0xA983..0xA9E2, on the revive success path):
        //   boost = (Con_after * training_cost(prof) * 2^(level-1)) / +0x60
        // where prod = training_cost(prof) * 2^(level-1) is a 16-bit mul
        // (discarding the high word) and the outer product with Con is a full
        // 32-bit LXMUL, divided by the +0x60 byte.  prof_base == training_cost
        // (verified against the runtime table [0xaf68]:0xb7a).
        int level = r[kCharLevel17];
        uint32_t shift = (level >= 1 && level - 1 < 16) ? (1u << (level - 1)) : 0u;
        uint32_t prod = ((uint32_t)training_cost(r[kCharProf1b]) * shift) & 0xffffu;
        uint32_t c60 = r[kCharBaseCon60];
        if (c60 != 0) {
            uint32_t boost = ((uint32_t)r[kCharCon44] * prod) / c60;
            wr32(r, kCharExp6c, rd32(r, kCharExp6c) + boost);
        }
        if (rd16(r, kCharHpCur22) < 1) wr16(r, kCharHpCur22, 1);
    } else {
        wr16(r, kCharHpMax20, 0);
        wr16(r, kCharHpCur22, 0);
    }
    return ok;
}

bool bank_deposit(SaveChar& c, uint32_t amount) {
    uint8_t* r = c.raw.data();
    uint32_t gold = rd32(r, kCharGold72);
    if (gold < amount) return false;
    wr32(r, kCharGold72, gold - amount);
    wr32(r, kCharBank76, rd32(r, kCharBank76) + amount);
    CharSheet sh = decode_char(c.raw.data());
    wr16(r, kCharWeight66, (uint16_t)(weight_base(sh) + carried_item_weight(sh)));
    return true;
}

bool bank_withdraw(SaveChar& c, uint32_t amount) {
    uint8_t* r = c.raw.data();
    uint32_t bank = rd32(r, kCharBank76);
    if (bank < amount) return false;
    wr32(r, kCharBank76, bank - amount);
    wr32(r, kCharGold72, rd32(r, kCharGold72) + amount);
    CharSheet sh = decode_char(c.raw.data());
    wr16(r, kCharWeight66, (uint16_t)(weight_base(sh) + carried_item_weight(sh)));
    return true;
}

uint32_t char_gold(const SaveChar& c) { return rd32(c.raw.data(), kCharGold72); }
uint32_t char_bank(const SaveChar& c) { return rd32(c.raw.data(), kCharBank76); }

bool buy_item(SaveGame& g, int char_idx, int item_index, ShopData* shop) {
    if (char_idx < 0 || char_idx >= (int)g.chars.size() || g.chars[char_idx].present == 0)
        return false;
    const ItemRecord* it = item_by_index(item_index);
    if (!it) return false;
    if (shop && shop->ok && !shop->carries(item_index)) return false;
    int price = it->price < 0 ? 0 : it->price;
    SaveChar& c = g.chars[char_idx];
    if (!pay_gold(c, price)) return false;
    if (give_item(c, item_index) < 0) {
        uint8_t* r = c.raw.data();
        wr32(r, kCharGold72, rd32(r, kCharGold72) + (uint32_t)price);
        CharSheet sh = decode_char(c.raw.data());
        wr16(r, kCharWeight66, (uint16_t)(weight_base(sh) + carried_item_weight(sh)));
        return false;
    }
    if (shop && shop->ok && !shop->unlimited(item_index) && shop->stock[item_index - 1] > 0)
        shop->stock[item_index - 1]--;
    return true;
}

int repair_cost(int item_index, int condition) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it) return 0;
    int price = it->price < 0 ? 0 : it->price;
    if (condition < 0) condition = 0;
    if (condition > 100) condition = 100;
    // cost = price - (condition*price)/100 (image 0x624a: LXMUL cond*price, LDIV
    // by 100, then price - quotient).  cond*price <= 100*3800 fits in 32 bits.
    int wear = (condition * price) / 100;
    return price - wear;
}

bool repair_item(SaveGame& g, int char_idx, int slot, int payer_idx) {
    if (char_idx < 0 || char_idx >= (int)g.chars.size() || g.chars[char_idx].present == 0)
        return false;
    if (slot < 0 || slot >= (int)kCharInvCount) return false;
    SaveChar& c = g.chars[char_idx];
    uint8_t* p = &c.raw[kCharInv82 + slot * kCharInvStride];
    int item = p[0];
    if (item == 0) return false;
    const ItemRecord* it = item_by_index(item);
    if (!it) return false;
    if (it->spell != 0) return false;   // magic artefact: refused (0x4112)
    int cond = p[3];
    if (cond >= 100) return false;      // immaculate: nothing to repair (0x419e)
    int cost = repair_cost(item, cond);
    int payer = (payer_idx >= 0) ? payer_idx : char_idx;
    if (payer < 0 || payer >= (int)g.chars.size() || g.chars[payer].present == 0)
        return false;
    if (!pay_gold(g.chars[payer], cost)) return false;
    p[3] = 100;                         // restore durability (0x6378)
    return true;
}

std::string apply_spell_effect(SaveChar& t, const SpellRecord& sp) {
    uint8_t* r = t.raw.data();
    switch (sp.data[kSpellEffectByte]) {
    case 15: {  // heal = spell block byte 6, capped at hp_max (handler 0xf848)
        uint16_t hp = rd16(r, kCharHpCur22), mx = rd16(r, kCharHpMax20);
        uint32_t nh = (uint32_t)hp + (uint32_t)sp.data[6];
        if (nh > mx) nh = mx;
        wr16(r, kCharHpCur22, (uint16_t)nh);
        return "heals";
    }
    case 1: {  // drain: hp_max -= 5 (min 0), clamp hp_cur (handler 0xf5f2)
        int mx = (int)(int16_t)rd16(r, kCharHpMax20) - 5;
        if (mx < 0) mx = 0;
        wr16(r, kCharHpMax20, (uint16_t)mx);
        if ((int16_t)rd16(r, kCharHpCur22) > mx)
            wr16(r, kCharHpCur22, (uint16_t)mx);
        return "drains";
    }
    case 14:  // set the target's +0x12 word to 6 (handler 0xf7f6)
        wr16(r, 0x12, 6);
        return "affects";
    default:
        return "";
    }
}

std::vector<SpellSlot> spell_slots(const SaveChar& c) {
    std::vector<SpellSlot> out;
    for (int n = 0; n < 4; n++) {
        int idx = c.raw[kCharSkill142 + 2 * n];
        if (idx == 0) continue;
        out.push_back({n, idx, c.raw[kCharSkill142 + 2 * n + 1]});
    }
    return out;
}

int spell_index_at_slot(const SaveChar& c, int slot) {
    if (slot < 0 || slot > 3) return 0;
    return c.raw[kCharSkill142 + 2 * slot];
}

int spell_slot_of_index(const SaveChar& c, int spell_index) {
    if (spell_index == 0) return -1;
    for (int s = 0; s < 4; s++)
        if (c.raw[kCharSkill142 + 2 * s] == spell_index) return s;
    return -1;
}

SpellTargetKind spell_target_kind(int spell_index) {
    const SpellRecord* sp = spell_by_index(spell_index);
    if (!sp) return SpellTargetKind::Other;
    uint8_t f = sp->data[0];
    if (f & 0x02) return SpellTargetKind::Self;
    if (f & (0x01 | 0x04)) return SpellTargetKind::Target;
    if (f & 0x10) return SpellTargetKind::Self;
    return SpellTargetKind::Other;
}

void consume_spell_slot(SaveChar& c, int slot) {
    if (slot < 0 || slot > 3) return;
    int lo = kCharSkill142 + 2 * slot;
    if (c.raw[lo] == 0) return;             // empty slot: nothing to consume
    if (c.raw[lo + 1] > 0) c.raw[lo + 1]--;  // dec remaining casts
    if (c.raw[lo + 1] == 0) c.raw[lo] = 0;   // forgotten when exhausted
}

int spell_school(uint8_t profession) {
    switch (profession) {
    case 3:  return 5;
    case 5:  return 3;
    case 6:  return 2;
    case 7:  return 0;
    case 8:  return 1;
    case 10: return 4;
    default: return -1;   // warrior/other: no magic (prof > 11 also lands here)
    }
}

void refresh_spell_casts(SaveChar& c) {
    static const uint8_t kBase[7] = {1, 33, 59, 80, 100, 118, 127};
    uint8_t* r = c.raw.data();
    int school = spell_school(r[kCharProf1b]);
    if (school < 0) return;
    int n = r[kCharFlag6a];   // +0x6a: number of spell slots
    for (int s = 0; s < n && s < 4; s++) {
        const SpellRecord* sp = spell_by_index(kBase[school] + s);
        if (sp) r[kCharSkill142 + 2 * s + 1] = sp->data[9];
    }
}

int spell_capacity(const SaveChar& c) {
    // image 0x2A6C6.  prof -> capacity-class via the cs:0x9488 jump table
    // (image 0x2A778); class -> factor via DGROUP ds:0xc0f (image 0x3D42F, the
    // odd bytes interleaved with the school-base table at 0x3D42E).
    static const int8_t kClass[12] = {-1, -1, -1, 5, 2, 3, 2, 0, 1, 3, 4, -1};
    static const uint8_t kCap[7] = {32, 26, 21, 20, 18, 10, 14};
    int prof = c.raw[kCharProf1b];
    if (prof < 0 || prof >= 12) return 0;
    int cls = kClass[prof];
    if (cls < 0) return 0;
    int lvl = c.raw[0x17];                 // +0x17 level
    if (prof == 4) lvl -= 5;               // case 0x2A76C: level-5, clamp 10
    if (prof == 9) lvl -= 3;               // case 0x2A736: level-3, clamp 10
    if (lvl < 0) return 0;
    if ((prof == 4 || prof == 9) && lvl > 10) lvl = 10;
    if (lvl > 15) lvl = 15;
    int cap = kCap[cls] * lvl / 15;
    return cap == 0 ? 1 : cap;
}

LearnGate learn_magic_gate(const SaveChar& c) {
    int prof = c.raw[kCharProf1b];
    bool has_book = (prof == 3 || prof == 4);
    if (!has_book) {
        int used = c.raw[kCharInvUsed6b];
        for (int s = 0; s < used && s < (int)kCharInvCount; s++) {
            if (c.raw[kCharInv82 + s * kCharInvStride] == 40) { has_book = true; break; }
        }
    }
    if (!has_book) return LearnGate::NoSpellbook;
    if (c.raw[kCharFlag6a] >= spell_capacity(c)) return LearnGate::NoCapacity;
    return LearnGate::Ok;
}

bool learn_spells(SaveChar& c, int capacity) {
    static const uint8_t kBase[7] = {1, 33, 59, 80, 100, 118, 127};
    uint8_t* r = c.raw.data();
    int school = spell_school(r[kCharProf1b]);
    if (school < 0) return false;
    int learned = r[kCharFlag6a];                 // +0x6a: learned count
    if (capacity < learned) capacity = learned;
    for (int s = learned; s < capacity && s < 4; s++) {
        const SpellRecord* sp = spell_by_index(kBase[school] + s);
        if (!sp) continue;
        r[kCharSkill142 + 2 * s] = (uint8_t)(kBase[school] + s);  // spell index
        r[kCharSkill142 + 2 * s + 1] = sp->data[9];               // charges
    }
    r[kCharFlag6a] = (uint8_t)capacity;           // +0x6a = capacity (0x9BB7)
    if (r[0x2b] < 100) r[0x2b]++;                 // success stat +0x2b (0x9CD4)
    return true;
}

int learn_cost(int capacity, int learned) {
    int n = capacity - learned;
    return n > 0 ? n * 15 : 0;
}

void recompute_derived_stats(SaveChar& c) {
    uint8_t* r = c.raw.data();
    // Derived-stat recompute (image 0x96F7..0x9901), which the same routine runs
    // after the level/HP/skill gains.  Verified to reproduce every shipped
    // character's magic max (+0x68) and weight max (+0x64):
    //  - magic max (+0x68) = per-(profession,level) table magic_max[prof][level]
    //    (only for level < 16), +1 if Wisdom>15, +2 if Intelligence>15 (bonus
    //    only when the table value is non-zero);
    //  - magic cur (+0x69) = the magic max, then +1 if Wisdom>15 and +{1|2} if
    //    Intelligence>15 (2 when Int>18), mirroring the same bonuses onto the max;
    //  - weight max (+0x64) = Str*350 if Str<=15 else Str*100+3400;
    //  - base Con (+0x60) = max(+0x60, Con).
    static const uint8_t kMagicMax[12][16] = {
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},                     // 0
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},                     // 1
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},                     // 2
        {0,1,2,4,5,6,8,10,11,13,14,15,16,18,19,20},            // 3
        {0,0,0,0,0,0,1,1,2,2,2,2,2,2,2,2},                     // 4
        {0,1,2,3,4,5,6,7,9,10,11,12,13,15,16,17},              // 5
        {0,1,2,3,4,5,6,7,9,10,11,12,13,15,16,17},              // 6
        {0,1,2,4,5,6,8,10,11,13,14,15,16,18,19,20},            // 7
        {0,1,2,4,5,6,8,10,11,13,14,15,16,18,19,20},            // 8
        {0,0,0,1,1,2,2,3,3,4,4,5,5,5,5,5},                     // 9
        {0,1,2,4,5,6,8,10,11,13,14,15,16,18,19,20},            // 10
        {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0},                     // 11
    };
    int prof = r[kCharProf1b], new_level = r[0x17];
    int wis = r[kCharWis48], intel = r[kCharInt47];
    if (new_level < 16 && prof < 12) {
        int mm = kMagicMax[prof][new_level];
        if (mm != 0) {
            if (wis > 15) mm += 1;
            if (intel > 15) mm += 2;
        }
        r[kCharMagMax68] = (uint8_t)mm;
    }
    r[kCharMagCur69] = r[kCharMagMax68];
    if (wis > 15 && r[kCharMagMax68] != 0) { r[kCharMagCur69]++; r[kCharMagMax68]++; }
    int str = r[kCharStr45];
    int wmax = (str <= 15) ? str * 350 : str * 100 + 3400;
    wr16(r, kCharWeight64, (uint16_t)wmax);
    if (intel > 15 && r[kCharMagMax68] != 0) {
        int b = (intel > 18) ? 2 : 1;
        r[kCharMagCur69] += (uint8_t)b;
        r[kCharMagMax68] += (uint8_t)b;
    }
    if (r[kCharBaseCon60] < r[kCharCon44]) r[kCharBaseCon60] = r[kCharCon44];
    // Speed (+0x56) and base stat (+0x1c) nudges (image 0x991F..0x99A8), for PCs
    // (+0x10 == 0xFFFF).  Every shipped character's speed and +0x1c reproduce
    // from base 1 / base 100 with these: speed += 1 when the level divides the
    // profession's speed table; base stat -= 10 when (level-1) divides the
    // profession's base table (and level>1).  Captured tables [0xaf72]:0xc00 and
    // [0xaf74]:0xb6c.
    static const uint8_t kSpeedPerLevel[12] = {3, 3, 4, 4, 3, 5, 5, 5, 5, 3, 5, 4};
    static const uint8_t kBaseStatPerLevel[12] = {2, 2, 3, 3, 2, 3, 4, 4, 4, 2, 4, 2};
    if (rd16(r, 0x10) == 0xffff && prof < 12) {
        if (kSpeedPerLevel[prof] != 0 && new_level % kSpeedPerLevel[prof] == 0)
            r[kCharSpeed56]++;
        int lm1 = new_level - 1;
        if (lm1 != 0 && kBaseStatPerLevel[prof] != 0 &&
            lm1 % kBaseStatPerLevel[prof] == 0)
            r[kCharBase1c] -= 10;
    }
}

LevelUpResult level_up(SaveChar& c, int hp_gain, CombatRng* rng) {
    // The engine's training ability table: the nine ability names
    // ([0xaf6e]:0xb28 far-pointer list at ds:0x42..0xae), the skill byte each
    // one's handler increments (image 0x91C6+0x29n), and the per-profession
    // availability matrix (ds:0x9c2, image 0x3D1E2, 12 rows x 9; 0 means the
    // profession cannot roll that ability — the loop re-rolls on 0).
    static const char* const kAbilityName[9] = {
        "Negotiating",     "Attack",          "Defence",
        "Concentration",   "Pick-pocketing",  "Stalking",
        "Trap detecting",  "Trap disarming",  "Lock picking",
    };
    static const uint8_t kAbilitySkill[9] = {
        kCharSkillNegotiating25, kCharSkillAttack27,     kCharSkillDefence28,
        kCharSkillConcentration2b, kCharSkillPickpocket2d, kCharSkillStalking30,
        kCharSkillTrapDetect32,  kCharSkillTrapDisarm34, kCharSkillLockpick36,
    };
    static const uint8_t kLearnable[12][9] = {
        {0,1,1,0,0,0,0,0,0}, {0,1,1,0,0,0,1,0,0}, {0,0,1,0,1,1,1,1,1},
        {0,1,0,0,0,0,0,0,0}, {0,1,0,0,0,0,1,0,0}, {0,0,0,1,0,0,0,0,0},
        {0,0,0,1,0,0,0,0,0}, {0,0,0,1,0,0,0,0,0}, {0,0,1,1,0,0,0,0,0},
        {0,1,1,0,0,0,0,0,0}, {0,0,0,1,0,0,0,0,0}, {0,1,1,0,1,0,1,1,0},
    };

    CombatRng local_rng;
    CombatRng& R = rng ? *rng : local_rng;

    LevelUpResult res;
    uint8_t* r = c.raw.data();
    auto add_word = [](uint8_t* p, int v) {
        int w = p[0] | (p[1] << 8);
        w += v;
        p[0] = (uint8_t)(w & 0xff);
        p[1] = (uint8_t)((w >> 8) & 0xff);
    };
    r[kCharLevel17]++;
    res.new_level = r[kCharLevel17];

    // 0x9164: the HP gain is rand(10)+1, added to current and max HP.  Always
    // consume the roll so the stream matches the engine; a null rng keeps the
    // caller's explicit hp_gain (the CLI's roll).
    int roll = R.below(10) + 1;
    int gain = rng ? roll : hp_gain;
    res.hp_gain = gain;
    add_word(&r[kCharHpCur22], gain);
    add_word(&r[kCharHpMax20], gain);

    // 0x9354..0x945E: exactly two ability picks per level ([bp-0x14] loops 0,1).
    int prof = r[kCharProf1b];
    for (int pick = 0; pick < 2; ++pick) {
        if (prof >= 12) break;  // no shipped trainable character is prof >= 12;
                                // the engine would index past the table
        int idx;
        do {
            idx = R.below(9);
        } while (kLearnable[prof][idx] == 0);
        res.improved.push_back(kAbilityName[idx]);
        // The cs jump table (image 0x933A) dispatches to handler `idx`; the
        // handlers fall through, so skills idx..8 each get +1 (capped at 100).
        for (int j = idx; j < 9; ++j) {
            uint8_t& b = r[kAbilitySkill[j]];
            if (b < 0x64) {
                b++;
                res.skill_gain[j]++;
            }
        }
    }

    // 0x9489: only when the new level is a multiple of 3, rand(4) selects one
    // attribute; it rises by 1, capped at 0x13 (19).
    if (res.new_level % 3 == 0) {
        static const uint8_t kAttrOff[4] = {kCharCon44, kCharStr45, kCharDex46,
                                            kCharWis48};
        static const char* const kAttrName[4] = {"Condition", "Strength",
                                                 "Dexterity", "Wisdom"};
        int sel = R.below(4);
        uint8_t off = kAttrOff[sel];
        if (r[off] < 0x13) {
            r[off]++;
            res.improved.push_back(kAttrName[sel]);
        }
    }

    recompute_derived_stats(c);
    return res;
}

uint32_t training_cost(uint8_t profession) {
    // Measured from DOSBox (docs/notes-maintainer-state.md); level-independent.
    static const uint16_t kCost[12] = {
        2000, 2000, 1500, 1500, 2000, 2250,   // 0..5
        2250, 2250, 2250, 2000, 1500, 1500,   // 6..11
    };
    return profession < 12 ? kCost[profession] : 0;
}

uint32_t training_xp_needed(uint8_t profession, int level) {
    // image 0x8A20: prof_base * 2^(level-1), a 32-bit product (0x1efe mul).
    if (level < 1 || level > 31) return 0;
    return training_cost(profession) << (level - 1);
}

TrainResult train_character(SaveGame& sg, int char_idx, int payer_idx, int hp_gain,
                            CombatRng* rng) {
    TrainResult res;
    if (char_idx < 0 || char_idx >= (int)sg.chars.size()) return res;
    SaveChar& c = sg.chars[char_idx];
    if (!c.present) return res;
    uint8_t* b = c.raw.data();
    int prof = b[kCharProf1b], level = b[0x17];
    res.xp_needed = training_xp_needed((uint8_t)prof, level);
    res.xp_have = (uint32_t)b[kCharExp6c] | ((uint32_t)b[kCharExp6c + 1] << 8) |
                  ((uint32_t)b[kCharExp6c + 2] << 16) |
                  ((uint32_t)b[kCharExp6c + 3] << 24);
    if (res.xp_have < res.xp_needed) { res.xp_short = true; return res; }
    res.gold_cost = training_cost((uint8_t)prof);
    SaveChar& payer = (payer_idx >= 0 && payer_idx < (int)sg.chars.size())
                          ? sg.chars[payer_idx] : c;
    if (!pay_gold(payer, (int)res.gold_cost)) { res.gold_short = true; return res; }
    res.level = level_up(c, hp_gain, rng);  // XP is not deducted (cumulative gate)
    res.ok = true;
    return res;
}

LearnLanguageResult learn_language(SaveGame& sg, int char_idx, int payer_idx,
                                   CombatRng* rng, int roll) {
    // House of Trades (A)nother language (image 0x8E9E..0x9E58).
    LearnLanguageResult res;
    if (char_idx < 0 || char_idx >= (int)sg.chars.size()) return res;
    SaveChar& c = sg.chars[char_idx];
    if (!c.present) return res;
    uint8_t* b = c.raw.data();
    int slot = -1;
    for (int n = 0; n < 8; ++n)
        if (b[kCharSeed7a + n] == 0) { slot = n; break; }
    if (slot < 0) { res.full = true; return res; }
    res.slot = slot;
    res.cost = (uint32_t)(slot + 1) * 10;
    SaveChar& payer = (payer_idx >= 0 && payer_idx < (int)sg.chars.size())
                          ? sg.chars[payer_idx] : c;
    if (!pay_gold(payer, (int)res.cost)) { res.gold_short = true; return res; }
    CombatRng local;
    CombatRng& R = rng ? *rng : local;
    res.roll = (roll >= 0) ? roll : R.below(100);
    if ((int)b[kCharSkillConcentration2b] >= res.roll) {
        b[kCharSeed7a + slot] = 1;
        res.ok = true;
    } else {
        res.failed = true;
    }
    return res;
}

std::string use_item_effect(SaveChar& c, int item_index) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it) return "";
    uint8_t* r = c.raw.data();
    int val = it->charges;
    switch (it->effect) {
    case 10: {  // heal HP; a healing spell's block byte 6 is the amount
        // The engine's action-3 "use object" casts the item's spell (item +0x18);
        // the effect-15 (healing) handler adds spell block byte 6 (handler
        // 0xf848).  Fall back to the item's charge count only when the item
        // casts no healing spell.
        const SpellRecord* sp = item_spell(item_index);
        if (sp && sp->data[kSpellEffectByte] == 15)
            return apply_spell_effect(c, *sp);
        uint16_t hp = rd16(r, kCharHpCur22), mx = rd16(r, kCharHpMax20);
        uint32_t nh = (uint32_t)hp + (uint32_t)val;
        if (nh > mx) nh = mx;
        wr16(r, kCharHpCur22, (uint16_t)nh);
        return "heals";
    }
    case 3:  // Poison I: hp_cur -= the item's damage byte (+0x19 = high byte of
             // f4, 15 for "Poison I"), then the poisoned state.  The effect-3
             // handler (image 0xE9C2) reads the SAME byte es:[bx+0xfd5] as
             // effect 23, which is record+0x19 = damage (Poison II = 24 there).
             // Poison I has no spell (f4 low byte = 0), so this raw subtract is
             // its only mechanism — the magnitude is damage, not charges.
        wr16(r, kCharHpCur22, (uint16_t)(rd16(r, kCharHpCur22) - (uint16_t)it->damage));
        r[kCharStatus1f] = 3;
        r[0x57] = 4;
        r[0x58] = 0x12;
        return "poisons";
    case 1:  // enchant weapon (+0x5e), refuses past +0x5e + +0x45 >= 0x11
        if ((int)r[0x5e] + (int)r[0x45] < 0x11) { r[0x5e] += 2; return "enchants the weapon"; }
        return "finds the weapon already enchanted";
    case 2:  // enchant armour (+0x5b)
        r[0x5b] += 2;
        return "enchants the armour";
    case 30:  // cure poison (state 3 -> clear +0x1f/+0x57/+0x58)
        if (r[kCharStatus1f] == 3) {
            r[kCharStatus1f] = 0; r[0x57] = 0; r[0x58] = 0;
            return "cures the poison";
        }
        return "finds no poison to cure";
    case 31:  // cure illness (state 4 -> clear +0x1f)
        if (r[kCharStatus1f] == 4) { r[kCharStatus1f] = 0; return "cures the illness"; }
        return "finds no illness to cure";
    case 23: {  // Poison II (item class 9, e.g. "Poison II"): the handler at
                // image 0xEB4E does `sub es:[char+0x22], item[+0x19]` (the item's
                // damage byte) then sets char+0x1f = 4 (Ill), printing
                // "<name> didn't take much to it, and goes green in the face!"
                // (string 0x5e3e).  hp_cur is a plain word subtract (no clamp),
                // exactly as the engine does.
        wr16(r, kCharHpCur22,
             (uint16_t)(rd16(r, kCharHpCur22) - (uint16_t)it->damage));
        r[kCharStatus1f] = 4;
        return "doesn't take much to it, and goes green in the face";
    }
    case 27: {  // Scroll of power: restore current magic (+0x69) to the maximum
                // (+0x68).  Handler image 0xE268..0xE3A2: if max > 0 and
                // cur < max, cur = max and it prints "The scroll changes into
                // blue energy, that covers all and slowly dissipates."
                // (0x5cae/0x5cd9); otherwise "... covers all, but has no effect."
                // (0x5cfb/0x5d26).  The scroll is consumed either way.
        uint8_t mx = r[kCharMagMax68];
        if (mx != 0 && r[kCharMagCur69] < mx) {
            r[kCharMagCur69] = mx;
            return "restores magic (the scroll covers all and slowly dissipates)";
        }
        return "has no effect";
    }
    case 4:   // Gunpowder: blows up the wall ahead (a runtime dungeon-map change,
              // not a save field) and prints "You cover your ears whilst seeing
              // stars before your eyes." (0x5b8c, handler 0xdd52).  Not consumed.
        return "covers their ears whilst seeing stars before their eyes";
    case 5:   // Crystal ball: a scry MAP display (0x3a8d:0x1722 / 0x1f2e -- a 15x15
              // tile window around the party cell, es:[0x3824]/36) then "The
              // Crystal ball goes blank." (0x5bc6, 0xdd8d).  Transient; reusable.
              // NOTE: the earlier note cited 0x2a7d:0x1722/0x1f2e -- that segment
              // is the find-item helper / load-menu draw, NOT the scry.
        return "gazes into the crystal ball, which goes blank";
    case 16:  // Papyrus scroll (class 6 = a map) / Mithril ball (class 10).  Class 6
              // runs the map display (0xe3b1); other classes print the engine's
              // "is not useful in this situation." (0x5c52).  Not consumed.
        return it->item_class == 6 ? "reads the map on the papyrus scroll"
                                   : "is not useful in this situation";
    case 17:  // Death mask: a quest item, activated only at a specific cell
              // (location 7 / map 2 / cell 0x44a with flag [0x5efe]) where it sets
              // [0x3b18]=1 and is consumed (0xddac); elsewhere it has no effect.
        return "has no effect";
    case 39:  // Maps (class 6): the map display (0xe3b1) loads/shows the map file
              // (0x1cfe:0x7e2) and may note a duplicate held map.  Not consumed.
        return "reads the map";
    default:
        return "";
    }
}

UseArtefactResult use_artefact(SaveChar& c, int item_index) {
    UseArtefactResult r;
    if (item_index == 37 || item_index == 39) {  // Torch / Lantern (image 0xdcb1)
        auto slot_of = [&](int idx) -> int {
            for (int s = 0; s < 48; s++)
                if (c.raw[kCharInv82 + s * 4] == idx) return s;
            return -1;
        };
        if (slot_of(36) < 0) {                 // Tinderbox
            r.needs_tinderbox = true;
            r.msg = "needs a tinderbox.";
            return r;
        }
        int oil = slot_of(38);                 // Flask of oil
        if (oil < 0) {
            r.needs_oil = true;
            r.msg = "needs a bottle of oil to fill the lantern.";
            return r;
        }
        remove_item(c, oil);                   // consume one Flask of oil
        r.ok = true;
        r.consumed_oil = true;
        r.msg = "make light...";
        return r;
    }
    r.not_modelled = true;
    return r;
}

bool joint_deposit(SaveGame& g, int target) {
    uint32_t total = 0;
    for (auto& c : g.chars)
        if (c.present) total += char_gold(c);
    if (total == 0) return false;
    if (target < 0 || target >= (int)g.chars.size() || g.chars[target].present == 0)
        return false;
    SaveChar& t = g.chars[target];
    uint8_t* tr = t.raw.data();
    long after = (long)rd16(tr, kCharWeight66) - (long)char_gold(t) + (long)total;
    if (after > (long)rd16(tr, kCharWeight64)) return false;
    for (auto& c : g.chars) {
        if (!c.present) continue;
        wr32(c.raw.data(), kCharGold72, 0);
        CharSheet s = decode_char(c.raw.data());
        wr16(c.raw.data(), kCharWeight66, (uint16_t)(weight_base(s) + carried_item_weight(s)));
    }
    wr32(t.raw.data(), kCharGold72, total);
    CharSheet s = decode_char(t.raw.data());
    wr16(t.raw.data(), kCharWeight66, (uint16_t)(weight_base(s) + carried_item_weight(s)));
    return true;
}

uint16_t save_location(const SaveGame& g) {
    return (uint16_t)(g.loc_tens * 10 + g.loc_ones);
}

std::string dungeon_map_name(uint16_t location) {
    if (location > 99) return {};
    char buf[16];
    std::snprintf(buf, sizeof buf, "DNG%01u%01u", location / 10, location % 10);
    return buf;
}

std::string dungeon_view_dir(uint16_t location) {
    unsigned ones = location % 10;
    if (location > 99 || ones > 7) return {};
    return std::string("D") + (char)('0' + ones);
}

ShopData load_shop(const std::string& path) {
    ShopData s;
    std::vector<uint8_t> d = read_file(path);
    if (d.empty()) return s;
    // Byte 0 is a header (zero in this release); the next 185 bytes are the
    // per-item stock counts, parallel to the item table order (the engine reads
    // 186 bytes then a 4-byte trailer).  See ShopData for the value semantics.
    if (d.size() < 1 + kItemCount) return s;
    for (size_t i = 0; i < kItemCount; i++) s.stock[i] = d[1 + i];
    if (d.size() >= 4) s.trailer = rd16(d.data() + d.size() - 4);
    s.ok = true;
    return s;
}

const char* spec_type_name(uint16_t type) {
    switch (type) {
        case 0: return "text";
        case 1: return "recruit";
        case 2: return "spring";
        case 3: return "spring2";
        case 4: return "battle";
        case 5: return "passage";
        case 6: return "empty6";
        case 7: return "door";
        case 8: return "trade";
        case 9: return "sign";
        case 10: return "spring3";
        case 11: return "teleport";
        case 12: return "button";
        case 13: return "inscription";
        case 14: return "challenge";
        case 15: return "empty15";
        case 16: return "lava";
        case 17: return "puzzle";
        case 18: return "trap";
        case 19: return "button19";
        case 20: return "button20";
        case 21: return "button21";
        case 22: return "button22";
        case 24: return "door24";
        case 25: return "elemental";
        default: return "unknown";
    }
}

void dump_spec(std::FILE* out, const SpecTable& t, const char* label) {
    std::fprintf(out, "%s: %u records\n", label, (unsigned)t.declared_count);
    for (size_t i = 0; i < t.records.size(); i++) {
        const SpecRecord& r = t.records[i];
        std::fprintf(out,
                     "  [%3zu] type=%-3u (%-11s) idx=%02x cls=%02x arg4c=%u "
                     "arg4e=%d cnt=%u\n",
                     i, (unsigned)r.type, spec_type_name(r.type), r.index_c9,
                     r.class_eb, r.arg_4c, r.arg_4e, r.counter);
        if (!r.keyword.empty()) std::fprintf(out, "        kw: %s\n", r.keyword.c_str());
        if (!r.text_a.empty()) std::fprintf(out, "        a: %s\n", r.text_a.c_str());
        if (!r.text_b.empty()) std::fprintf(out, "        b: %s\n", r.text_b.c_str());
    }
}

const std::vector<ItemRecord>& items() {
    static const std::vector<ItemRecord> table = [] {
        std::vector<ItemRecord> v;
        v.reserve(kItemCount);
        for (size_t i = 0; i < kItemCount; i++) {
            ItemRecord r;
            r.name = kItemNames[i];
            r.f0 = kItemFields[i][0];
            r.price = kItemFields[i][1];
            r.weight = kItemFields[i][2];
            r.f3 = kItemFields[i][3];
            r.charges = static_cast<uint8_t>((kItemFields[i][3] >> 8) & 0xff);
            r.f4 = kItemFields[i][4];
            r.spell = static_cast<uint8_t>(kItemFields[i][4] & 0xff);
            r.damage = static_cast<uint8_t>((kItemFields[i][4] >> 8) & 0xff);
            r.f5 = kItemFields[i][5];
            r.f6 = kItemFields[i][6];
            r.item_class = kItemClassEffect[i][0];
            r.effect = kItemClassEffect[i][1];
            v.push_back(std::move(r));
        }
        return v;
    }();
    return table;
}

const ItemRecord* item_by_index(int index) {
    if (index < 1 || (size_t)index > kItemCount) return nullptr;
    return &items()[index - 1];
}

const char* const kClassName[kClassCount] = {
    "Siegurd", "Eljot", "Ihl Kazar", "Mask Bearer", "Dragon", "Earth", "Fire",
    "Water", "Air", "Angel", "Woodkeeper", "Phantomfighter", "Warrior",
    "Werewolf",
};

bool item_usable_by_class(int index, int prof) {
    const ItemRecord* it = item_by_index(index);
    if (!it || prof < 0 || (size_t)prof >= kProfessionCount) return false;
    return (it->f6 & (1 << prof)) != 0;
}

uint8_t item_use_index(int item_index) {
    const ItemRecord* it = item_by_index(item_index);
    return it ? it->spell : 0;
}

// The use routine (image 0x0E59E) takes the item's spell index, looks the spell
// up as `es:[spell*0x24 + 0x2712]` and reads its first parameter byte, which is
// `spells()[spell-1].data[0]` (see the note in char.h).
uint8_t item_use_flags(int item_index) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it || it->spell == 0) return 0;
    const SpellRecord* sp = spell_by_index(it->spell);
    return sp ? sp->data[0] : 0;
}

// The handler at 0x0E59E takes the "cast" path only when the spell's first
// parameter byte has one of bits 0/1/2 set (it tests `test al,3` then
// `test al,4`); otherwise it prints "is not useful in this situation." (string
// ds:0x5C52, loaded at image 0x0E1A9).  The routine separately clears that
// verdict for **potions** (item class 9, tested at image 0x0E5C5/0x0E618), so a
// potion is always usable regardless of its spell's parameter byte.
//
// A `spell == 0` non-potion reaches neither branch, so the engine's verdict
// word is never written and the test at 0x0E5D5 reads uninitialised stack.  But
// live play settles the outcome: using an ordinary item prints "is not useful
// in this situation.", i.e. the engine treats it as not usable.  We return false
// to match (see docs/notes-b.md; the G-003 watchlist item is resolved).
bool item_is_usable(int item_index) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it) return false;
    if (it->item_class == 9) return true;  // potions bypass the gate
    return (item_use_flags(item_index) & 0x07) != 0;
}

const SpellRecord* item_spell(int item_index) {
    const ItemRecord* it = item_by_index(item_index);
    if (!it || it->spell == 0) return nullptr;
    return spell_by_index(it->spell);
}

void dump_item_use(FILE* out) {
    for (size_t i = 1; i <= kItemCount; i++) {
        const ItemRecord* it = item_by_index((int)i);
        if (!it) break;
        std::fprintf(out, "  %3zu %-18s spell=%-3u gate=0x%02x%s\n", i,
                     it->name.c_str(), it->spell, item_use_flags((int)i),
                     item_is_usable((int)i) ? "  [usable]" : "");
    }
}

const char* item_effect_name(uint8_t effect) {
    switch (effect) {
        case 0: return "none";
        case 1: return "enchant weapon";
        case 2: return "enchant armour";
        case 3: return "poison I";
        case 4: return "gunpowder";
        case 5: return "crystal ball";
        case 7: return "tool";
        case 8: return "antimagic";
        case 9: return "catchpole hilt";
        case 10: return "healing";
        case 11: return "inquisitor";
        case 12: return "blade of power";
        case 13: return "special weapon";
        case 14: return "book half";
        case 15: return "quest jewel";
        case 16: return "scroll/ball";
        case 17: return "death mask";
        case 18: return "sarcophagus";
        case 19: return "protection scroll";
        case 20: return "holy water";
        case 21: return "dragon armour";
        case 23: return "poison II";
        case 24: return "healer staff";
        case 27: return "scroll of power";
        case 28: return "protecting ring";
        case 29: return "ring of shelter";
        case 30: return "antidote I";
        case 31: return "antidote II";
        case 32: return "spade";
        case 33: return "artifact weapon";
        case 34: return "lantern";
        case 35: return "torch";
        case 36: return "talisman";
        case 37: return "climbing gear";
        case 38: return "strength/food";
        case 39: return "map";
        case 40: return "raw material";
        default: return "none";
    }
}

std::vector<size_t> items_with_effect(uint8_t effect) {
    std::vector<size_t> out;
    const auto& v = items();
    for (size_t i = 0; i < v.size(); i++)
        if (v[i].effect == effect) out.push_back(i);
    return out;
}

void dump_items(std::FILE* out) {
    const auto& v = items();
    for (size_t i = 0; i < v.size(); i++) {
        const ItemRecord& r = v[i];
        std::fprintf(out,
                     "[%3zu] %-18s class=%u eff=%u (%-16s) price=%d wt=%d "
                     "dmg=%u chg=%u f0=%d f3=%d f4=%d f5=%d f6=%d\n",
                     i, r.name.c_str(), r.item_class, r.effect,
                     item_effect_name(r.effect), r.price, r.weight, r.damage,
                     r.charges, r.f0, r.f3, r.f4, r.f5, r.f6);
    }
}

const std::vector<SpellRecord>& spells() {
    static const std::vector<SpellRecord> table = [] {
        std::vector<SpellRecord> v;
        v.reserve(kSpellCount);
        for (size_t i = 0; i < kSpellCount; i++) {
            SpellRecord r;
            r.name = kSpellNames[i];
            std::memcpy(r.data, kSpellData[i], sizeof(r.data));
            v.push_back(std::move(r));
        }
        return v;
    }();
    return table;
}

const SpellRecord* spell_by_index(int index) {
    if (index < 1 || (size_t)index > kSpellCount) return nullptr;
    return &spells()[index - 1];
}

uint8_t magic_table_value(uint8_t profession, uint8_t level) {
    if (profession >= kMagicProfCount || level >= kMagicLevels) return 0;
    return kMagicTable[profession][level];
}

const char* spell_effect_name(uint8_t code) {
    switch (code) {
        case 0x00: return "damage";
        case 0x02: return "light";
        case 0x03: return "missile";
        case 0x04: return "paralyse";
        case 0x05: return "entangle";
        case 0x06: return "confuse";
        case 0x07: return "haste";
        case 0x08: return "mind";
        case 0x09: return "detect";
        case 0x0a: return "slow";
        case 0x0b: return "feeblemind";
        case 0x0c: return "fear";
        case 0x0d: return "alter";
        case 0x0e: return "summon elemental";
        case 0x0f: return "healing";
        case 0x10: return "petrify";
        case 0x11: return "turn undead";
        case 0x12: return "silence";
        case 0x13: return "cure poison";
        case 0x14: return "remove curse";
        case 0x15: return "holy";
        case 0x16: return "summon warrior";
        case 0x17: return "earthquake";
        case 0x19: return "protection";
        case 0x23: return "animal friendship";
        case 0x24: return "friendship";
        case 0x25: return "summon woodkeeper";
        case 0x27: return "critical";
        case 0x28: return "colour spray";
        case 0x29: return "polymorph";
        case 0x2b: return "illusion";
        case 0x2c: return "phantom";
        case 0x2d: return "cure blindness";
        case 0x2e: return "cure poison";
        case 0x2f: return "refresh";
        case 0x30: return "cure illness";
        case 0x31: return "shelter";
        case 0x33: return "restoration";
        case 0x34: return "magic shield";
        case 0x36: return "open locks";
        case 0x37: return "map";
        case 0x38: return "disarm traps";
        case 0x39: return "permanent light";
        case 0x3a: return "invisibility";
        case 0x3d: return "disrupt";
        case 0x3e: return "enchant";
        case 0x3f: return "titan's fist";
        default: return "special";
    }
}

std::vector<size_t> spells_with_effect(uint8_t code) {
    std::vector<size_t> out;
    const auto& v = spells();
    for (size_t i = 0; i < v.size(); i++)
        if (v[i].data[kSpellEffectByte] == code) out.push_back(i);
    return out;
}

void dump_spells(std::FILE* out) {
    const auto& v = spells();
    for (size_t i = 0; i < v.size(); i++) {
        std::fprintf(out, "[%3zu] %-22s eff=%02x (%-16s)", i, v[i].name.c_str(),
                     v[i].data[kSpellEffectByte],
                     spell_effect_name(v[i].data[kSpellEffectByte]));
        for (uint8_t b : v[i].data) std::fprintf(out, " %02x", b);
        std::fputc('\n', out);
    }
}

namespace {
std::vector<std::string> to_vec(const char* const* a, size_t n) {
    return std::vector<std::string>(a, a + n);
}
}  // namespace

std::vector<std::string> sex_names() { return to_vec(kSexNames, kSexCount); }
std::vector<std::string> race_names() { return to_vec(kRaceNames, kRaceCount); }
std::vector<std::string> profession_names() {
    return to_vec(kProfessionNames, kProfessionCount);
}
std::vector<std::string> alignment_names() {
    return to_vec(kAlignmentNames, kAlignmentCount);
}
std::vector<std::string> skill_names() {
    return to_vec(kSkillNames, kSkillCount);
}
std::vector<std::string> language_names() {
    return to_vec(kLanguageNames, kLanguageCount);
}
std::vector<std::string> status_short_names() {
    return to_vec(kStatusShortNames, kStatusCount);
}
std::vector<std::string> status_long_names() {
    return to_vec(kStatusLongNames, kStatusCount);
}
std::vector<std::string> gender_profession_names() {
    return to_vec(kGenderProfessionNames, kGenderProfessionCount);
}
std::vector<std::string> race_adjective_names() {
    return to_vec(kRaceAdjectiveNames, kRaceAdjectiveCount);
}
std::vector<std::string> alignment_lower_names() {
    return to_vec(kAlignmentLowerNames, kAlignmentLowerCount);
}
std::vector<std::string> profession_padded_names() {
    return to_vec(kProfessionPaddedNames, kProfessionDisplayCount);
}
std::vector<std::string> action_names() {
    return to_vec(kActionNames, kActionCount);
}
std::vector<std::string> morale_names() {
    return to_vec(kMoraleNames, kMoraleCount);
}
std::vector<std::string> combat_abbrev_names() {
    return to_vec(kCombatAbbrevNames, kCombatAbbrevCount);
}
std::vector<std::string> scenario_names() {
    return to_vec(kScenarioNames, kScenarioCount);
}
std::vector<std::string> facing_names() {
    return to_vec(kFacingNames, kFacingCount);
}
std::vector<std::string> time_of_day_names() {
    return to_vec(kTimeOfDayNames, kTimeOfDayCount);
}

std::vector<std::string> combat_intro_names() {
    return to_vec(kCombatIntroNames, kCombatIntroCount);
}

std::vector<std::string> combat_action_names() {
    return to_vec(kCombatActionNames, kCombatActionCount);
}

std::vector<std::string> combat_prompt_names() {
    return to_vec(kCombatPrompt, kCombatPromptCount);
}

std::vector<std::string> combat_round_header() {
    return to_vec(kCombatRoundHeader, kCombatRoundHeaderCount);
}

std::vector<std::string> combat_withdraw_header() {
    return to_vec(kCombatWithdrawHeader, kCombatWithdrawHeaderCount);
}

std::vector<std::string> combat_config_action_names() {
    return to_vec(kCombatConfigActionNames, kCombatConfigActionCount);
}

std::vector<std::string> combat_config_rank_names() {
    return to_vec(kCombatConfigRankNames, kCombatConfigRankCount);
}

std::vector<std::string> combat_continue_names() {
    return to_vec(kCombatContinueNames, kCombatContinueCount);
}

std::vector<std::string> combat_aim_names() {
    return to_vec(kCombatAimNames, kCombatAimCount);
}

std::string combat_group_line(uint32_t count, const std::string& plural,
                              uint32_t rank) {
    char buf[128];
    std::snprintf(buf, sizeof(buf), "%lu %s (Rnk %lu)",
                  (unsigned long)count, plural.c_str(), (unsigned long)rank);
    return buf;
}

std::vector<std::string> monster_names(const std::string& dir, int scenario) {
    std::vector<std::string> out;
    if (scenario < 0 || scenario >= kMonsterScenarioCount) return out;
    char path[64];
    std::snprintf(path, sizeof(path), "%s/SYST/NSC0%d", dir.c_str(), scenario);
    for (const SnsRecord& r : load_nsc(path)) out.push_back(r.singular);
    return out;
}

std::vector<SnsRecord> monster_roster(const std::string& dir, int scenario) {
    if (scenario < 0 || scenario >= kMonsterScenarioCount) return {};
    char path[64];
    std::snprintf(path, sizeof(path), "%s/SYST/NSC0%d", dir.c_str(), scenario);
    return load_nsc(path);
}

CharSeed sns_char_seed(const SnsRecord& rec) {
    CharSeed s;
    // Grounded in the raw image at file offset 0x22F80..0x231A0 (the listing's
    // 1DA8E region).  Each field is `stats[off - 38]`.
    s.c14 = rec.stats[kSnsField3a - 38];   // +0x14 word
    s.c18 = rec.stats[kSnsClass4c - 38];
    s.c1c = rec.stats[kSnsBody2e - 38];
    s.c1d = (uint8_t)(100 - rec.stats[kSnsBody2d - 38]);
    s.c1e = (uint8_t)(100 - rec.stats[kSnsBody2d - 38]);
    s.c56 = rec.stats[kSnsSpeed36 - 38];
    s.hp_seed = rec.stats[kSnsHp2c - 38];
    s.c7a_index = rec.stats[kSnsIndex2a - 38];
    for (int n = 0; n < 4; ++n) {
        s.c142[n] = rec.stats[kSnsSkill3b + 2 * n - 38];
        s.c143[n] = rec.stats[kSnsSkill3c + 2 * n - 38];
    }
    return s;
}

int CharSheet::hp_percent() const {
    if (hp_max == 0) return 0;
    return 100 * hp_cur / hp_max;   // integer division, as the sheet builder does
}

std::string CharSheet::profession() const {
    auto names = profession_names();
    if (prof1b < names.size()) return names[prof1b];
    return {};
}

uint8_t CharSheet::magic_max() const {
    uint8_t base = magic_table_value(prof1b, level17);
    if (base == 0) return 0;
    if (wis48 > 15) base++;
    if (int47 > 15) base += 2;
    return base;
}

// --- party-status display row (builder at image offset 0x2D436) ------------
uint8_t CharSheet::hp_pct() const {
    if (hp_max == 0) return 0;
    return (uint8_t)(100 * hp_cur / hp_max);
}

uint8_t CharSheet::hp_mod() const {
    return (uint8_t)((hp_cur >> 3) + (flag6a ? 50 : 0));
}

uint8_t CharSheet::attr_a() const {
    uint8_t v = (uint8_t)(100 - (mod5b + stat1e));   // neg al after sub 0x64
    if (flag0f == 0) v = (uint8_t)(v - 10);
    return v;
}

uint8_t CharSheet::attr_b() const {
    return (uint8_t)(mod5c + base1c);
}

uint8_t CharSheet::attr_c() const {
    return (uint8_t)(mod5f + level17);
}

PartyRow party_row(const CharSheet& c, uint8_t index) {
    PartyRow r;
    r.index  = index;
    r.hp_pct = c.hp_pct();
    r.body24 = c.body24;
    r.hp_mod = c.hp_mod();
    r.attr_a = c.attr_a();
    r.attr_b = c.attr_b();
    r.attr_c = c.attr_c();
    r.hp_cur = (uint16_t)c.hp_cur;
    return r;
}

std::vector<PartyRow> party_status(const SaveGame& sv) {
    std::vector<PartyRow> rows;
    uint8_t idx = 0;
    for (const auto& sc : sv.chars) {
        if (sc.present != 1) continue;   // only slots the engine marks in use
        rows.push_back(party_row(decode_char(sc.raw.data()), idx++));
    }
    return rows;
}

std::string panel_stat_text(uint8_t stat1e) {
    return std::to_string((unsigned)stat1e) + "%";
}

uint8_t char_stat1d_from_dex(uint8_t dex) {
    if (dex < 16) return 10;
    return (uint8_t)(5 * dex - 65);   // 1BA40: 5*dex - 0x41
}

CharSheet decode_char(const uint8_t* raw) {
    CharSheet c;
    c.present = raw[kCharPresent];
    c.name = cstr(raw + kCharName, 14);
    c.flags10 = (int16_t)rd16(raw + kCharFlags10);
    c.counter12 = (int16_t)rd16(raw + kCharCounter12);
    c.level17 = raw[kCharLevel17];
    c.class18 = raw[kCharClass18];
    c.prof1b = raw[kCharProf1b];
    c.base1c = raw[kCharBase1c];
    c.stat1d = raw[kCharStat1d];
    c.stat1e = raw[kCharStat1e];
    c.hp_max = (int16_t)rd16(raw + kCharHpMax20);
    c.hp_cur = (int16_t)rd16(raw + kCharHpCur22);
    c.exp = rd32(raw + kCharExp6c);
    c.con44 = raw[kCharCon44];
    c.str45 = raw[kCharStr45];
    c.dex46 = raw[kCharDex46];
    c.int47 = raw[kCharInt47];
    c.wis48 = raw[kCharWis48];
    c.speed56 = raw[kCharSpeed56];
    c.body24 = raw[kCharBody24];
    c.mod5b = raw[kCharFlg5b];
    c.mod5c = raw[kCharFlg5c];
    c.mod5e = raw[kCharFlg5e];
    c.mod5f = raw[kCharFlg5f];
    c.flag6a = raw[kCharFlag6a];
    c.flag0f = raw[kCharFlg0f];
    c.mag_max68 = raw[kCharMagMax68];
    c.mag_cur69 = raw[kCharMagCur69];
    c.load25 = raw[kCharLoad25];
    c.inv_used = raw[kCharInvUsed6b];
    c.weight_max = rd16(raw + kCharWeight64);
    c.weight_cur = rd16(raw + kCharWeight66);
    c.gold = rd32(raw + kCharGold72);
    c.rations70 = raw[kCharRations70];
    for (size_t s = 0; s < kCharInvCount; ++s) {
        const uint8_t* p = raw + kCharInv82 + s * kCharInvStride;
        c.inv[s] = InvSlot{p[0], p[1], p[2], p[3]};
    }
    return c;
}

uint32_t carried_item_weight(const CharSheet& c) {
    uint32_t sum = 0;
    for (const InvSlot& s : c.inv) {
        const ItemRecord* it = item_by_index(s.item);
        if (it && it->weight > 0) sum += (uint32_t)it->weight;
    }
    return sum;
}

uint32_t weight_base(const CharSheet& c) {
    return 10u * c.rations70 + c.gold;
}

uint8_t defense_from_items(const CharSheet& c) {
    uint32_t total = c.stat1d;
    // The engine's armour routine (0x210E8) iterates the slots only up to the
    // used count +0x6b, so cap here too (a stray non-empty slot past the count
    // would otherwise leak into the AC).
    size_t limit = (size_t)c.inv_used <= kCharInvCount ? (size_t)c.inv_used
                                                       : kCharInvCount;
    for (size_t s = 0; s < limit; ++s) {
        const InvSlot& slot = c.inv[s];
        if (slot.item == 0 || slot.equipped == 0) continue;
        const ItemRecord* it = item_by_index(slot.item);
        if (!it) continue;
        // The armour routine reads the LOW byte of item +0x16 only
        // (`mov al, es:[bx+0xfd2]`, image 0x2116b); the high byte is the
        // initial quantity/charges, not part of the AC.
        uint8_t ac = (uint8_t)((uint16_t)it->f3 & 0xff);
        if (ac == 0) continue;
        uint32_t v = (uint32_t)slot.condition + 10;
        v -= v % 20;
        total += (uint32_t)ac * v / 100;
    }
    if (total > 0x5f) total = 0x5f;
    return (uint8_t)total;
}

namespace {

// The engine's item-scan helper (image 0x21D2): the first inventory slot at or
// after `from` whose item's class byte equals `cls`; -1 when none.
int find_slot_of_class(const CharSheet& c, int cls, int from) {
    for (int s = from; s < (int)kCharInvCount; ++s) {
        if (c.inv[s].item == 0) continue;
        const ItemRecord* it = item_by_index(c.inv[s].item);
        if (it && it->item_class == cls) return s;
    }
    return -1;
}

}  // namespace

WeaponSlots weapon_slots(const CharSheet& c) {
    WeaponSlots w;
    w.slot[0] = find_slot_of_class(c, 1, 0);            // 0x1398B, class 1
    if (w.slot[0] < 0) w.slot[0] = find_slot_of_class(c, 5, 0);  // 0x13A15
    if (w.slot[0] < 0) return w;
    w.slot[1] = find_slot_of_class(c, 1, w.slot[0] + 1);         // 0x139AA
    for (int h = 0; h < 2; ++h) {
        if (w.slot[h] < 0) continue;
        const ItemRecord* it = item_by_index(c.inv[w.slot[h]].item);
        w.damage[h] = it ? it->damage : 0;
        w.f0[h] = it ? it->f0 : -1;
    }
    return w;
}

PartyRow defender_row(const SnsRecord& rec, int group, int hp, int hp_max) {
    PartyRow r;
    r.index = 0;
    r.hp_pct = rec.stats[0x2c - 0x26] ? (uint8_t)(100 * hp / (8 * rec.stats[0x2c - 0x26]))
                                      : 0;
    r.body24 = (uint8_t)(group + 1);
    // +0x06: the encounter builder (0x27A1E) writes 0 or 0x32, but a live
    // round rebuilds the rows: it zeroes the byte (runtime 313F:6870) and then
    // subtracts 10 * (4 - rec[+0x29]) (313F:68D5..0x6902).  The Mercenary
    // capture reads 0xEC = -(10 * (4 - 2)), which pins the formula.
    {
        const uint8_t step = (uint8_t)(4u - (uint32_t)rec.stats[0x29 - 0x26]);
        r.hp_mod = (uint8_t)(0u - (uint8_t)(step * 10u));
    }
    r.attr_a = rec.stats[0x2d - 0x26];
    r.attr_b = rec.stats[0x2e - 0x26];
    r.attr_c = rec.stats[0x30 - 0x26];
    r.hp_cur = (uint16_t)hp;
    (void)hp_max;
    return r;
}

}  // namespace lofport
