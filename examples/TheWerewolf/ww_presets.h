// =====================================================================================
//  THE WEREWOLF  -  Zombi SS          ww_presets.h : factory sounds
//  Each preset = INIT patch + the listed changes. Written to slots 0..N-1 on first
//  boot (or SYS > FACTORY RESET). Edit freely - they are just numbers.
// =====================================================================================
#pragma once
#include "ww_params.h"
#include "ww_engine.h"

struct PresetKV { uint8_t id; int16_t v; };
struct Preset   { const char* name; const PresetKV* kv; uint8_t n; };

#define PRESET(sym, ...) static const PresetKV sym[] = { __VA_ARGS__ };

// ---- POLY / PADS ------------------------------------------------------------------
PRESET(pr_midnight, {P_UNISON,2},{P_UDETUNE,280},{P_USPREAD,850},{P_O2FINE,6},{P_O2LVL,700},
    {P_CUTOFF,560},{P_RESO,200},{P_FENV,300},{P_FA,15},{P_FD,500},{P_FS,400},{P_FR,500},
    {P_AA,30},{P_AD,500},{P_AS,800},{P_AR,550},{P_FVEL,400},{P_MODMIX,500},{P_MODDEPTH,550},
    {P_DLYMIX,300},{P_REVSEND,550},{P_DRIFT,400})
PRESET(pr_fullmoon, {P_UNISON,2},{P_UDETUNE,320},{P_USPREAD,900},{P_O2FINE,9},{P_O2LVL,750},
    {P_CUTOFF,480},{P_RESO,150},{P_FENV,250},{P_FA,600},{P_FD,600},{P_FS,500},{P_FR,600},
    {P_AA,450},{P_AD,500},{P_AS,900},{P_AR,620},{P_MODMIX,550},{P_MODDEPTH,600},
    {P_REVSEND,650},{P_DLYMIX,200},{P_L2WAVE,1},{P_L2RATE,250},{P_L2DEPTH,250},{P_L2DEST,1},{P_DRIFT,450})
PRESET(pr_moonrise, {P_UNISON,2},{P_O2SEMI,7},{P_O2LVL,500},{P_NOISE,80},{P_FTYPE,1},
    {P_CUTOFF,350},{P_RESO,300},{P_FENV,400},{P_FA,800},{P_FD,900},{P_FS,700},{P_FR,800},
    {P_AA,700},{P_AD,800},{P_AS,1000},{P_AR,800},{P_L2WAVE,0},{P_L2RATE,200},{P_L2DEPTH,400},{P_L2DEST,1},
    {P_REVSEND,700},{P_DLYMIX,300},{P_DRIFT,600})
PRESET(pr_ghostchoir, {P_O2SEMI,12},{P_O2LVL,300},{P_NOISE,100},{P_FTYPE,3},{P_CUTOFF,560},{P_RESO,600},
    {P_FENV,0},{P_L2WAVE,0},{P_L2RATE,150},{P_L2DEPTH,200},{P_L2DEST,1},
    {P_AA,600},{P_AD,500},{P_AS,900},{P_AR,700},{P_MODMIX,650},{P_MODDEPTH,700},{P_REVSEND,750})
PRESET(pr_eclipse, {P_UNISON,2},{P_O2FINE,10},{P_O2LVL,750},{P_FTYPE,2},{P_CUTOFF,700},{P_RESO,50},{P_FENV,0},
    {P_AA,500},{P_AD,600},{P_AS,1000},{P_AR,600},{P_MODFX,3},{P_MODRATE,150},{P_MODDEPTH,500},{P_MODMIX,400},
    {P_REVSEND,500})
PRESET(pr_pulse, {P_O1WAVE,1},{P_O2WAVE,1},{P_O2FINE,8},{P_L1WAVE,1},{P_L1RATE,400},{P_L1DEPTH,600},{P_L1DEST,2},
    {P_CUTOFF,650},{P_RESO,200},{P_AA,120},{P_AD,400},{P_AS,850},{P_AR,450},{P_MODMIX,500},{P_REVSEND,450})
