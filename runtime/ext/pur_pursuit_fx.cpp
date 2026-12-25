// nfs5-web PUR-W: the PC wrapper's pursuit_fx.cpp (_mod 6b84805), moved car tables (runtime/pu_cars.h), game calls
// through GCall/GOrig (runtime/ext/pur_compat.h), hooks entered from runtime/pu_pur.c (pur_fx_* at the end). Code byte
// patches became patches/exe_v35.txt (siren slot, cop loop) and instruction hooks (siren slot, bank name, cop count).
#include "pur_compat.h"
#include "../pu_cars.h"
#include "pursuit_fx.h"
#include "pursuit_radio.h"
#include "hot_pursuit_menu.h"
#include "pursuit_rules.h"
#include "cop_ai.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

const uint32_t kSimTick      = 0x00606AC4;
// siren sound: slot = 6 + (parity & 2) at two sites; SuperCop pushes 9 separately
const uint32_t kSirenSlotA   = 0x004AAF26;   // and eax,2
const uint32_t kSirenSlotB   = 0x004AB008;   // and edx,2
// "SND_coll" in the race sound bank path ("<dir>[Lil]SND_coll.bnk", 004A8CD0)
const uint32_t kBankNameMov  = 0x004A8D63;   // mov edi, 005D1A20
char g_copBankName[16] = "SND_cop";
int g_copsWanted = -1;          // web: the cop count of this race setup (H_CheatCops), -1 = stock 4
int g_sirenSlot = 6;             // web: the siren slot for the next start / replay (US wail 6 / yelp 8)
inline bool GuestPtr(uint32_t p, uint32_t n) { return p >= 0x00400000u && p + n < 0x28000000u; }
// PUR11 regional sirens: the race banks are loaded by 004A8CD0 (cdecl, no
// arguments), called once at 004B6849; the bank name is chosen there by track.
const uint32_t kLoadBanks     = 0x004A8CD0;
const uint32_t kLoadBanksCall = 0x004B6849;
const uint32_t kTrackName     = 0x00657444;
// siren start 004AAE90(channel, supercop), called at 004A75E9 / 004A7D51; the
// slot immediates of its play (add eax,6) and of the replay in the update
// 004AAFB0 (add edx,6)
const uint32_t kSirenStart    = 0x004AAE90;
const uint32_t kSirenStartA   = 0x004A75E9;
const uint32_t kSirenStartB   = 0x004A7D51;
const uint32_t kSirenImmStart = 0x004AAF2B;
const uint32_t kSirenImmLoop  = 0x004AB00D;
const uint32_t kSirenVoices   = 0x006562E8;   // voice of channel c at [+8*c]
// light bar
const uint32_t kUpdateLights = 0x005B3638;   // R3DCar vtable slot -> 00439360
const uint32_t kUpdateFn     = 0x00439360;
// glow quads of car lamps: cdecl(rec, matrix ptr = sim+41C, ?, intensity); a quad
// faces along cross(axis2, axis1) and fades out when seen from behind
const uint32_t kGlowFn      = 0x0043CDD0;
const uint32_t kGlowCallA   = 0x0043DA77;
const uint32_t kGlowCallB   = 0x0043DD62;
const uint32_t kCars        = CARS_L_CARS;
const uint32_t kCarCount    = 0x005E8B58;
// Quick Race pursuit: the two reads of cheat bit 5 ("fuzzyfuz")
const uint32_t kCheatFn      = 0x004D8790;
const uint32_t kCheatRaceType = 0x004EB4FF;  // FUN_004EB470: RACE_TYPE = bit5 ? 1 : 0
const uint32_t kCheatCops    = 0x004ED1A7;   // FUN_004ECF00: add cop cars + COPS
const uint32_t kCopCountImm  = 0x004ED1D1;   // mov dword [esp+30h], 4
const uint32_t kCopLoopImm   = 0x004ED279;   // cmp ebx, 4
// PUR9 Hot Pursuit, FE side of FUN_004ECF00's Quick Race cop loop: the track record
// (call 004FC0B0 at 004ED1D9) and each cop's model id from its +8A list (call
// 004F43A0 at 004ED203); the setup stream writer FUN_004EDB20(key, &stream, value)
// (the race takes the last value of a key): traffic 0x16, skill 0x12.
const uint32_t kTrackRecCall = 0x004ED1D9;
const uint32_t kTrackRecFn   = 0x004FC0B0;
const uint32_t kCopModelCall = 0x004ED203;
const uint32_t kCopModelFn   = 0x004F43A0;
const uint32_t kSetupKey     = 0x004EDB20;
// Track records after the race: a results method (vtable slot 005B32B8 = 00433A20,
// thiscall) inserts the player's race time car+CD8 (sprint) or best lap car+CFC
// (circuit) into the 8 records 00657498 / 006574B8; a zero time is skipped.
// PUR9 phase 2, the player as a cop:
//  - FE: the player's car is created by 004EE3B0 (thiscall, the car record first)
//    inside the setup serialiser 004EB710, before 004ECF00 reads the opponent
//    count; a police record (+1F4 word 2) -> 3 AI racers;
//  - race: the cars are classified by 0040F160 (call 00411241) from their setup
//    block (+558, class at +8: 1 human, 0x40 HumanCop); a human whose fe car[0]
//    file is a police model becomes HumanCop 0x41 (+52C 0x200, still in the racer
//    lists);
//  - siren: the player's own car audio 004A7660(k) (call 004A8225, car at
//    [00655F50 + 0x50*k]) plays the siren (slot car index + 4) for a car with +52C
//    0x20 and +ECC bit 2 - both are set for the duration of that call while the
//    player's siren is on (key, default H; 004A7080 is the 4 nearest AI cars).
//    The cop's horn (+D86) is silenced there and toggles the siren too.
const uint32_t kCarInstFn = 0x004EE3B0;
const uint32_t kCarInstCalls[3] = { 0x004EB852, 0x004EB911, 0x004EB9A0 };
const uint32_t kClassifyCall = 0x00411241;
const uint32_t kClassifyFn = 0x0040F160;
const uint32_t kPlayerAudioFn = 0x004A7660;
const uint32_t kPlayerAudioCall = 0x004A8225;
const uint32_t kPlayerAudioCars = 0x00655F50;      // car of local player k at [+0x50*k]
const uint32_t kFeCar0File = CARS_INFO + 0x228;  // fe car[0].filename
// The lap / finish update of a normal race car, 00416310(car) (call 00416A14): the
// player cop must not finish the race by driving its laps.
const uint32_t kLapCall = 0x00416A14;
const uint32_t kLapFn   = 0x00416310;
const uint32_t kRecordsSlot  = 0x005B32B8;
const uint32_t kRecordsFn    = 0x00433A20;
const uint32_t kRaceTypeG    = 0x006573EC;
// HUD
const uint32_t kHudFlushCall = 0x00425B1A;   // call 0041A330 right after the wrong-way message
const uint32_t kHudFlush     = 0x0041A330;
const uint32_t kQueueText    = 0x00419E10;
const uint32_t kWrongWay     = 0x0060CA0C;   // -> HWrongWay; +10 text visual (+04/+08 x/y, +14 font, +24 colour)
const uint32_t kPerps        = CARS_L_RACER;
const uint32_t kPerpCount    = 0x005E8AE8;
const uint32_t kPlayerPerp   = 0x0065741C;   // the player's index in the pursuable list

PursuitFxConfig g_cfg;
bool g_installed = false;
unsigned g_faults = 0;
bool g_hudLogged = false;

template <class T> T Rd(int base, int off) { return *(const T*)(uintptr_t)(base + off); }
template <class T> void Wr(int base, int off, T v) { *(T*)(uintptr_t)(base + off) = v; }


bool IsCall(uint32_t site, uint32_t target) {
    const uint8_t* p = (const uint8_t*)(uintptr_t)site;
    int32_t rel;
    memcpy(&rel, p + 1, 4);
    return p[0] == 0xE8 && site + 5 + (uint32_t)rel == target;
}


