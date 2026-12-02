// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_storage.cpp
//  The whole patch bank lives in RAM (64 x ~170 B) and is written back in one go.
//  Every write is wrapped in ww::duck(): flash erase stalls BOTH cores on ESP32, so we
//  fade to silence first (otherwise the I2S DMA loops its last buffer = buzz).
// =====================================================================================
#include "ww_storage.h"
#include "ww_presets.h"
#include <Arduino.h>
#include <LittleFS.h>

namespace store {

char     names[WW_PATCH_SLOTS][13];
uint16_t touchCal[8];
bool     touchCalValid = false;
uint8_t  macros[4] = {P_UDETUNE, P_GLIDE, P_DLYFBK, P_MODMIX};
bool     mounted = false;

static const uint32_t MAGIC_BANK = 0x31425757;   // "WWB1"
static const uint32_t MAGIC_PAT  = 0x31505757;   // "WWP1"
static const uint32_t MAGIC_SES  = 0x31535757;   // "WWS1"
static const uint32_t MAGIC_SET  = 0x31545757;   // "WWT1"

struct BankHdr { uint32_t magic; uint16_t slots; uint16_t nparams; };
struct Slot    { char name[13]; uint8_t used; int16_t v[NUM_PART_PARAMS]; };

static Slot*    bank = nullptr;                   // WW_PATCH_SLOTS entries
static Pattern  pats[WW_PATTERN_SLOTS];

static void silentWrite(bool on) {
    if (on) { ww::duck(true); delay(30); }
    else    { ww::duck(false); }
}

static bool writeFile(const char* path, const void* hdr, size_t hlen, const void* body, size_t blen) {
    silentWrite(true);
    File f = LittleFS.open(path, "w");
    bool ok = false;
    if (f) {
        ok = (f.write((const uint8_t*)hdr, hlen) == hlen);
        if (ok && body && blen) ok = (f.write((const uint8_t*)body, blen) == blen);
        f.close();
    }
    silentWrite(false);
    return ok;
}

static bool writeBank() {
    BankHdr h = {MAGIC_BANK, WW_PATCH_SLOTS, NUM_PART_PARAMS};
    return writeFile("/ww_bank.bin", &h, sizeof(h), bank, sizeof(Slot) * WW_PATCH_SLOTS);
}

static void buildFactoryBank() {
    for (int s = 0; s < WW_PATCH_SLOTS; s++) {
        Slot& sl = bank[s];
        memset(&sl, 0, sizeof(Slot));
        if (s < FACTORY_COUNT) {
            presetToValues(FACTORY[s], sl.v);
            strncpy(sl.name, FACTORY[s].name, 12);
            sl.used = 1;
        } else {
            for (int i = 0; i < NUM_PART_PARAMS; i++) sl.v[i] = PART_DEFS[i].defV;
            strcpy(sl.name, "");
            sl.used = 0;
        }
    }
    for (int i = 0; i < WW_PATTERN_SLOTS; i++) {
        Pattern& p = pats[i];
        p.len = 16; p.div = 9; p.swing = 0; p.transpose = 0;
        for (int s = 0; s < WW_SEQ_STEPS; s++) p.st[s] = {STEP_REST, 100, 60, 100, 0};
    }
    demoPattern(pats[0]);
}

static void refreshNames() {
    for (int s = 0; s < WW_PATCH_SLOTS; s++) {
        if (bank[s].used) { memcpy(names[s], bank[s].name, 12); names[s][12] = 0; }
        else names[s][0] = 0;
    }
}

static bool readBank() {
    File f = LittleFS.open("/ww_bank.bin", "r");
    if (!f) return false;
    BankHdr h;
    if (f.read((uint8_t*)&h, sizeof(h)) != sizeof(h) || h.magic != MAGIC_BANK || h.slots == 0) { f.close(); return false; }
    // tolerate parameter-count changes between firmware versions
    size_t recSize = 14 + (size_t)h.nparams * 2;
    uint8_t rec[14 + 2 * 255];
    for (int s = 0; s < WW_PATCH_SLOTS; s++) {
        Slot& sl = bank[s];
        for (int i = 0; i < NUM_PART_PARAMS; i++) sl.v[i] = PART_DEFS[i].defV;
        sl.used = 0; sl.name[0] = 0;
        if (s >= h.slots || h.nparams > 255) continue;
        if (f.read(rec, recSize) != recSize) break;
        memcpy(sl.name, rec, 13); sl.name[12] = 0;
        sl.used = rec[13];
        int n = h.nparams < (int)NUM_PART_PARAMS ? (int)h.nparams : (int)NUM_PART_PARAMS;
        for (int i = 0; i < n; i++) sl.v[i] = clampParam(PART_DEFS[i], (int16_t)(rec[14 + i * 2] | (rec[15 + i * 2] << 8)));
    }
    f.close();
    return true;
}

static bool readPatterns() {
    File f = LittleFS.open("/ww_patterns.bin", "r");
    if (!f) return false;
    uint32_t m = 0;
    bool ok = f.read((uint8_t*)&m, 4) == 4 && m == MAGIC_PAT && f.read((uint8_t*)pats, sizeof(pats)) == sizeof(pats);
    f.close();
    return ok;
}
static bool writePatterns() { uint32_t m = MAGIC_PAT; return writeFile("/ww_patterns.bin", &m, 4, pats, sizeof(pats)); }

static bool readSettings() {
    File f = LittleFS.open("/ww_settings.bin", "r");
    if (!f) return false;
    uint32_t m = 0; uint8_t valid = 0;
    bool ok = f.read((uint8_t*)&m, 4) == 4 && m == MAGIC_SET &&
              f.read((uint8_t*)touchCal, sizeof(touchCal)) == sizeof(touchCal) &&
              f.read(&valid, 1) == 1 && f.read(macros, 4) == 4;
    f.close();
    if (ok) touchCalValid = valid != 0;
    for (int i = 0; i < 4; i++) if (macros[i] >= (int)NUM_PART_PARAMS) macros[i] = (uint8_t)P_CUTOFF;
    return ok;
}
bool saveSettings() {
    uint8_t buf[4 + sizeof(touchCal) + 1 + 4];
    uint32_t m = MAGIC_SET;
    memcpy(buf, &m, 4);
    memcpy(buf + 4, touchCal, sizeof(touchCal));
    buf[4 + sizeof(touchCal)] = touchCalValid ? 1 : 0;
    memcpy(buf + 5 + sizeof(touchCal), macros, 4);
    return writeFile("/ww_settings.bin", buf, sizeof(buf), nullptr, 0);
}

bool begin(void (*log)(const char*)) {
    if (!bank) bank = (Slot*)calloc(WW_PATCH_SLOTS, sizeof(Slot));
    if (!bank) return false;
    mounted = LittleFS.begin(true);          // formats on first use
    if (!mounted) { buildFactoryBank(); refreshNames(); if (log) log("LITTLEFS MOUNT FAILED"); return false; }
    if (!readBank()) {
        if (log) log("FIRST BOOT: WRITING FACTORY BANK");
        buildFactoryBank();
        writeBank();
        writePatterns();
    } else if (!readPatterns()) {
        for (int i = 0; i < WW_PATTERN_SLOTS; i++) { pats[i].len = 16; pats[i].div = 9; pats[i].swing = 0; pats[i].transpose = 0;
            for (int s = 0; s < WW_SEQ_STEPS; s++) pats[i].st[s] = {STEP_REST, 100, 60, 100, 0}; }
        demoPattern(pats[0]);
    }
    readSettings();
    refreshNames();
    return true;
}

bool slotUsed(int slot) { return bank && slot >= 0 && slot < WW_PATCH_SLOTS && bank[slot].used; }

bool loadPatch(int slot, uint8_t part) {
    if (!bank || slot < 0 || slot >= WW_PATCH_SLOTS) return false;
    const Slot& sl = bank[slot];
    if (!sl.used) { ww::initPart(part); ww::part[part & 1].slot = (int16_t)slot; return true; }
    ww::loadPart(part, sl.v, NUM_PART_PARAMS, sl.name, (int16_t)slot);
    return true;
}

bool savePatch(int slot, uint8_t part, const char* name) {
    if (!bank || slot < 0 || slot >= WW_PATCH_SLOTS) return false;
    Slot& sl = bank[slot];
    memcpy(sl.v, ww::part[part & 1].p, sizeof(sl.v));
    memset(sl.name, 0, sizeof(sl.name));
    strncpy(sl.name, name && name[0] ? name : ww::part[part & 1].name, 12);
    sl.used = 1;
    strncpy(ww::part[part & 1].name, sl.name, 12);
    ww::part[part & 1].slot = (int16_t)slot;
    ww::part[part & 1].edited = false;
    refreshNames();
    return mounted ? writeBank() : false;
}

bool loadPattern(int slot, uint8_t part) {
    if (slot < 0 || slot >= WW_PATTERN_SLOTS) return false;
    ww::pattern[part & 1] = pats[slot];
    return true;
}
bool savePattern(int slot, uint8_t part) {
    if (slot < 0 || slot >= WW_PATTERN_SLOTS) return false;
    pats[slot] = ww::pattern[part & 1];
    return mounted ? writePatterns() : false;
}

// ------------------------------------------------------------------ session
struct SessionHdr { uint32_t magic; uint16_t np, ng; };
struct SessionPart { int16_t v[NUM_PART_PARAMS]; char name[13]; int16_t slot; };

bool saveSession() {
    if (!mounted) return false;
    static uint8_t buf[sizeof(SessionHdr) + sizeof(int16_t) * NUM_GLOBAL_PARAMS + sizeof(SessionPart) * 2 + sizeof(Pattern) * 2 + 4];
    size_t o = 0;
    SessionHdr h = {MAGIC_SES, NUM_PART_PARAMS, NUM_GLOBAL_PARAMS};
    memcpy(buf + o, &h, sizeof(h)); o += sizeof(h);
    memcpy(buf + o, ww::gp, sizeof(int16_t) * NUM_GLOBAL_PARAMS); o += sizeof(int16_t) * NUM_GLOBAL_PARAMS;
    for (int pi = 0; pi < 2; pi++) {
        SessionPart sp;
        memcpy(sp.v, ww::part[pi].p, sizeof(sp.v));
        memcpy(sp.name, ww::part[pi].name, 13);
        sp.slot = ww::part[pi].slot;
        memcpy(buf + o, &sp, sizeof(sp)); o += sizeof(sp);
    }
    memcpy(buf + o, ww::pattern, sizeof(Pattern) * 2); o += sizeof(Pattern) * 2;
    memcpy(buf + o, macros, 4); o += 4;
    return writeFile("/ww_session.bin", buf, o, nullptr, 0);
}

bool loadSession() {
    if (!mounted) return false;
    File f = LittleFS.open("/ww_session.bin", "r");
    if (!f) return false;
    SessionHdr h;
    bool ok = f.read((uint8_t*)&h, sizeof(h)) == sizeof(h) && h.magic == MAGIC_SES &&
              h.np == NUM_PART_PARAMS && h.ng == NUM_GLOBAL_PARAMS;   // layout changed -> ignore old session
    if (ok) {
        int16_t g[NUM_GLOBAL_PARAMS];
        ok = f.read((uint8_t*)g, sizeof(g)) == sizeof(g);
        SessionPart sp[2];
        ok = ok && f.read((uint8_t*)sp, sizeof(sp)) == sizeof(sp);
        Pattern pt[2];
        ok = ok && f.read((uint8_t*)pt, sizeof(pt)) == sizeof(pt);
        uint8_t mc[4];
        bool haveMacros = ok && f.read(mc, 4) == 4;
        if (ok) {
            for (int i = 0; i < NUM_GLOBAL_PARAMS; i++) ww::setParam(SC_GLOBAL, (uint8_t)i, g[i], SRC_LOAD);
            for (int pi = 0; pi < 2; pi++) {
                sp[pi].name[12] = 0;
                ww::loadPart((uint8_t)pi, sp[pi].v, NUM_PART_PARAMS, sp[pi].name, sp[pi].slot);
                ww::pattern[pi] = pt[pi];
            }
            if (haveMacros) for (int i = 0; i < 4; i++) macros[i] = mc[i] < (int)NUM_PART_PARAMS ? mc[i] : (uint8_t)P_CUTOFF;
        }
    }
    f.close();
    return ok;
}

bool factoryReset() {
    if (!bank) return false;
    buildFactoryBank();
    refreshNames();
    bool ok = mounted && writeBank() && writePatterns();
    if (mounted) LittleFS.remove("/ww_session.bin");
    return ok;
}

} // namespace store