PRESET(pr_wolfpack, {P_UNISON,4},{P_UDETUNE,550},{P_USPREAD,1000},{P_O2FINE,12},{P_O2LVL,700},
    {P_CUTOFF,700},{P_RESO,120},{P_FENV,200},{P_AA,40},{P_AD,400},{P_AS,900},{P_AR,500},
    {P_MODMIX,500},{P_REVSEND,500},{P_DLYMIX,250})

// ---- KEYS / PLUCKS ----------------------------------------------------------------
PRESET(pr_bullet, {P_LEVEL,1000},{P_O1WAVE,1},{P_O1PW,300},{P_O2SEMI,12},{P_O2LVL,350},{P_CUTOFF,300},{P_RESO,400},
    {P_FENV,700},{P_FA,0},{P_FD,250},{P_FS,0},{P_FR,250},{P_AA,0},{P_AD,450},{P_AS,0},{P_AR,450},
    {P_MODMIX,300},{P_DLYMIX,400},{P_REVSEND,400})
PRESET(pr_cryptkeys, {P_O1WAVE,2},{P_O2WAVE,3},{P_O2SEMI,12},{P_O2LVL,400},{P_PMSRC,0},{P_PMDST,0},{P_PMAMT,250},
    {P_FTYPE,2},{P_CUTOFF,780},{P_RESO,50},{P_FENV,150},{P_AA,2},{P_AD,700},{P_AS,350},{P_AR,500},
    {P_FVEL,500},{P_VELAMP,700},{P_MODMIX,350},{P_REVSEND,350})
PRESET(pr_bloodorgan, {P_O1WAVE,3},{P_O2WAVE,3},{P_O2SEMI,12},{P_O2FINE,0},{P_O2LVL,700},{P_SUBLVL,300},
    {P_FTYPE,2},{P_CUTOFF,900},{P_RESO,0},{P_FENV,0},{P_AA,3},{P_AD,200},{P_AS,1000},{P_AR,120},
    {P_VELAMP,0},{P_MODRATE,600},{P_MODDEPTH,400},{P_MODMIX,500},{P_REVSEND,350},{P_COLOR,1},{P_COLAMT,150})
PRESET(pr_hollowbell, {P_O1WAVE,3},{P_O2WAVE,3},{P_O2SEMI,7},{P_O2FINE,0},{P_O2LVL,0},{P_PMSRC,0},{P_PMDST,0},{P_PMAMT,600},
    {P_FTYPE,2},{P_CUTOFF,1000},{P_RESO,0},{P_FENV,0},{P_AA,0},{P_AD,900},{P_AS,0},{P_AR,800},
    {P_REVSEND,600},{P_DLYMIX,300},{P_MODFX,0})
PRESET(pr_fangstab, {P_CHORD,6},{P_O2FINE,-10},{P_O2LVL,700},{P_CUTOFF,520},{P_RESO,300},{P_FENV,550},
    {P_FA,0},{P_FD,300},{P_FS,100},{P_FR,250},{P_AA,0},{P_AD,320},{P_AS,200},{P_AR,280},{P_DLYMIX,350},{P_REVSEND,450})
PRESET(pr_bonepluck, {P_LEVEL,1000},{P_O2WAVE,3},{P_O2SEMI,12},{P_O2LVL,0},{P_PMSRC,0},{P_PMDST,2},{P_PMAMT,450},
    {P_CUTOFF,350},{P_RESO,500},{P_FENV,500},{P_FA,0},{P_FD,200},{P_FS,0},{P_FR,200},{P_AA,0},{P_AD,350},{P_AS,0},{P_AR,300},
    {P_DLYMIX,350},{P_REVSEND,350})
PRESET(pr_tapedream, {P_O1WAVE,2},{P_O2WAVE,1},{P_O2SEMI,12},{P_O2LVL,300},{P_FTYPE,2},{P_CUTOFF,600},{P_DRIFT,900},
    {P_L1RATE,200},{P_L1DEPTH,150},{P_L1DEST,0},{P_COLOR,3},{P_COLAMT,300},{P_COLTONE,700},{P_MODMIX,400},{P_REVSEND,400},
    {P_AA,5},{P_AD,600},{P_AS,600},{P_AR,500})