// ------------------------------------------------------------ light bar ---

using UpdateFn = void(__thiscall*)(int self);

bool g_playerSiren = false;      // PUR9: the player cop's siren / light bar (key)

void SirenLamps(int self) {
    const int sim = Rd<int>(self, 0xF4);
    if (!sim || !(Rd<uint32_t>(sim, 0x52C) & 0x220)) return;         // cop cars only (0x200: the player's)
    uint8_t* lamps = Rd<uint8_t*>(self, 0x2D4);
    if (!lamps) return;
    const bool on = (Rd<uint32_t>(sim, 0x52C) & 0x200)
                        ? (sim == PursuitRules_HumanCop() ? g_playerSiren : NetPursuit_RemoteSiren(Rd<int>(sim, 0x520)))
                                                      : (Rd<uint32_t>(sim, 0xECC) & 2) != 0;   // chasing
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    const uint32_t half = (uint32_t)(64.0f / (2.0f * (g_cfg.blinkHz > 0.5f ? g_cfg.blinkHz : 0.5f)));
    const bool phase = ((tick / (half ? half : 1)) & 1) != 0;
    static bool logged = false;
    if (on && !logged && g_cfg.log) {
        logged = true;
        Log("PUR4 light bar: first chasing cop car %d lit (lamps 12/13 alternate)", Rd<int>(sim, 0x520));
    }
    lamps[12] = (uint8_t)(on && !phase);   // blue
    lamps[13] = (uint8_t)(on && phase);    // red
}

void __fastcall H_UpdateLights(int self, int) {
    GOrigThis(kUpdateFn, (uint32_t)self);
    __try { SirenLamps(self); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR4 light bar: fault");
    }
}

// Siren glows from behind: GlareSiren1/2 are lamp channels 12/13 (record byte
// +4E). The quad only faces forward, so a cop ahead of the player showed no
// light bar. A second draw with axis1 negated faces backwards.
using GlowFn = void(__cdecl*)(float* rec, int matrix, int a3, float intensity);
unsigned g_glowCalls = 0, g_glowCop[CARS_MAX] = {}, g_glowOther[CARS_MAX] = {}, g_glowRear = 0;
bool g_glowLogged = false;

int CarOfMatrix(int matrix) {
    const int n = *(const int*)(uintptr_t)kCarCount;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(kCars + 4 * i);
        if (car && Rd<int>(car, 0x41C) == matrix) return car;
    }
    return 0;
}

void GlowRear(float* rec, int matrix, int a3, float intensity) {
    const uint8_t ch = ((const uint8_t*)rec)[0x4E];
    const int car = CarOfMatrix(matrix);
    const bool cop = car && ((Rd<uint32_t>(car, 0x52C) & 0x20) ||
                             ((Rd<uint32_t>(car, 0x52C) & 0x200) && car != PursuitRules_HumanCop()));   // HPNET1: another police player
    ++g_glowCalls;
    (cop ? g_glowCop : g_glowOther)[ch & 15]++;
    if (!g_glowLogged && g_glowCalls >= 20000 && g_cfg.log) {
        g_glowLogged = true;
        char buf[256];
        int n = snprintf(buf, sizeof buf, "PUR4 glows: %u calls; channel histogram cop:", g_glowCalls);
        for (int i = 0; i < CARS_MAX; ++i) if (g_glowCop[i]) n += snprintf(buf + n, sizeof buf - n, " %d=%u", i, g_glowCop[i]);
        n += snprintf(buf + n, sizeof buf - n, " other:");
        for (int i = 0; i < CARS_MAX; ++i) if (g_glowOther[i]) n += snprintf(buf + n, sizeof buf - n, " %d=%u", i, g_glowOther[i]);
        Log("%s; rear copies %u", buf, g_glowRear);
    }
    if (!cop || (ch != 12 && ch != 13)) return;
    float copy[24];
    memcpy(copy, rec, sizeof copy);
    copy[4] = -copy[4]; copy[5] = -copy[5]; copy[6] = -copy[6];
    ++g_glowRear;
    GOrig(kGlowFn, copy, matrix, a3, intensity);
}

void __cdecl H_Glow(float* rec, int matrix, int a3, float intensity) {
    GOrig(kGlowFn, rec, matrix, a3, intensity);
    __try { GlowRear(rec, matrix, a3, intensity); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR4 glow: fault");
    }
}

// ------------------------------------------------------- Quick Race cops ---

using CheatFn = char(__cdecl*)(int bit);

// Pursuit in a Quick Race: chosen as Hot Pursuit in the menu (PUR9), or every Quick Race
// with the old test switch [pursuit] quick_race=1.
// NET2: a network game (Game.GameType 3, [006573E8] == 3) whose MODE combo says
// "hot pursuit" (race_modes, value 2) is a pursuit too.
bool NetHotPursuit() { return *(const int*)(uintptr_t)0x006573E8 == 3 && RaceModes_Current() == 2; }
bool HpActive() { return g_cfg.quickRace || HotPursuit_Selected() || NetHotPursuit(); }

char __cdecl H_CheatRaceType(int bit) {
    const char stock = (char)GOrig(kCheatFn, bit);
    return (char)(stock || (bit == 5 && HpActive()));
}

// FUN_004ECF00 adds the cops at car index [esp+28h] + [esp+34h] (racers so
// far, as read at 004ED1DE after five pushes). carInfo has 9 slots and the
// setup apply has no bounds check; worse, car index 7 always comes out as a
// racer whatever its class (race_test: 3 opponents + 4 cops -> car 7 flags
// 0x10B), and the minimap 00433110 then reads the racer list at car index 7 ->
// null -> crash at 0043315C. So cops + racers stay <= 7.
// Hot Pursuit race setup (PUR9): no traffic, Expert, cops by the track's country.

using SetupKeyFn = void(__cdecl*)(int key, int* stream, int value);
int g_hpTrackRec = 0;
unsigned g_hpModelLogs = 0;

using TrackRecFn = int(__cdecl*)(int mode, void* a, void* b, void* c, void* d);
float g_hpFieldIx = 0.0f;           // PUR14: the strongest racer of this race (police car choice)

int __cdecl H_TrackRec(int mode, void* a, void* b, void* c, void* d) {
    const int rec = (int)GOrig(kTrackRecFn, mode, a, b, c, d);
    g_hpTrackRec = rec;
    g_hpFieldIx = 0.0f;
    if (HpActive() && !NetHotPursuit() && g_cfg.copStrongIx > 0.0f) {   // network: NetPursuit_AfterBuild
        char who[256] = {};
        const int opponents = HotPursuit_NumOpponents();
        g_hpFieldIx = PurSpFieldIndex(opponents < 0 ? 7 : opponents, who, sizeof who);
        if (g_cfg.log)
            Log("PUR14 police cars: %d opponents,%s strongest IX %.0f -> %s (strong above %.0f)",
                opponents, who, g_hpFieldIx,
                g_hpFieldIx <= 0.0f ? "the track's list" : g_hpFieldIx > g_cfg.copStrongIx ? "993 Turbo" : "930 Turbo",
                g_cfg.copStrongIx);
    }
    return rec;
}