// ---- LEADS --------------------------------------------------------------------------
PRESET(pr_howl, {P_MODE,2},{P_UNISON,3},{P_UDETUNE,300},{P_O2WAVE,1},{P_O2LVL,600},{P_GLIDE,350},
    {P_FTYPE,1},{P_CUTOFF,560},{P_RESO,450},{P_FDRIVE,350},{P_FENV,450},{P_FA,0},{P_FD,400},{P_FS,350},{P_FR,300},
    {P_AA,5},{P_AD,300},{P_AS,850},{P_AR,300},{P_L1DEPTH,220},{P_L1DELAY,550},
    {P_DLYMIX,350},{P_REVSEND,350},{P_MODFX,0})
PRESET(pr_brass, {P_UNISON,2},{P_UDETUNE,300},{P_O2FINE,-9},{P_O2LVL,750},{P_CUTOFF,400},{P_RESO,150},{P_FENV,550},
    {P_FA,180},{P_FD,450},{P_FS,450},{P_FR,350},{P_AA,120},{P_AD,400},{P_AS,900},{P_AR,350},
    {P_L1DEPTH,150},{P_L1DELAY,500},{P_REVSEND,400})
PRESET(pr_werewolf, {P_LEVEL,1000},{P_MODE,1},{P_O2WAVE,1},{P_O2SEMI,-12},{P_O2LVL,700},{P_SUBLVL,400},{P_FTYPE,1},
    {P_CUTOFF,450},{P_RESO,650},{P_FDRIVE,600},{P_FENV,300},{P_L2WAVE,2},{P_L2SYNC,7},{P_L2DEPTH,500},{P_L2DEST,1},
    {P_COLOR,2},{P_COLAMT,300},{P_AA,3},{P_AD,400},{P_AS,900},{P_AR,200},{P_MODFX,0},{P_DLYMIX,0},{P_REVSEND,200})
PRESET(pr_static, {P_O1LVL,300},{P_O2LVL,0},{P_NOISE,700},{P_FTYPE,3},{P_CUTOFF,600},{P_RESO,700},
    {P_L1WAVE,4},{P_L1RATE,750},{P_L1DEPTH,600},{P_L1DEST,1},{P_AA,300},{P_AD,500},{P_AS,800},{P_AR,700},
    {P_DLYSYNC,10},{P_DLYMIX,400},{P_DLYFBK,600},{P_REVSEND,600})

// ---- BASS / SEQUENCE ------------------------------------------------------------------
PRESET(pr_lycan, {P_LEVEL,1000},{P_MODE,1},{P_O2WAVE,1},{P_O2SEMI,-12},{P_O2FINE,0},{P_O2LVL,500},{P_SUBLVL,500},
    {P_CUTOFF,380},{P_RESO,350},{P_FDRIVE,450},{P_FENV,600},{P_FKEY,300},{P_FA,0},{P_FD,280},{P_FS,150},{P_FR,200},
    {P_AA,0},{P_AD,400},{P_AS,700},{P_AR,150},{P_COLOR,1},{P_COLAMT,300},{P_MODFX,0},{P_DLYMIX,0},{P_REVSEND,80},
    {P_DRIFT,150})
PRESET(pr_subhunter, {P_LEVEL,1000},{P_MODE,1},{P_O1WAVE,3},{P_O1LVL,900},{P_O2LVL,0},{P_SUBLVL,600},{P_FTYPE,2},{P_CUTOFF,450},
    {P_RESO,0},{P_FENV,0},{P_AA,2},{P_AD,300},{P_AS,900},{P_AR,120},{P_COLOR,1},{P_COLAMT,200},{P_MODFX,0},
    {P_DLYMIX,0},{P_REVSEND,0},{P_DRIFT,100})
PRESET(pr_acid, {P_LEVEL,1000},{P_MODE,2},{P_O2LVL,0},{P_CUTOFF,300},{P_RESO,750},{P_FDRIVE,400},{P_FENV,650},{P_FVEL,600},
    {P_FA,0},{P_FD,300},{P_FS,0},{P_FR,200},{P_AA,0},{P_AD,600},{P_AS,700},{P_AR,120},
    {P_COLOR,1},{P_COLAMT,350},{P_MODFX,0},{P_DLYMIX,300},{P_REVSEND,150})