// cop models: 219 cop993 / 131 Cop930 (French), 220 cop993_German / 211 Cop930_german
using CopModelFn = int(__cdecl*)(int id);
int __cdecl H_CopModel(int id) {
    int out = id;
    __try {
        if (HpActive() && g_hpTrackRec) {
            const char* name = (const char*)(uintptr_t)(g_hpTrackRec + 8);
            out = id = PursuitFx_CopFor(id, g_hpFieldIx);
            const bool german = _strnicmp(name, "germany", 7) == 0 || _strnicmp(name, "forest", 6) == 0 ||
                                _strnicmp(name, "autobahn", 8) == 0;
            if (german) { if (id == 219) out = 220; else if (id == 131) out = 211; }
            else { if (id == 220) out = 219; else if (id == 211) out = 131; }
            if (g_cfg.log && ++g_hpModelLogs <= 16)
                Log("PUR9 hot pursuit: track '%.31s' (%s) cop model %d -> %d", name, german ? "German" : "French", id, out);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return (int)GOrig(kCopModelFn, out);
}

// No track records from a Hot Pursuit race (user): hide the player's times from
// the insertion, then put them back for the results screen.
using RecordsFn = void(__thiscall*)(int self);
void __fastcall H_Records(int self, int) {
    int car = 0, cd8 = 0, cfc = 0;
    bool hid = false;
    __try {
        if (HpActive() && *(const int*)(uintptr_t)kRaceTypeG == 1) {
            const int pi = *(const int*)(uintptr_t)kPlayerPerp;
            car = (pi >= 0 && pi < CARS_MAX) ? *(const int*)(uintptr_t)(kPerps + 4 * pi) : 0;
            if (car) {
                cd8 = Rd<int>(car, 0xCD8); cfc = Rd<int>(car, 0xCFC);
                Wr<int>(car, 0xCD8, 0); Wr<int>(car, 0xCFC, 0);
                hid = true;
                if (g_cfg.log) Log("PUR9 hot pursuit: no track record (race %d, best lap %d)", cd8, cfc);
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    GOrigThis(kRecordsFn, (uint32_t)self);
    if (hid) { __try { Wr<int>(car, 0xCD8, cd8); Wr<int>(car, 0xCFC, cfc); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
}

// ---- the player as a cop (PUR9 phase 2) ----
bool g_sirenKeyDown = false;
unsigned g_copLogs = 0;

using CarInstFn = int(__thiscall*)(int self, int rec, int a, int b, int c, int d, int e, int f);
int __fastcall H_CarInst(int self, int, int rec, int a, int b, int c, int d, int e, int f) {
    __try {
        if (HotPursuit_Selected() && rec) {
            const bool cop = *(const int16_t*)(uintptr_t)(rec + 0x1F4) == 2;
            HotPursuit_SetOpponents(cop ? 3 : 2);
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return (int)GOrigThis(kCarInstFn, (uint32_t)self, rec, a, b, c, d, e, f);
}

using ClassifyFn = void(__cdecl*)(int car);
void __cdecl H_Classify(int car) {
    __try {
        if (g_cfg.log && NetPursuit_Active()) {
            const int* b = *(int* const*)(uintptr_t)(car + 0x558);
            if (b) Log("NET2: classify car %d class %X file '%.15s'", Rd<int>(car, 0x520), b[2], (const char*)b + 0x228);
        }
        if (HpActive() && *(const int*)(uintptr_t)kRaceTypeG == 1) {
            int* blk = *(int* const*)(uintptr_t)(car + 0x558);
            const char* file = blk ? (const char*)blk + 0x228 : "";   // the car's own model (NET2: other players' too)
            if (blk && (blk[2] & 1) && !(blk[2] & 0x40) && _strnicmp(file, "cop", 3) == 0) {
                blk[2] |= 0x40;                                  // HumanCop
                g_playerSiren = true;                            // user: the cop starts with the siren on
                if (g_cfg.log) Log("PUR9 player cop: '%.31s' -> class HumanCop (0x%X)", file, blk[2]);
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    GOrig(kClassifyFn, car);
}

using PlayerAudioFn = void(__cdecl*)(int k);
bool g_hornDown = false;      // the cop's horn (+D86) as seen by the audio
void __cdecl H_PlayerAudio(int k) {
    int car = 0;
    uint32_t f52c = 0, fecc = 0;
    uint8_t horn = 0;
    bool mod = false;
    __try {
        car = (k >= 0 && k < 4) ? *(const int*)(uintptr_t)(kPlayerAudioCars + 0x50 * k) : 0;
        if (car && (Rd<uint32_t>(car, 0x52C) & 0x200)) {
            f52c = Rd<uint32_t>(car, 0x52C);
            fecc = Rd<uint32_t>(car, 0xECC);
            horn = Rd<uint8_t>(car, 0xD86);
            g_hornDown = horn != 0;
            const bool on = g_playerSiren || g_cfg.sirenTest;
            Wr<uint32_t>(car, 0x52C, f52c | 0x20);
            Wr<uint32_t>(car, 0xECC, on ? (fecc | 2u) : (fecc & ~2u));
            Wr<uint8_t>(car, 0xD86, 0);                          // a cop has a siren, not a horn
            mod = true;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    GOrig(kPlayerAudioFn, k);
    if (mod) {
        __try { Wr<uint32_t>(car, 0x52C, f52c); Wr<uint32_t>(car, 0xECC, fecc); Wr<uint8_t>(car, 0xD86, horn); }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
}

// The cop still needs its race progress (+AF8 -> +B54 every second in 00417010,
// the position board's gaps are B54 - the player's B54), so the update runs with
// 99 laps and a finish is undone.
using LapFn = void(__cdecl*)(int car);
void __cdecl H_Lap(int car) {
    bool cop = false;
    int laps = 0;
    __try {
        // HPNET1: also in the 4 s between the team's result and the end of the player's race (its place and time were a
        // finisher's then, and the summary listed the police player as "3:08.12")
        cop = (Rd<uint32_t>(car, 0x52C) & 0x200) && Rd<int>(car, 0xB50) == 0;
        if (cop) { laps = *(int*)(uintptr_t)0x006573F0; *(int*)(uintptr_t)0x006573F0 = 99; }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) { cop = false; }
    // web PUR-W: 00416630 stores the lap time at car +B28 + 4 * lap (+B20) unchecked; the stock race ends by lap 8, a cop
    // laps on: lap 8 wrote its race position (+B48), and the network position board (0042B000) read its row past the end
    // (crash / hang when the player cop crossed the line). The dword that store hits is kept.
    const int lap = cop ? Rd<int>(car, 0xB20) : 0;
    const bool past = cop && lap >= 8 && lap < 100;
    const uint32_t kept = past ? Rd<uint32_t>(car, 0xB28 + 4 * lap) : 0;
    GOrig(kLapFn, car);
    if (past) Wr<uint32_t>(car, 0xB28 + 4 * lap, kept);
    if (cop) {
        __try {
            *(int*)(uintptr_t)0x006573F0 = laps;
            if (Rd<int>(car, 0xB50) != 0) { Wr<int>(car, 0xB50, 0); Wr<int>(car, 0xB14, 0); }   // a cop does not finish
        }
        __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
}

// Position board (HPosition, object at 0060CA24): the value of each row is drawn by
// 004312B0 at 0042B4CC from the row text buffer obj+0x123+12*perp; a car out of the
// race (arrested / B50 3 or 1) reads DNF instead of its frozen distance.
const uint32_t kBoardValueCall = 0x0042B4CC;
const uint32_t kTextVisualDraw = 0x004312B0;
using TextDrawFn = void(__thiscall*)(int self, const char* text, int a, int b, int c);
void __fastcall H_BoardValue(int self, int, const char* text, int a, int b, int c) {
    __try {
        const int hpos = *(const int*)(uintptr_t)0x0060CA24;
        const int n = *(const int*)(uintptr_t)kPerpCount;
        const int off = hpos ? (int)((uintptr_t)text - (uintptr_t)(hpos + 0x123)) : -1;
        if (off >= 0 && off % 12 == 0 && off / 12 < n && off / 12 < 16) {
            const int car = *(const int*)(uintptr_t)(kPerps + 4 * (off / 12));
            if (car) {
                const int b50 = Rd<int>(car, 0xB50);
                PursuitState rs;
                const bool arrested = PursuitRules_Get(Rd<int>(car, 0x520), &rs) && rs.arrested;
                if (arrested || b50 == 3 || b50 == 1) text = "DNF";
                if (NetPursuit_Active() && (Rd<uint32_t>(car, 0x52C) & 0x200)) text = "COP";   // HPNET1: a police player
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    GOrigThis(kTextVisualDraw, (uint32_t)self, text, a, b, c);
}

bool GameFocused() {
    return true;
}

void SirenKeyTick() {
    const bool down = (g_cfg.sirenKey && GameFocused() && (GetAsyncKeyState(g_cfg.sirenKey) & 0x8000) != 0) || g_hornDown;
    if (down && !g_sirenKeyDown && PursuitRules_HumanCop()) {
        g_playerSiren = !g_playerSiren;
        if (g_cfg.log && ++g_copLogs <= 40) Log("PUR9 player cop: siren %s", g_playerSiren ? "on" : "off");
    }
    g_sirenKeyDown = down;
}

char __cdecl H_CheatCops(int bit) {
    const char stock = (char)GOrig(kCheatFn, bit);
    const bool want = stock || (bit == 5 && HpActive());
    if (!want || bit != 5) return (char)want;
    const uint8_t* frame = (const uint8_t*)(uintptr_t)(pur_esp() + 8);   // esp before push 5
    const int racers = *(const int*)(frame + 0x14) + *(const int*)(frame + 0x20);
    const bool eight = RaceCars8_Enabled();   // PUR9a: up to 5 cops / 8 cars (PUR9-eight-cars.md)
    int cops = (eight ? 8 : 7) - racers;
    if (cops > (eight ? 5 : 4)) cops = eight ? 5 : 4;
    if (cops < 0) cops = 0;
    g_copsWanted = cops;           // web: hooks 004ED1D9 ([esp+30h]) and 004ED279 (loop end), runtime/pu_pur.c
    if (g_cfg.log) Log("PUR4 quick race pursuit: %d racers, %d cop cars", racers, cops);
    if (HpActive()) {
        // the setup stream of FUN_004ECF00 (param_1 at [esp+40] at the cheat call): no traffic, Expert
        int* stream = *(int* const*)(frame + 0x40);
        if (stream) {
            GCall(kSetupKey, 0x16, stream, 0);
            GCall(kSetupKey, 0x12, stream, 2);
            if (g_cfg.log) Log("PUR9 hot pursuit: traffic 0, skill Expert written to the race setup");
        }
    }
    return (char)(cops > 0);
}

// ------------------------------------------------------------------ HUD ---

using QueueFn = void(__cdecl*)(const char* text, uint32_t argb, float x, float y, int z,
                               float scale, int font, float sx, float sy);
using FlushFn = void(__cdecl*)();

char g_lines[4][48];

// test: one dump of the HUD objects (globals near HWrongWay) and the HUD space size
void HudProbe() {
    static bool done = false;
    if (done || !g_cfg.carProbe) return;
    if (*(const uint32_t*)(uintptr_t)kSimTick < 0x1C0 + 128) return;
    done = true;
    Log("HUDPROBE space %d x %d", *(const int*)(uintptr_t)0x00619784, *(const int*)(uintptr_t)0x00619788);
    for (uint32_t g = 0x00608000; g < 0x00620000; g += 4) {
        const uint32_t p = *(const uint32_t*)(uintptr_t)g;
        if (p < 0x00700000 || p > 0x7FFF0000 || !GuestPtr(p, 0xD0)) continue;
        const uint32_t vt = *(const uint32_t*)(uintptr_t)p;
        if (vt < 0x005B2700 || vt > 0x005B3600) continue;
        const int* q = (const int*)(uintptr_t)p;
        Log("HUDPROBE %08X -> %08X vt %08X  i4..i13 %d %d %d %d %d %d %d %d %d %d  f34 %.1f %.1f  c1 %d", g, p, vt,
            q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], q[9], q[10], (double)((const float*)q)[13],
            (double)((const float*)q)[14], (int)((const uint8_t*)q)[0xC1]);
    }
}

// The pursuit block (PUR9, 2026-10-15): a tray like the game's own HUD panels,
// bottom centre of the HUD space ([00619784] x [00619788], 640 x 480 virtual, so the
// same place at any resolution). The panels (HTray 005B3318 and its HTime /
// HPosition / HGear ...) draw a quad 00419F90(16 floats x,y,0,1 per corner, 4 ARGB)
// black with alpha 63 at the top and 255 at the bottom, their label / value text
// visuals at +C4 / +C8 (font +14, colour +24) and the scheme colour 004204F0. The
// HUD elements live in the globals 0060C9F0..0060CA40 (x +24, y +28, w +10, h +14,
// +8 bit 2 = shown); the block moves up over a shown element it would cover.
// One-off events (BUSTED, ESCAPED, TICKET, the cop result) take the first row of the
// block in their colour (user 2026-10-16: the big centre text, scale 2, left the text
// renderer's scale state on and every HUD text grew).
const uint32_t kTrayQuad    = 0x00419F90;
const uint32_t kTextBox     = 0x0053ECE0;
const uint32_t kSchemeColor = 0x004204F0;
const uint32_t kHudW = 0x006C1F00, kHudH = 0x006C1F04;   // web: the HUD's virtual size (runtime/pu_ext.c HUD_VW / HUD_VH)
const uint32_t kHudTime = 0x0060CA1C;          // HTime: the style (fonts, colours) of the panels
const uint32_t kHudTimeVt = 0x005B31A0;

struct HudStyle { int labelFont = 0, valueFont = 0; uint32_t labelArgb = 0xFFB4B4B4u, valueArgb = 0xFFFAB400u, hi = 0xCCFAB400u; };

void GetHudStyle(HudStyle& s, int fallbackFont) {
    s.labelFont = s.valueFont = fallbackFont;
    const int ht = *(const int*)(uintptr_t)kHudTime;
    // web PUR-W online: a network race does not set up HTime (no time panel; its label colour stays 0 and its font is
    // the broken one of ON1's "font with no name"), so the block keeps the wrong-way message's font and its own colours
    const int lab0 = ht && Rd<uint32_t>(ht, 0) == kHudTimeVt ? Rd<int>(ht, 0xC4) : 0;
    if (lab0 && (Rd<uint32_t>(lab0, 0x24) & 0xFFFFFFu) != 0) {
        const int lab = Rd<int>(ht, 0xC4), val = Rd<int>(ht, 0xC8);
        if (lab && Rd<int>(lab, 0x14)) { s.labelFont = Rd<int>(lab, 0x14); s.labelArgb = Rd<uint32_t>(lab, 0x24) | 0xFF000000u; }
        if (val && Rd<int>(val, 0x14)) { s.valueFont = Rd<int>(val, 0x14); s.valueArgb = Rd<uint32_t>(val, 0x24) | 0xFF000000u; }
    }
    s.hi = GCall(kSchemeColor);
}

void Quad(float x, float y, float w, float h, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3) {
    float v[16] = { x, y, 0, 1, x + w, y, 0, 1, x + w, y + h, 0, 1, x, y + h, 0, 1 };
    uint32_t c[4] = { c0, c1, c2, c3 };
    GCall(kTrayQuad, v, c);
}

// bottom centre, above any shown HUD element it would cover
void BlockPos(float w, float h, float& x, float& y) {
    const float W = (float)*(const int*)(uintptr_t)kHudW, H = (float)*(const int*)(uintptr_t)kHudH;
    x = (W - w) * 0.5f + (float)g_cfg.hudDx;
    y = H - h - 1.0f + (float)g_cfg.hudDy;
    for (int pass = 0; pass < 4; ++pass) {
        bool moved = false;
        for (uint32_t g = 0x0060C9F0; g <= 0x0060CA40; g += 4) {
            const int o = *(const int*)(uintptr_t)g;
            if (!o || !GuestPtr((uint32_t)o, 0x30)) continue;
            const uint32_t vt = Rd<uint32_t>(o, 0);
            if (vt < 0x005B2700 || vt > 0x005B3600) continue;
            if (!(Rd<int>(o, 8) & 2)) continue;
            const float ex = (float)Rd<int>(o, 0x24), ey = (float)Rd<int>(o, 0x28);
            const float ew = (float)Rd<int>(o, 0x10), eh = (float)Rd<int>(o, 0x14);
            if (ew <= 0 || eh <= 0 || ew > W || eh > H) continue;
            if (x < ex + ew && ex < x + w && y < ey + eh && ey < y + h && ey > H * 0.5f) {
                y = ey - h - 1.0f;                          // over it
                moved = true;
            }
        }
        if (!moved) break;
    }
}

void Text(const char* s, uint32_t argb, float x, float y, int font) {
    GCall(kQueueText, s, argb, x, y, 0, 1.0f, font, 1.0f, 1.0f);
}

// the width of a line in HUD units (0053ECE0: a font's text box; the queue's font is a visual's: +4 the drawer, its +4 the font)
float TextWidth(const char* s, int font) {
    const int drawer = font ? Rd<int>(font, 4) : 0, f = drawer ? Rd<int>(drawer, 4) : 0;
    if (!f || !*s) return 0.0f;
    float x = 0, y = 0, w = 0, h = 0;
    GCall(kTextBox, f, s, &x, &y, &w, &h);
    return w > 0.0f && w < 640.0f ? w : 0.0f;
}

// HPNET1: the racer who was arrested in the last 4 s, as the block says it ("KLAUS BUSTED"); online only
const char* OthersArrest() {
    static char line[32];
    if (!NetPursuit_Active()) return nullptr;
    const int n = *(const int*)(uintptr_t)kPerpCount, pi = *(const int*)(uintptr_t)kPlayerPerp;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = i == pi ? 0 : *(const int*)(uintptr_t)(kPerps + 4 * i);
        PursuitState s;
        if (!car || !PursuitRules_Get(Rd<int>(car, 0x520), &s) || !s.arrested || s.lastEvent != 3 || s.lastEventAgoS >= 4.0f) continue;
        snprintf(line, sizeof line, "%.10s BUSTED", (const char*)(uintptr_t)(Rd<uint32_t>(car, 0x558) + 0x17C));
        for (char* c = line; *c; ++c) if (*c >= 'a' && *c <= 'z') *c = (char)(*c - 32);
        return line;
    }
    return nullptr;
}

void QueueHud() {
    HudProbe();
    // not over the replay's bar, which has the same place: after the race, and online after the own one when the mouse moves (HPNET1)
    const int bar = *(const int*)(uintptr_t)0x0060CA58;            // HReplay: +0C its state, 0 = not on the screen
    if (*(const int*)(uintptr_t)0x005E99F4 == 2 || (bar && Rd<int>(bar, 0x0C) != 0)) return;
    const int ww = *(const int*)(uintptr_t)kWrongWay;
    const int tv = ww ? Rd<int>(ww, 0x10) : 0;
    const int font = tv ? Rd<int>(tv, 0x14) : 0;
    if (!font) return;
    HudStyle st;
    GetHudStyle(st, font);
    if (!g_hudLogged && g_cfg.log) {
        g_hudLogged = true;
        Log("PUR9 hud: space %d x %d, label font %08X %08X, value font %08X %08X, scheme %08X",
            *(const int*)(uintptr_t)kHudW, *(const int*)(uintptr_t)kHudH, st.labelFont, st.labelArgb, st.valueFont,
            st.valueArgb, st.hi);
    }
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    const bool blink = ((tick / 16) & 1) != 0;
    float w = (float)g_cfg.hudW;
    const float h = 35.0f, pad = 6.0f;
    const uint32_t hi = st.hi | 0xFF000000u;
    // the text queue keeps only the pointer and draws at the flush: static buffers
    static char l1[48], l2[48], r1[16];
    l1[0] = l2[0] = r1[0] = 0;
    uint32_t c1 = st.labelArgb, c2 = st.valueArgb, cr = hi;
    float meter = 0.0f;
    bool show = false;
    const char* msg = nullptr;       // a one-off event: the first row, in its colour
    uint32_t cm = 0;

    if (const int hc = PursuitRules_HumanCop()) {
        // the player is a cop: suspects left, the nearest one, its ticket meter, the siren
        const int res = PursuitRules_CopResult();
        if (res) { msg = res == 1 ? "ALL SUSPECTS BUSTED" : "A SUSPECT GOT AWAY"; cm = res == 1 ? 0xFF40FF40u : 0xFFFF3030u; }
        const int np = *(const int*)(uintptr_t)kPerpCount;
        // racers still in the race and how many of them are wanted; the nearest wanted one,
        // else the nearest racer (user 2026-10-17: a racer let go with a ticket is no suspect)
        int left = 0, wanted = 0, nearCar = 0;
        float nd = 1e9f;
        bool nearWanted = false;
        const float* hp = (const float*)(uintptr_t)(hc + 0x330);
        for (int i = 0; i < np && i < CARS_MAX; ++i) {
            const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
            if (!R || R == hc || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;   // HPNET1: no other police player
            PursuitState rs;
            const bool got = PursuitRules_Get(Rd<int>(R, 0x520), &rs);
            if (got && rs.arrested) continue;
            ++left;
            const bool w = got && (rs.wanted || rs.inPursuit || rs.pullingOver);
            if (w) ++wanted;
            const float* rp = (const float*)(uintptr_t)(R + 0x330);
            const float d = std::sqrt((rp[0] - hp[0]) * (rp[0] - hp[0]) + (rp[2] - hp[2]) * (rp[2] - hp[2]));
            if ((w && !nearWanted) || (w == nearWanted && d < nd)) { nd = d; nearCar = R; nearWanted = w; }
        }
        snprintf(l1, sizeof l1, "RACERS %d  WANTED %d", left, wanted);
        if (g_playerSiren) {
            snprintf(r1, sizeof r1, "SIREN"); cr = blink ? 0xFF4060FFu : 0xFFFF3030u;
            snprintf(l1, sizeof l1, "WANTED %d/%d", wanted, left);   // web: the long row ran under SIREN in the 140-unit block
        }
        if (nearCar) {
            PursuitState ns;
            const bool got = PursuitRules_Get(Rd<int>(nearCar, 0x520), &ns);
            const char* what = nearWanted ? "WANTED" : "RACER";
            if (nd < 1000.0f) snprintf(l2, sizeof l2, "%s %d M", what, (int)nd);
            else snprintf(l2, sizeof l2, "%s %.1f KM", what, (double)(nd / 1000.0f));
            if (nearWanted) c2 = hi;
            if (got && nearWanted) meter = ns.meter;
        } else {
            snprintf(l2, sizeof l2, "%s", res == 1 ? "ALL BUSTED" : "-");
        }
        show = true;
    } else {
        const int pi = *(const int*)(uintptr_t)kPlayerPerp;
        if (pi < 0 || pi > 15) return;
        const int car = *(const int*)(uintptr_t)(kPerps + 4 * pi);
        if (!car) return;
        PursuitState ps;
        if (!PursuitRules_Get(Rd<int>(car, 0x520), &ps)) return;
        if (ps.arrested) { msg = "BUSTED"; cm = 0xFFFF3030u; }
        else if (ps.lastEvent == 4 && ps.lastEventAgoS < 4) { msg = "ESCAPED"; cm = 0xFF40FF40u; }
        else if (ps.lastEvent == 2 && ps.lastEventAgoS < 3) {
            snprintf(g_lines[0], sizeof g_lines[0], "TICKET %d", ps.tickets);
            msg = g_lines[0];
            cm = 0xFFFFD020u;
        }
        if (ps.arrested || msg || ps.inPursuit || ps.tickets > 0 || ps.meter > 0.0f) {
            if (!ps.inPursuit) snprintf(l1, sizeof l1, "POLICE");
            else if (g_cfg.hudLevel) snprintf(l1, sizeof l1, "PURSUIT LEVEL %d", ps.level + 1);
            else snprintf(l1, sizeof l1, "PURSUIT");
            snprintf(l2, sizeof l2, "TICKETS %d/%d", ps.tickets, ps.ticketLimit);
            meter = ps.meter;
            if (meter > 0.0f) { snprintf(r1, sizeof r1, "PULL OVER"); cr = (blink && meter > 0.5f) ? 0xFFFF3030u : hi; }
            show = true;
        }
    }
    if (!msg)                                    // HPNET1: online everybody learns of an arrest
        if (const char* m = OthersArrest()) { msg = m; cm = 0xFFFFD020u; show = true; }
    if (!show) return;
    if (msg) {                                   // the event replaces the first row
        static char lastMsg[48];
        if (g_cfg.log && strcmp(lastMsg, msg) != 0) {
            snprintf(lastMsg, sizeof lastMsg, "%s", msg);
            Log("PUR9 hud: message '%s' in the block", msg);
        }
        snprintf(l1, sizeof l1, "%s", msg);
        c1 = blink ? cm : (cm & 0x00FFFFFFu) | 0xB0000000u;
        if (strlen(msg) > 12) r1[0] = 0;         // no room for SIREN / PULL OVER beside it
    }

    // HPNET1: an online race has one font for both rows (GetHudStyle) and it is higher than the label's: the rows lay on each other,
    // "ALL SUSPECTS BUSTED" stuck out of the block
    const bool one = st.labelFont == st.valueFont;
    const float y1 = one ? 1.0f : 3.0f, y2 = one ? 14.0f : 13.0f;
    const float wr = !r1[0] ? 0.0f : one ? TextWidth(r1, st.labelFont) : (float)g_cfg.hudCharW * (float)strlen(r1);
    const float need = TextWidth(l1, st.labelFont) + (r1[0] ? wr + 6.0f : 0.0f) + 2.0f * pad;
    if (need > w) w = need;

    float x, y;
    BlockPos(w, h, x, y);
    static bool posLogged = false;
    if (!posLogged && g_cfg.log) { posLogged = true; Log("PUR9 hud: block at %.0f,%.0f size %.0f x %.0f ('%s' / '%s')", (double)x, (double)y, (double)w, (double)h, l1, l2); }
    Quad(x, y, w, h, 0x3F000000u, 0x3F000000u, 0xFF000000u, 0xFF000000u);   // the game's tray
    Text(l1, c1, x + pad, y + y1, st.labelFont);
    if (r1[0]) Text(r1, cr, x + w - pad - wr, y + y1, st.labelFont);
    Text(l2, c2, x + pad, y + y2, st.valueFont);
    if (meter > 0.0f) {
        const float bw = w - 2.0f * pad, yb = y + h - 6.0f;
        const float m = meter > 1.0f ? 1.0f : meter;
        const uint32_t fill = (blink && m > 0.5f) ? 0xFFFF3030u : hi;
        Quad(x + pad, yb, bw, 3.0f, 0x80404040u, 0x80404040u, 0x80404040u, 0x80404040u);
        Quad(x + pad, yb, bw * m, 3.0f, fill, fill, fill, fill);
    }
}

void __cdecl H_HudFlush() {
    __try { QueueHud(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR4 hud: fault");
    }
    GOrig(kHudFlush);
}

// ---------------------------------------------------------------- radio ---

// SND_cop.bnk slots filled by tools/audio/build_cop_bank.py --radio (phrases from
// NFS4 officer/dispatch/copspch banks, see assets/pursuit/radio/selected.csv).
const uint32_t kSfxBank   = 0x006564D0;   // handle of SND_coll / SND_cop
const uint32_t kPlay      = 0x004A98E0;   // cdecl(bank, slot, pan, vol, bend, rate, prio) -> voice or -1
const uint32_t kFinished  = 0x00566380;   // cdecl(voice) -> 1 finished, 0 playing
const uint32_t kStopVoice = 0x00565DD0;   // cdecl(voice, 5, -1), as the siren stop 004AAF50 calls it
const uint32_t kSetVolume = 0x00566340;   // cdecl(voice, 0..127), as the siren update 004AB0C7 calls it
const uint32_t kSfxVolume = 0x005D1744;   // SFX volume (0..127), a factor of every 004A98E0 volume
// siren voice update: cdecl(cop index, volume 0..127 by distance, ?, ?, supercop bit)
const uint32_t kSirenVoice  = 0x004AAFB0;
const uint32_t kSirenCallA  = 0x004A7628;
const uint32_t kSirenCallB  = 0x004A7D74;
using StopFn = int(__cdecl*)(int voice, int fade, int x);
using SetVolumeFn = int(__cdecl*)(int voice, int vol);
using SirenVoiceFn = void(__cdecl*)(int idx, int vol, int a3, int a4, int a5);
using PlayFn = int(__cdecl*)(int bank, int slot, int pan, int vol, int bend, int rate, int prio);
using FinishedFn = int(__cdecl*)(int voice);

enum RadioLine { kStartA = 29, kStartB = 63, kBackupA = 39, kBackupB = 92, kReply = 93,
                 kPullA = 35, kPullB = 79, kTicketA = 89, kTicketB = 36, kArrest = 37,
                 kArrestRadio = 90, kEvadeA = 38, kEvadeB = 91, kRoadblock = 94,
                 kRoadblockDisp = 95, kAck = 111 };

bool g_radioOk = false;
int g_queue[8];
int g_qn = 0;
int g_voice = -1;
uint32_t g_nextPlay = 0;
int g_lastSlot = -1;
unsigned g_radioPlayed = 0;
PursuitState g_prev;
bool g_prevValid = false;
unsigned g_prevRoadblocks = 0;
uint32_t g_flip = 0;

float g_sirenGain = 1.0f;      // siren volume factor, ducked while the radio talks

// ------------------------------------------------------- regional sirens ---

// NFS4 (nfshs.exe FUN_0042EC20, docs/findings/PUR11-regional-sirens.md): Hills
// and Uk British, Germany German, France French, every other HS track American
// wail/yelp; PU tracks by their cops' country (Forest, AutoBahn German).
const char* RegionOf(const char* track) {
    static const char* const uk[] = { "hills", "uk" };
    static const char* const de[] = { "germany", "forest", "autobahn" };
    static const char* const us[] = { "dolphin", "park", "snowy", "gt1", "gt2", "gt3", "hometown",
                                      "redrock", "atlantic", "rockypas", "country", "lostcany",
                                      "aquatica", "summit", "empire" };
    for (const char* n : uk) if (_stricmp(track, n) == 0) return "uk";
    for (const char* n : de) if (_stricmp(track, n) == 0) return "de";
    for (const char* n : us) if (_stricmp(track, n) == 0) return "us";
    return "fr";
}

bool g_sirenUs = false;        // this race alternates wail (slot 6) and yelp (slot 8)
bool g_sirenImmOk = false;
struct SirenChannel { int slot = 6; uint32_t until = 0; };
SirenChannel g_sirenCh[CARS_MAX];
uint32_t g_rng = 0x12345678;

uint32_t Rand() { g_rng = g_rng * 1103515245u + 12345u; return (g_rng >> 16) & 0x7FFF; }
uint32_t WailTicks() { return 2 * (240 + Rand() % 120); }   // NFS4 audio ticks run at 32 Hz
uint32_t YelpTicks() { return 2 * (120 + Rand() % 60); }

bool FilePair(const char* name) {
    char a[64], b[64];
    snprintf(a, sizeof a, "GameData/Sounds/%s.bnk", name);
    snprintf(b, sizeof b, "GameData/Sounds/Lil%s.bnk", name);
    return GetFileAttributesA(a) != INVALID_FILE_ATTRIBUTES && GetFileAttributesA(b) != INVALID_FILE_ATTRIBUTES;
}

void __cdecl H_LoadBanks() {
    __try {
        const char* track = (const char*)(uintptr_t)kTrackName;
        const char* region = RegionOf(track);
        char name[16];
        snprintf(name, sizeof name, "SND_cop_%s", region);
        const bool ok = FilePair(name);
        strcpy_s(g_copBankName, ok ? name : "SND_cop");
        g_sirenUs = ok && strcmp(region, "us") == 0 && g_sirenImmOk;
        for (SirenChannel& c : g_sirenCh) c = SirenChannel();
        g_rng ^= GetTickCount();
        if (g_cfg.log) Log("PUR11 siren: track '%s' -> %s%s", track, g_copBankName,
                           ok ? (g_sirenUs ? " (wail / yelp)" : "") : " (regional bank missing)");
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR11 siren: fault choosing the bank");
    }
    GOrig(kLoadBanks);
}

void SetSirenSlot(int slot) {
    g_sirenSlot = slot;           // web: hooks 004AAF2C / 004AB00E put it into the slot register
}

void __cdecl H_SirenStart(int ch, int super) {
    if (g_sirenUs && ch >= 0 && ch < CARS_MAX) {
        SirenChannel& c = g_sirenCh[ch];
        const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
        c.slot = Rand() % 100 <= 50 ? 6 : 8;                 // NFS4: wail first 51 %
        c.until = tick + (c.slot == 6 ? WailTicks() : YelpTicks());
        SetSirenSlot(c.slot);
    }
    GOrig(kSirenStart, ch, super);
}

// per channel: switch wail <-> yelp on NFS4's timers by stopping the voice; the
// update replays a finished voice with the slot in its immediate
void SirenAlternate(int ch) {
    SirenChannel& c = g_sirenCh[ch];
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    if (c.until == 0) c.until = tick + WailTicks();
    if (tick >= c.until) {
        c.slot = c.slot == 6 ? 8 : 6;
        c.until = tick + (c.slot == 6 ? WailTicks() : YelpTicks());
        const int voice = *(const int*)(uintptr_t)(kSirenVoices + 8 * ch);
        if (voice >= 0 && GCall(0x00566380, voice) == 0)
            GCall(0x00565DD0, voice, 5, -1);
        static unsigned logged = 0;
        if (g_cfg.log && ++logged <= 12)
            Log("PUR11 siren: channel %d -> %s for %.1f s (tick %u)", ch, c.slot == 6 ? "wail" : "yelp",
                (c.until - tick) / 64.0, tick);
    }
    SetSirenSlot(c.slot);
}

void Say(int slot) { if (g_qn < 8) g_queue[g_qn++] = slot; }

bool RadioTalking() {
    return (g_voice >= 0 && GCall(kFinished, g_voice) == 0) || (g_cfg.radio2 && Radio_Talking());
}

// siren ducking follows the radio voice with a ~0.1 s ramp
void DuckTick() {
    const bool talking = RadioTalking();
    const float duck = g_cfg.radioDuck < 0.0f ? 0.0f : (g_cfg.radioDuck > 1.0f ? 1.0f : g_cfg.radioDuck);
    const float want = talking ? duck : 1.0f;
    g_sirenGain += (want - g_sirenGain) * 0.15f;
    if (std::fabs(want - g_sirenGain) < 0.01f) g_sirenGain = want;
}

void __cdecl H_SirenVoice(int idx, int vol, int a3, int a4, int a5) {
    if (g_sirenGain < 0.999f) vol = (int)((float)vol * g_sirenGain);
    if (g_sirenUs && idx >= 0 && idx < CARS_MAX) {
        __try { SirenAlternate(idx); }
        __except (EXCEPTION_EXECUTE_HANDLER) { if (++g_faults <= 5) Log("PUR11 siren: fault"); }
    }
    GOrig(kSirenVoice, idx, vol, a3, a4, a5);
}
int Pick(int a, int b) { return ((g_flip++ & 1) ? b : a); }

bool BankHasRadio(const char* path) {
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    uint8_t head[0x14 + 4 * 128] = {};
    const size_t got = fread(head, 1, sizeof head, f);
    fclose(f);
    if (got < 0x14 + 4 * 112 || memcmp(head, "BNKl", 4) != 0) return false;
    uint32_t rel29 = 0, rel111 = 0;
    memcpy(&rel29, head + 0x14 + 4 * 29, 4);
    memcpy(&rel111, head + 0x14 + 4 * 111, 4);
    return rel29 != 0 && rel111 != 0;
}

void RadioTick() {
    const int pi = *(const int*)(uintptr_t)kPlayerPerp;
    if (pi < 0 || pi > 15) return;
    const int car = *(const int*)(uintptr_t)(kPerps + 4 * pi);
    if (!car) return;
    PursuitState st;
    if (!PursuitRules_Get(Rd<int>(car, 0x520), &st)) return;
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    if (g_prevValid) {
        if (st.inPursuit && !g_prev.inPursuit) Say(Pick(kStartA, kStartB));
        if (st.level > g_prev.level) { Say(Pick(kBackupA, kBackupB)); Say(kReply); }
        const bool fresh = st.eventSeq != g_prev.eventSeq;
        if (fresh) {
            if (st.lastEvent == 1) Say(Pick(kPullA, kPullB));
            else if (st.lastEvent == 2) Say(Pick(kTicketA, kTicketB));
            else if (st.lastEvent == 3) {
                // the race ends a few seconds later: cut whatever plays and say it now
                g_qn = 0;
                if (g_voice >= 0 && GCall(kFinished, g_voice) == 0) GCall(kStopVoice, g_voice, 5, -1);
                g_voice = -1;
                g_lastSlot = -1;
                g_nextPlay = tick;
                Say(kArrest); Say(kArrestRadio);
            }
            else if (st.lastEvent == 4) { Say(Pick(kEvadeA, kEvadeB)); Say(kAck); }
        }
    }
    const unsigned rb = CopAi_Roadblocks();
    if (g_prevValid && rb > g_prevRoadblocks) { Say(kRoadblock); Say(kRoadblockDisp); }
    g_prevRoadblocks = rb;
    g_prev = st;
    g_prevValid = true;

    DuckTick();
    const bool talking = RadioTalking();

    // one voice at a time, a short gap between lines, never the same line twice in a row
    if (!g_qn || tick < g_nextPlay) return;
    if (talking) return;
    const int bank = *(const int*)(uintptr_t)kSfxBank;
    if (bank <= 0) return;
    const int slot = g_queue[0];
    memmove(g_queue, g_queue + 1, sizeof(int) * (g_qn - 1));
    --g_qn;
    if (slot == g_lastSlot) return;
    g_voice = (int)GCall(kPlay, bank, slot, 0, 0x7F, 0x40, 0x10000, 0x7F);
    if (g_voice >= 0 && g_cfg.radioVolume > 0.0f) {
        // 004A98E0 scales an SFX-bank voice to about 83/127; set it to the SFX volume itself
        int vol = (int)((float)*(const int*)(uintptr_t)kSfxVolume * g_cfg.radioVolume + 0.5f);
        if (vol > 127) vol = 127;
        if (vol < 0) vol = 0;
        GCall(kSetVolume, g_voice, vol);
    }
    g_lastSlot = slot;
    g_nextPlay = tick + 20;
    if (g_cfg.log && ++g_radioPlayed <= 40) Log("PUR5 radio: slot %d -> voice %d (tick %u)", slot, g_voice, tick);
}

} // namespace

const char* PursuitFx_RegionOf(const char* track) { return RegionOf(track); }

// test probe: raw car records every [pursuit] car_probe sim ticks (1 = 32) -> dx11z_carprobe.bin
void CarProbeTick() {
    static FILE* f = nullptr;
    static uint32_t last = 0;
    if (!g_cfg.carProbe) return;
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    const uint32_t every = g_cfg.carProbe > 1 ? (uint32_t)g_cfg.carProbe : 32;
    if (tick < 0x1C0 || tick / every == last / every) return;
    last = tick;
    if (!f) { f = fopen("dx11z_carprobe.bin", "wb"); if (!f) return; }
    const int ncars = *(const int*)(uintptr_t)0x005E8B58;
    for (int i = 0; i < ncars && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(CARS_L_CARS + 4 * i);
        if (!car) continue;
        const uint32_t hdr[3] = { tick, (uint32_t)i, Rd<uint32_t>(car, 0x52C) };
        fwrite(hdr, 4, 3, f);
        fwrite((const void*)(uintptr_t)car, 1, 0x1400, f);
    }
    fflush(f);
}

void PursuitFx_Tick() {
    __try { SirenKeyTick(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    __try { CarProbeTick(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    if (!g_radioOk) {
        if (g_cfg.radio2 && g_cfg.radioDuck < 0.999f) {
            __try { DuckTick(); }
            __except (EXCEPTION_EXECUTE_HANDLER) {}
        }
        return;
    }
    __try { RadioTick(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR5 radio: fault");
    }
}

void PursuitFx_Configure(const PursuitFxConfig& cfg) { g_cfg = cfg; }

// web: every PC call redirect is an override in runtime/pu_pur.c that asks the flags below (the return address
// tells the PC's call site); code byte patches: patches/exe_v35.txt + instruction hooks.
bool g_fxSiren = false, g_fxBank = false, g_fxLights = false, g_fxGlow = false, g_fxCops = false, g_fxHud = false,
     g_fxDuck = false, g_fxRecords = false;
bool PursuitFx_Install() {
    if (g_installed) return true;
    g_fxSiren = g_cfg.sirenSafe;
    if (g_fxSiren) Log("PUR4 siren: pinned to SND_coll slot 6 (loops from 0)");
    if (g_cfg.sirenBank) {
        const bool files = GetFileAttributesA("GameData/Sounds/SND_cop.bnk") != INVALID_FILE_ATTRIBUTES &&
                           GetFileAttributesA("GameData/Sounds/LilSND_cop.bnk") != INVALID_FILE_ATTRIBUTES;
        if (!files) {
            Log("PUR4 siren bank: GameData/Sounds/SND_cop.bnk / LilSND_cop.bnk missing, stock siren kept");
        } else {
            g_fxBank = true;
            Log("PUR4 siren bank: race sound bank -> SND_cop.bnk (NFS4 siren in slot 6)");
            g_sirenImmOk = g_cfg.sirenRegion && g_cfg.sirenSafe;
            if (g_cfg.sirenRegion) Log("PUR11 siren: regional banks on%s", g_sirenImmOk ? ", US wail / yelp alternation" : "");
        }
    }
    g_fxLights = g_cfg.lightBar && *(const uint32_t*)(uintptr_t)kUpdateLights == kUpdateFn;
    if (g_fxLights) Log("PUR4 light bar: R3DCar::UpdateLights wrapped, blink %.1f Hz", (double)g_cfg.blinkHz);
    g_fxGlow = g_fxLights && g_cfg.lightBarRear;
    if (g_fxGlow) Log("PUR4 light bar: siren glows also drawn facing backwards");
    g_fxCops = true;
    g_fxRecords = *(const uint32_t*)(uintptr_t)kRecordsSlot == kRecordsFn;
    Log("PUR4 quick race: pursuit on (cheat bit 5 reads redirected, cop count clamped); records hook %d", (int)g_fxRecords);
    g_fxHud = g_cfg.hud;
    if (g_fxHud) Log("PUR4 hud: pursuit lines queued before the HUD text flush %08X", kHudFlushCall);
    g_fxDuck = g_sirenImmOk || ((g_cfg.radio2 || g_cfg.radio) && g_cfg.radioDuck < 0.999f);
    if (g_cfg.radio2 && g_cfg.radioDuck < 0.999f) Log("PUR12 radio: siren ducked to %.2f while it talks", (double)g_cfg.radioDuck);
    if (g_cfg.radio && !g_cfg.radio2) {
        char a[MAX_PATH], b[MAX_PATH];
        g_radioOk = g_cfg.sirenBank && fileio_resolve_game("GameData/Sounds/SND_cop.bnk", a, sizeof a) &&
                    fileio_resolve_game("GameData/Sounds/LilSND_cop.bnk", b, sizeof b) && BankHasRadio(a) && BankHasRadio(b);
        Log("PUR5 radio: %s", g_radioOk ? "on (SND_cop.bnk has the radio slots)" :
                                          "off (SND_cop.bnk without radio slots or siren_bank=0)");
    }
    g_installed = true;
    return true;
}

// ---- web entry points (runtime/pu_pur.c) ----
extern "C" int pur_fx_flag(int which) {
    if (!g_installed) return 0;
    switch (which) {
    case 0: return g_fxSiren;
    case 1: return g_fxBank;
    case 2: return g_fxBank && g_sirenImmOk;          /* regional banks: bank choice, siren start / voice */
    case 3: return g_fxLights;
    case 4: return g_fxGlow;
    case 5: return g_fxCops;
    case 6: return g_fxHud;
    case 7: return g_fxDuck;
    case 8: return g_fxRecords;
    default: return 0;
    }
}
extern "C" uint32_t pur_fx_bank_name(void) { return GAddr(g_copBankName); }
extern "C" int pur_fx_siren_slot(void) { return g_sirenSlot; }
extern "C" int pur_fx_cops_wanted(void) { return g_copsWanted; }
extern "C" void pur_fx_update_lights(uint32_t self) { H_UpdateLights((int)self, 0); }
extern "C" void pur_fx_glow(uint32_t rec, int matrix, int a3, float intensity) { H_Glow((float*)(uintptr_t)rec, matrix, a3, intensity); }
extern "C" int pur_fx_cheat_race_type(int bit) { return (uint8_t)H_CheatRaceType(bit); }
extern "C" int pur_fx_cheat_cops(int bit) { g_copsWanted = -1; return (uint8_t)H_CheatCops(bit); }
extern "C" int pur_fx_track_rec(int mode, uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    return H_TrackRec(mode, (void*)(uintptr_t)a, (void*)(uintptr_t)b, (void*)(uintptr_t)c, (void*)(uintptr_t)d);
}
extern "C" int pur_fx_cop_model(int id) { return H_CopModel(id); }
extern "C" void pur_fx_records(uint32_t self) { H_Records((int)self, 0); }
extern "C" int pur_fx_car_inst(uint32_t self, const uint32_t *a) {
    return H_CarInst((int)self, 0, (int)a[0], (int)a[1], (int)a[2], (int)a[3], (int)a[4], (int)a[5], (int)a[6]);
}
extern "C" void pur_fx_classify(int car) { H_Classify(car); }
extern "C" void pur_fx_player_audio(int k) { H_PlayerAudio(k); }
extern "C" void pur_fx_lap(int car) { H_Lap(car); }
extern "C" void pur_fx_board_value(uint32_t self, const uint32_t *a) {
    H_BoardValue((int)self, 0, (const char*)(uintptr_t)a[0], (int)a[1], (int)a[2], (int)a[3]);
}
extern "C" void pur_fx_hud_flush(void) { H_HudFlush(); }
extern "C" void pur_fx_load_banks(void) { H_LoadBanks(); }
extern "C" void pur_fx_siren_start(int ch, int super) { H_SirenStart(ch, super); }
extern "C" void pur_fx_siren_voice(int idx, int vol, int a3, int a4, int a5) { H_SirenVoice(idx, vol, a3, a4, a5); }
extern "C" int pur_fx_hp_active(void) { return g_installed && HpActive(); }

bool PursuitFx_PlayerSiren() { return g_playerSiren; }

int PursuitFx_CopFor(int id, float fieldIx) {
    if (fieldIx <= 0.0f || g_cfg.copStrongIx <= 0.0f) return id;
    const bool c993 = id == 219 || id == 220, c930 = id == 131 || id == 211, c356 = id == 217 || id == 218;
    if (!c993 && !c930 && !c356) return id;
    if (fieldIx > g_cfg.copStrongIx) return 219;
    if (c356 && fieldIx <= g_cfg.cop356Ix) return id;
    return 131;
}