PRESET(pr_outrun, {P_LEVEL,1000},{P_ARPON,1},{P_ARPMODE,0},{P_ARPDIV,9},{P_CHORD,1},{P_O2WAVE,1},{P_O2SEMI,-12},{P_O2LVL,400},
    {P_CUTOFF,430},{P_RESO,300},{P_FENV,400},{P_FA,0},{P_FD,200},{P_FS,100},{P_FR,150},
    {P_AA,0},{P_AD,250},{P_AS,500},{P_AR,120},{P_MODFX,0},{P_DLYMIX,200},{P_REVSEND,200})
PRESET(pr_stalker, {P_LEVEL,1000},{P_ARPON,1},{P_ARPMODE,2},{P_ARPDIV,9},{P_ARPOCT,2},{P_ARPGATE,400},{P_O2WAVE,1},{P_O2SEMI,7},
    {P_O2LVL,400},{P_CUTOFF,420},{P_RESO,550},{P_FENV,500},{P_FA,0},{P_FD,220},{P_FS,0},{P_FR,200},
    {P_AA,0},{P_AD,250},{P_AS,0},{P_AR,200},{P_DLYMIX,450},{P_DLYFBK,500},{P_REVSEND,400},
    {P_L2WAVE,0},{P_L2RATE,150},{P_L2DEPTH,300},{P_L2DEST,1})

#define PR(sym, nm) { nm, sym, (uint8_t)(sizeof(sym) / sizeof(PresetKV)) }
static const Preset FACTORY[] = {
    PR(pr_midnight,  "MIDNIGHT"),     PR(pr_fullmoon,  "FULL MOON"),    PR(pr_moonrise,  "MOONRISE"),
    PR(pr_ghostchoir,"GHOST CHOIR"),  PR(pr_eclipse,   "ECLIPSE STR"),  PR(pr_pulse,     "PULSE CHASER"),
    PR(pr_wolfpack,  "WOLF PACK"),    PR(pr_bullet,    "SILVER BULLT"), PR(pr_cryptkeys, "CRYPT KEYS"),
    PR(pr_bloodorgan,"BLOOD ORGAN"),  PR(pr_hollowbell,"HOLLOW BELL"),  PR(pr_fangstab,  "FANG STAB"),
    PR(pr_bonepluck, "BONE PLUCK"),   PR(pr_tapedream, "TAPE DREAM"),   PR(pr_howl,      "HOWL LEAD"),
    PR(pr_brass,     "GRAVE BRASS"),  PR(pr_werewolf,  "WEREWOLF"),     PR(pr_static,    "STATIC SWARM"),
    PR(pr_lycan,     "LYCAN BASS"),   PR(pr_subhunter, "SUB HUNTER"),   PR(pr_acid,      "ACID MOON"),
    PR(pr_outrun,    "OUTRUN BASS"),  PR(pr_stalker,   "NIGHT STALKR"),
};
static const int FACTORY_COUNT = sizeof(FACTORY) / sizeof(Preset);

// Fill a full parameter array from a preset
static inline void presetToValues(const Preset& pr, int16_t* out) {
    for (int i = 0; i < NUM_PART_PARAMS; i++) out[i] = PART_DEFS[i].defV;
    for (int i = 0; i < pr.n; i++) if (pr.kv[i].id < NUM_PART_PARAMS) out[pr.kv[i].id] = pr.kv[i].v;
}

// Demo bass line for part B (A minor, 303-ish): press PLAY on a fresh boot
static inline void demoPattern(Pattern& p) {
    static const uint8_t notes[16] = {45, 0xFF, 45, 57, 0xFF, 45, 43, 0xFF, 45, 0xFF, 48, 0xFF, 45, 50, 0xFF, 52};
    p.len = 16; p.div = 9; p.swing = 0; p.transpose = 0;
    for (int i = 0; i < 16; i++) {
        p.st[i].note = notes[i]; p.st[i].vel = 100; p.st[i].gate = 55; p.st[i].prob = 100; p.st[i].flags = 0;
    }
    p.st[0].flags = SF_ACCENT; p.st[8].flags = SF_ACCENT;
    p.st[3].flags = SF_SLIDE;  p.st[13].flags = SF_SLIDE | SF_ACCENT;
    p.st[6].prob = 70;
}
