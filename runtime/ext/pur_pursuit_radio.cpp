// nfs5-web PUR-W: the PC wrapper's pursuit_radio.cpp (_mod 6b84805), moved car tables (runtime/pu_cars.h), game calls
// through GCall/GOrig (runtime/ext/pur_compat.h), hooks entered from runtime/pu_pur.c (pur_radio_* at the end).
#include "pur_compat.h"
#include "../pu_cars.h"
#include "pursuit_radio.h"
#include "pursuit_fx.h"
#include "pursuit_rules.h"
#include "cop_ai.h"
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
// The phrase table (386 lines transcribed from the NFS4 radio banks) is game-derived, so it is not in git: gen.sh copies
// it from the PC mod (_mod/wrapper/src/radio_phrases.h, tools/audio/build_radio_bank.py) to gen/. Without it the radio
// is off and the rest of the pursuit runs as it is.
#if __has_include("../../gen/radio_phrases.h")
#include "../../gen/radio_phrases.h"

// PUR12: see pursuit_radio.h and docs/findings/PUR12-radio-dialogue.md.

namespace {

namespace rp = radio_phrases;

// ------------------------------------------------------------- addresses ---

const uint32_t kSimTick      = 0x00606AC4;
// race bank loading: 004B67B0 calls 004A8CD0 (SND_coll, table entry 3) at 004B6849 (wrapped
// by PUR11) and the focus/progress pump 004B0D70 right after it, at 004B684E: we load ours there
const uint32_t kAfterBanks   = 0x004B684E;
const uint32_t kPump         = 0x004B0D70;
// race audio teardown 004A8A80 frees the race bank table entries 0..6 through 004A6B80
const uint32_t kFreeCall     = 0x004A8B35;
const uint32_t kFreeBanks    = 0x004A6B80;
// odd sim ticks: the race audio update 004A8120, called from the sim step 00414FF0
const uint32_t kAudioCall    = 0x004150E3;
const uint32_t kAudioUpdate  = 0x004A8120;
// AudioCmn_LoadBank: cdecl(const char* path without ".bnk", int table entry) -> data size, 0 = failed.
// It reads the file (0059D9B0), registers it (AddBank 004A6BC0 -> 00565B60) and fills
// 006564A0 + 16 * entry: +0 handle, +8 data, +C size.
const uint32_t kLoadBank     = 0x004A6C90;
const uint32_t kBankTable    = 0x006564A0;
const int      kEntry        = 4;            // unused by stock code (entries 0 engine, 3 SND_coll, 7 fesfx;
                                             // 2 and 5 hold the stream markers -3 / -2)
const uint32_t kSoundDir     = 0x0065B318;   // char* "...\\GameData\\Sounds\\" (as 004A8CD0 uses it)
const uint32_t kSoundOn      = 0x005D1734;   // 004A8CD0 loads the race banks only when != 0 ...
const uint32_t kSoundQuality = 0x00657C98;   // ... and this is < 3 (2 = low: Lil banks)
const uint32_t kTrackName    = 0x00657444;
const uint32_t kCopsGlobal   = 0x00657414;   // fe.txt "cops" (setup key 0x15): != 0 when the race has cops
const uint32_t kSpeedUnits   = 0x00657DC0;   // 0 km/h, 1 mph (speedometer art speedK / speedM)
// playback, as pursuit_fx (PUR5)
const uint32_t kPlay         = 0x004A98E0;   // cdecl(bank, slot, pan, vol, bend, rate, prio) -> voice or -1
const uint32_t kFinished     = 0x00566380;   // cdecl(voice) -> 1 finished (or stale handle), 0 playing
// cutting a line: 00565D60(voice) stops its mixer channels at once, as the race teardown
// 004A8A80 does (PUR5 used the 5-tick fade 00565DD0(voice, 5, -1))
const uint32_t kStopVoice    = 0x00565D60;   // cdecl(voice)
const uint32_t kSetVolume    = 0x00566340;   // cdecl(voice, 0..127)
const uint32_t kSfxVolume    = 0x005D1744;   // SFX volume 0..127
// cars
const uint32_t kAiObjects    = CARS_AI_HIGH;   // AI object per car index
const uint32_t kPerps        = CARS_L_RACER;
const uint32_t kPerpCount    = 0x005E8AE8;
const uint32_t kCops         = CARS_L_COPS;
const uint32_t kCopCount     = 0x005E8ABC;
const uint32_t kPlayerPerp   = 0x0065741C;
const uint32_t kCars         = CARS_L_CARS;
const uint32_t kCarCount     = 0x005E8B58;
// fe.txt car[N] block (0x580 bytes): +0x10 .COLOUR (factory colour index), +0x200 .SPEECHCOLOUR
// (always 14: the FE writes a constant, 004EEFFE), +0x218 .COLORCONFIG = 4 x ARGB (body first)
const uint32_t kSetupCars    = CARS_INFO;
const int      kSetupStride  = 0x580;
const int      kColorConfig  = 0x218;

using LoadBankFn = int(__cdecl*)(const char* name, int entry);
using PlayFn = int(__cdecl*)(int bank, int slot, int pan, int vol, int bend, int rate, int prio);
using VoiceFn = int(__cdecl*)(int voice);
using SetVolumeFn = int(__cdecl*)(int voice, int vol);
using VoidFn = void(__cdecl*)();

template <class T> T Rd(int base, int off) { return *(const T*)(uintptr_t)(base + off); }
template <class T> T G(uint32_t va) { return *(const T*)(uintptr_t)va; }


bool IsCall(uint32_t site, uint32_t target) {
    const uint8_t* p = (const uint8_t*)(uintptr_t)site;
    int32_t rel;
    memcpy(&rel, p + 1, 4);
    return p[0] == 0xE8 && site + 5 + (uint32_t)rel == target;
}


// ----------------------------------------------------------------- state ---

PursuitRadioConfig g_cfg;
bool g_installed = false;
bool g_bankOk[4] = {};            // SND_radio[_uk|_de|_fr].bnk (RadioLang order) match radio_phrases.h
unsigned g_faults = 0;
int g_handle = -1;                // our bank's handle for this race (table entry 4), -1 = none
enum RadioLang { RL_US = 0, RL_UK, RL_DE, RL_FR, RL_COUNT };
const char* const kLangBank[RL_COUNT] = { "SND_radio", "SND_radio_uk", "SND_radio_de", "SND_radio_fr" };
int g_lang = RL_US;
uint32_t g_rng = 0x2545F491;

uint32_t Rand() { g_rng ^= g_rng << 13; g_rng ^= g_rng >> 17; g_rng ^= g_rng << 5; return g_rng; }
int RandN(int n) { return n > 0 ? (int)(Rand() % (uint32_t)n) : 0; }
uint32_t Tick() { return G<uint32_t>(kSimTick); }
uint32_t MsToTicks(int ms) { return (uint32_t)((ms * 64 + 999) / 1000); }

// one queued line
struct Line {
    uint8_t group;
    uint8_t voice;    // rp::Voice
    int8_t unit;      // 0..7 or -1
    int8_t colour;    // colour index or -1
    int16_t value;    // speed for G_SPEED, else 0
    uint8_t kind;     // RadioKind the line belongs to
    uint8_t gapMs10;  // extra pause before this line, x10 ms (0 = the normal gap)
};
const int kQueueMax = 48;         // the longest exchange (backup + answer) is 18 lines
Line g_queue[kQueueMax];
int g_qn = 0;
int g_voice = -1;
int g_voiceKind = -1;
uint32_t g_nextPlay = 0;
int g_lastSlot = -1;
int g_lastGroup = -1;
uint32_t g_lastTick = 0xFFFFFFFF;
uint32_t g_lastTalk = 0;          // tick of the last line start
bool g_newRace = false;
uint32_t g_cooldown[RK_COUNT] = {};
unsigned g_played = 0, g_exchanges = 0;

// unit number / voice per cop car index (and virtual units >= CARS_MAX)
int8_t g_unitOf[2 * CARS_MAX];
uint8_t g_voiceOf[2 * CARS_MAX];
uint8_t g_unitUsed = 0;           // bit per unit number given out this race
int g_unitBase = 0;
int g_unitSet = 0;                // 0 Central call signs (kUnitNames 0-7), 8 County (8-15)

// HS: the officer bank of a cop is (car+6C8) % 8 -> A C B A C B A B (nfshs.exe 00413550 jump table 0041352C)
const uint8_t kVoiceOfVariant[8] = { rp::V_COP_A, rp::V_COP_C, rp::V_COP_B, rp::V_COP_A,
                                     rp::V_COP_C, rp::V_COP_B, rp::V_COP_A, rp::V_COP_B };

void ResetRace() {
    g_qn = 0;
    g_voice = -1;
    g_voiceKind = -1;
    g_nextPlay = 0;
    g_lastSlot = -1;
    g_lastGroup = -1;
    g_lastTalk = 0;
    memset(g_cooldown, 0, sizeof g_cooldown);
    memset(g_unitOf, -1, sizeof g_unitOf);
    memset(g_voiceOf, 0, sizeof g_voiceOf);
    g_unitUsed = 0;
    g_rng ^= GetTickCount() * 2654435761u;
    if (!g_rng) g_rng = 0x2545F491;
    g_unitBase = RandN(8);
    g_unitSet = g_cfg.callsign == 1 ? 0 : g_cfg.callsign == 2 ? 8 : (RandN(2) ? 8 : 0);
    g_newRace = true;
}

// a stable unit number + voice for a cop (car index 0..CARS_MAX-1) or a virtual unit (CARS_MAX..2*CARS_MAX-1)
int UnitOf(int id) {
    if (id < 0 || id >= 2 * CARS_MAX) id = 2 * CARS_MAX - 1;
    if (g_unitOf[id] < 0) {
        int u = (g_unitBase + id * 3) & 7;
        for (int k = 0; k < 8 && (g_unitUsed & (1u << u)); ++k) u = (u + 1) & 7;
        g_unitUsed |= (uint8_t)(1u << u);
        g_unitOf[id] = (int8_t)(u + g_unitSet);
        g_voiceOf[id] = kVoiceOfVariant[(u + id) & 7];
    }
    return g_unitOf[id];
}
int VoiceOf(int id) { UnitOf(id); return g_voiceOf[id < 0 || id >= 2 * CARS_MAX ? 2 * CARS_MAX - 1 : id]; }

// a virtual unit (no car) other than `notId`
int VirtualUnit(int notId) {
    for (int k = 0; k < 16; ++k) {
        const int id = CARS_MAX + RandN(CARS_MAX);
        if (id != notId) return id;
    }
    return CARS_MAX + 1;
}

// ------------------------------------------------------------- the bank ---

bool BankMatches(const char* game) {
    char path[1024];
    if (!fileio_resolve_game(game, path, sizeof path)) return false;
    FILE* f = fopen(path, "rb");
    if (!f) return false;
    const size_t want = 0x14 + 4 * (size_t)rp::kBankSlots;
    uint8_t* head = new uint8_t[want];
    const size_t got = fread(head, 1, want, f);
    fclose(f);
    bool ok = got == want && memcmp(head, "BNKl", 4) == 0 && head[4] == 4 &&
              *(const uint16_t*)(head + 6) == rp::kBankSlots;
    for (int i = 0; ok && i < rp::kPhraseCount; ++i) {
        uint32_t rel = 0;
        memcpy(&rel, head + 0x14 + 4 * rp::kPhrases[i].slot, 4);
        if (!rel) ok = false;
    }
    delete[] head;
    return ok;
}

// radio2_accent 1..4 = US / UK / German / French everywhere; 0 = by the track's country, the
// PUR11 siren regions (pursuit_fx.cpp RegionOf): British on hills / uk (NFS4 0042AD90 does the
// same), German on germany / forest / autobahn, French on the other PU tracks, US on the other
// NFS4 tracks. A bank that is missing or does not match radio_phrases.h falls back to US.
int PickLang() {
    int lang = RL_US;
    if (g_cfg.accent >= 1 && g_cfg.accent <= 4) lang = g_cfg.accent - 1;
    else {
        const char* region = PursuitFx_RegionOf((const char*)(uintptr_t)kTrackName);
        if (strcmp(region, "uk") == 0) lang = RL_UK;
        else if (strcmp(region, "de") == 0) lang = RL_DE;
        else if (strcmp(region, "fr") == 0) lang = RL_FR;
    }
    return g_bankOk[lang] ? lang : RL_US;
}

void LoadRadioBank() {
    g_handle = -1;
    ResetRace();
    if (!G<int>(kSoundOn) || G<int>(kSoundQuality) >= 3) {
        if (g_cfg.log) Log("PUR12 radio: sound off (on %d, quality %d), no SND_radio", G<int>(kSoundOn), G<int>(kSoundQuality));
        return;
    }
    if (!G<int>(kCopsGlobal)) {
        if (g_cfg.log) Log("PUR12 radio: no cops in this race (COPS = 0), SND_radio not loaded");
        return;
    }
    int* entry = (int*)(uintptr_t)(kBankTable + 16 * kEntry);
    if (entry[2] != 0) {          // must have been freed by the last race's teardown
        if (g_cfg.log) Log("PUR12 radio: bank table entry %d busy (handle %d, data %08X), not loading",
                           kEntry, entry[0], (unsigned)entry[2]);
        return;
    }
    g_lang = PickLang();
    const char* dir = G<const char*>(kSoundDir);
    char name[160];
    snprintf(name, sizeof name, "%s%s", dir ? dir : "", kLangBank[g_lang]);
    const int size = (int)GCall(kLoadBank, name, kEntry);
    g_handle = entry[0];
    if (size <= 0 || g_handle < 0 || g_handle > 127) {
        Log("PUR12 radio: AudioCmn_LoadBank(%s, %d) failed (size %d, handle %d)", name, kEntry, size, g_handle);
        g_handle = -1;
        return;
    }
    if (g_cfg.log) Log("PUR12 radio: %s.bnk loaded into bank entry %d: handle %d, data %08X, %d bytes, %d phrases, track '%s'",
                       name, kEntry, g_handle, (unsigned)entry[2], size, rp::kPhraseCount,
                       (const char*)(uintptr_t)kTrackName);
}

void __cdecl H_AfterBanks() {
    __try { LoadRadioBank(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        g_handle = -1;
        if (++g_faults <= 5) Log("PUR12 radio: fault loading the bank");
    }
    GOrig(kPump);
}

void __cdecl H_FreeBanks() {
    int before = -1;
    uint32_t data = 0;
    __try {
        const int* entry = (const int*)(uintptr_t)(kBankTable + 16 * kEntry);
        before = entry[0];
        data = (uint32_t)entry[2];
        g_qn = 0;
        g_voice = -1;          // the unregister 005659F0 stops the bank's voices itself
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR12 radio: fault before the bank free");
    }
    GOrig(kFreeBanks);
    __try {
        const int* entry = (const int*)(uintptr_t)(kBankTable + 16 * kEntry);
        if (g_cfg.log && (before >= 0 || data))
            Log("PUR12 radio: race banks freed by 004A6B80: entry %d handle %d data %08X -> handle %d data %08X (%u lines played, %u exchanges)",
                kEntry, before, (unsigned)data, entry[0], (unsigned)entry[2], g_played, g_exchanges);
        g_handle = -1;
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR12 radio: fault after the bank free");
    }
}

// ---------------------------------------------------------------- phrases ---

int PickPhrase(const Line& l) {
    const int a = rp::kGroupStart[l.group], b = rp::kGroupStart[l.group + 1];
    int cand[96];
    for (int pass = 0; pass < 3; ++pass) {
        int n = 0;
        for (int i = a; i < b && n < 96; ++i) {
            const rp::Phrase& p = rp::kPhrases[i];
            if (p.unit >= 0 && l.unit >= 0 && p.unit != l.unit) continue;
            // suspect descriptions: exactly the colour asked for (-1 = "In pursuit of a Porsche")
            if ((l.group == rp::G_SUSPECT_COP || l.group == rp::G_SUSPECT_DISPATCH) ? p.colour != l.colour
                                                                                    : (p.colour >= 0 && p.colour != l.colour))
                continue;
            if (l.group == rp::G_SPEED && p.value != l.value) continue;
            // value 4 on the custody lines: only "We're Code 4 here" (a stop that ended with a ticket)
            if (l.group == rp::G_ARREST_RADIO && l.value == 4 && !strstr(p.text, "Code 4")) continue;
            if (pass == 0 && p.voice != l.voice && p.voice != rp::V_ANY) continue;
            if (pass < 2 && p.slot == g_lastSlot && b - a > 1) continue;
            cand[n++] = i;
        }
        if (n) return cand[RandN(n)];
    }
    return -1;
}

// --------------------------------------------------------- the sequencer ---

void Push(uint8_t kind, uint8_t group, int voice, int unit = -1, int colour = -1, int value = 0, int gapMs = 0) {
    if (g_qn >= kQueueMax) return;
    Line& l = g_queue[g_qn++];
    l.kind = kind; l.group = group; l.voice = (uint8_t)voice; l.unit = (int8_t)unit;
    l.colour = (int8_t)colour; l.value = (int16_t)value; l.gapMs10 = (uint8_t)(gapMs / 10 > 255 ? 255 : gapMs / 10);
}

void Click(uint8_t kind) { if (g_cfg.clicks) Push(kind, rp::G_CLICK, rp::V_FX); }

int CarByIndex(int idx) {
    const int n = G<int>(kCarCount);
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = G<int>(kCars + 4 * i);
        if (car && Rd<int>(car, 0x520) == idx) return car;
    }
    return 0;
}

int AiOf(int car) {
    const int idx = Rd<int>(car, 0x520);
    return (idx >= 0 && idx < CARS_MAX) ? G<int>(kAiObjects + 4 * idx) : 0;
}

float Dist(int a, int b) {
    const float* pa = (const float*)(uintptr_t)(a + 0x330);
    const float* pb = (const float*)(uintptr_t)(b + 0x330);
    const float dx = pa[0] - pb[0], dz = pa[2] - pb[2];
    return std::sqrt(dx * dx + dz * dz);
}

float Speed(int car) {
    const float* v = (const float*)(uintptr_t)(car + 0x33C);
    if (Rd<int>(car, 0xDAC) && Rd<int>(car, 0x3C)) {              // HPNET1: another player's car: its last packet's speed, cm/s
        const int16_t* s = (const int16_t*)(uintptr_t)(car + 0x4A);
        return std::sqrt((float)s[0] * s[0] + (float)s[1] * s[1] + (float)s[2] * s[2]) * 0.01f;
    }
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// the nearest cop chasing `suspect` (AI state 4 with +58 = the suspect's AI object), else the nearest cop
int NearestCop(int suspect, bool chasingOnly) {
    const int n = G<int>(kCopCount);
    const int P = suspect ? AiOf(suspect) : 0;
    int best = -1;
    float bestD = 1e30f;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int cop = G<int>(kCops + 4 * i);
        if (!cop) continue;
        const int A = AiOf(cop);
        const bool chasing = A && P && Rd<int>(A, 0x0C) == 4 && Rd<int>(A, 0x58) == P;
        if (chasingOnly && !chasing) continue;
        const float d = suspect ? Dist(cop, suspect) : 0.0f;
        if (d < bestD) { bestD = d; best = Rd<int>(cop, 0x520); }
    }
    return best;
}

// ---- suspect colour: ARGB body colour of the fe.txt car block -> nearest NFS4 colour word

float Lin(float c) { c /= 255.0f; return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f); }
void Lab(int r, int g, int b, float out[3]) {
    const float R = Lin((float)r), Gg = Lin((float)g), B = Lin((float)b);
    float x = (0.4124f * R + 0.3576f * Gg + 0.1805f * B) / 0.95047f;
    float y = 0.2126f * R + 0.7152f * Gg + 0.0722f * B;
    float z = (0.0193f * R + 0.1192f * Gg + 0.9505f * B) / 1.08883f;
    auto f = [](float t) { return t > 0.008856f ? std::cbrt(t) : 7.787f * t + 16.0f / 116.0f; };
    x = f(x); y = f(y); z = f(z);
    out[0] = 116.0f * y - 16.0f; out[1] = 500.0f * (x - y); out[2] = 200.0f * (y - z);
}

int ColourOfRgb(uint32_t argb) {
    const int r = (argb >> 16) & 255, g = (argb >> 8) & 255, b = argb & 255;
    float q[3];
    Lab(r, g, b, q);
    int best = -1;
    float bestD = 1e30f;
    for (int i = 0; i < rp::kAnchorCount; ++i) {
        float a[3];
        Lab(rp::kAnchors[i].r, rp::kAnchors[i].g, rp::kAnchors[i].b, a);
        const float d = (q[0] - a[0]) * (q[0] - a[0]) + (q[1] - a[1]) * (q[1] - a[1]) + (q[2] - a[2]) * (q[2] - a[2]);
        if (d < bestD) { bestD = d; best = rp::kAnchors[i].colour; }
    }
    return best;
}

uint32_t BodyArgb(int carIdx) {
    if (carIdx < 0 || carIdx >= 9) return 0;        // carInfo has 9 car blocks
    return G<uint32_t>(kSetupCars + kSetupStride * carIdx + kColorConfig);
}

int SuspectColour(int carIdx) {
    const uint32_t argb = BodyArgb(carIdx);
    return argb ? ColourOfRgb(argb) : -1;      // -1: the phrase without a colour ("NC")
}

int SpeedValue(int suspect) {
    if (!suspect) return 0;
    const float v = Speed(suspect) * (G<int>(kSpeedUnits) ? 2.23694f : 3.6f);
    int best = 0;
    for (int i = rp::kGroupStart[rp::G_SPEED]; i < rp::kGroupStart[rp::G_SPEED + 1]; ++i) {
        const int s = rp::kPhrases[i].value;
        if (s <= v && s > best) best = s;
    }
    return best;
}

// ---- exchanges (HS builders, docs/findings/PUR12-radio-dialogue.md section 2)

void CallIn(uint8_t k, int voice, int unit) {
    Click(k);
    Push(k, rp::G_CALL_IN, voice, unit);
    Push(k, rp::G_GO_AHEAD, rp::V_DISPATCH, unit);
}

int OtherCop(int copId) {
    const int n = G<int>(kCopCount);
    int list[CARS_MAX], m = 0;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int cop = G<int>(kCops + 4 * i);
        if (cop && Rd<int>(cop, 0x520) != copId) list[m++] = Rd<int>(cop, 0x520);
    }
    return m ? list[RandN(m)] : VirtualUnit(copId);
}

bool Chance(int pct) { return RandN(100) < pct; }

bool g_toPlayer = true;      // the suspect is the human (megaphone lines only for them)
bool g_nearStop = false;     // the player's car is at the suspect's stop (within 50 m)

void BuildExchange(int kind, int copId, int suspect, int suspectIdx) {
    const uint8_t k = (uint8_t)kind;
    const int unit = UnitOf(copId), voice = VoiceOf(copId);
    const int colour = SuspectColour(suspectIdx);
    switch (kind) {
    case RK_PURSUIT_START: {
        // 00414760: COP_ID, SUSPECT 0x23 | 0x75, [LOC], SPEED 70 %, [0x77 / 0x8C], CLICK,
        // DISP 0 + DISP_UNIT + SUSPECT 0x26 (dispatch), CLICK
        CallIn(k, voice, unit);
        Push(k, Chance(80) ? rp::G_SUSPECT_COP : rp::G_SPEEDING, voice, -1, colour);
        const int v = SpeedValue(suspect);
        if (v && Chance(70)) Push(k, rp::G_SPEED, voice, -1, -1, v);
        else if (v >= 200 && Chance(50)) Push(k, rp::G_CODE9, voice);
        const int r = RandN(100);
        if (r < 30) Push(k, rp::G_START, voice);
        else if (r < 40) Push(k, rp::G_CODE2, voice);
        Click(k);
        Push(k, rp::G_ALL_UNITS, rp::V_DISPATCH, -1, -1, 0, 250);
        Push(k, rp::G_UNIT, rp::V_DISPATCH, unit, -1, 0, 60);
        Push(k, rp::G_SUSPECT_DISPATCH, rp::V_DISPATCH, -1, colour, 0, 60);
        Click(k);
        break;
    }
    case RK_REACQUIRE: {
        // 00414D80: COP_ID, 0x2A, SUSPECT 0x24, SPEED, CLICK, DISP + DISP_UNIT, SUSPECT 0x26 | 0x7B
        CallIn(k, voice, unit);
        Push(k, Chance(60) ? rp::G_REACQUIRE : rp::G_IN_SIGHT, voice);
        if (Chance(40)) Push(k, rp::G_JOINING, voice);
        const int v = SpeedValue(suspect);
        if (v && Chance(50)) Push(k, rp::G_SPEED, voice, -1, -1, v);
        Click(k);
        if (Chance(50)) {
            Push(k, rp::G_ALL_UNITS, rp::V_DISPATCH, -1, -1, 0, 250);
            Push(k, rp::G_UNIT, rp::V_DISPATCH, unit, -1, 0, 60);
            Push(k, rp::G_SUSPECT_DISPATCH, rp::V_DISPATCH, -1, colour, 0, 60);
        } else {
            Push(k, Chance(50) ? rp::G_CONTINUE : rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        }
        Click(k);
        break;
    }
    case RK_BACKUP: {
        // 00414FA0: COP_ID, 0x2B, CLICK, DISP 2 + DISP_UNIT + 0x2C, CLICK; then 004151F0 for a second unit
        CallIn(k, voice, unit);
        Push(k, rp::G_BACKUP, voice);
        Click(k);
        Push(k, rp::G_ALL_AVAILABLE, rp::V_DISPATCH, -1, -1, 0, 250);
        Push(k, rp::G_UNIT, rp::V_DISPATCH, unit, -1, 0, 60);
        Push(k, rp::G_NEEDS_BACKUP, rp::V_DISPATCH, -1, -1, 0, 60);
        Click(k);
        const int other = OtherCop(copId);
        const int u2 = UnitOf(other), v2 = VoiceOf(other);
        Click(k);
        Push(k, rp::G_CALL_IN, v2, u2, -1, 0, 900);
        Push(k, rp::G_GO_AHEAD, rp::V_DISPATCH, u2);
        Push(k, rp::G_BACKUP_ANSWER, v2);
        if (Chance(40)) Push(k, rp::G_JOINING, v2);
        Click(k);
        Push(k, rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    }
    case RK_ROADBLOCK_REQUEST:
        // 004154E0: COP_ID, 0x3B, CLICK, DISP_UNIT + 0x3A (granted), CLICK
        CallIn(k, voice, unit);
        Push(k, rp::G_ROADBLOCK_REQUEST, voice);
        Click(k);
        Push(k, rp::G_GO_AHEAD, rp::V_DISPATCH, unit, -1, 0, 250);
        Push(k, rp::G_ROADBLOCK_GRANTED, rp::V_DISPATCH, -1, -1, 0, 60);
        Click(k);
        Push(k, rp::G_COP_ACK, voice, -1, -1, 0, 200);
        Click(k);
        break;
    case RK_ROADBLOCK_SET:
        // 004157E0: COP_ID, 0x3D, CLICK, DISP 0 + 0x3C, CLICK
        CallIn(k, voice, unit);
        Push(k, rp::G_ROADBLOCK_SET, voice);
        Click(k);
        Push(k, rp::G_ALL_UNITS, rp::V_DISPATCH, -1, -1, 0, 250);
        Push(k, rp::G_ROADBLOCK_SET_DISPATCH, rp::V_DISPATCH, -1, -1, 0, 60);
        Click(k);
        break;
    case RK_ROADBLOCK_RUN:
        // 00415C10: COP_ID, 0x40 | SUSPECT 0x89, CLICK
        CallIn(k, voice, unit);
        Push(k, rp::G_ROADBLOCK_RUN, voice);
        Click(k);
        Push(k, rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    case RK_EVADE:
        // 00414C70: COP_ID, 0x29 | 0x7A | SUSPECT 0x78 / 0x79, CLICK, DISP_CALL 0x0A, CLICK
        CallIn(k, voice, unit);
        Push(k, Chance(55) ? rp::G_EVADE : rp::G_LOST, voice);
        Click(k);
        if (Chance(50)) {
            Push(k, rp::G_ALL_UNITS, rp::V_DISPATCH, -1, -1, 0, 250);
            Push(k, rp::G_LOOKOUT, rp::V_DISPATCH, -1, -1, 0, 60);
        } else {
            Push(k, rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        }
        Click(k);
        break;
    case RK_SUSPECT_CRASHED:
        // 00415B30: COP_ID, 0x3E, CLICK
        CallIn(k, voice, unit);
        Push(k, rp::G_SUSPECT_CRASHED, voice);
        Click(k);
        Push(k, rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    case RK_NOT_STOPPING:
        CallIn(k, voice, unit);
        Push(k, rp::G_NOT_RESPONDING, voice);
        Click(k);
        Push(k, Chance(50) ? rp::G_CONTINUE : rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    case RK_COP_DISABLED:
        // 004158D0: COP_ID, 0x31 | 0x30, CLICK
        CallIn(k, voice, unit);
        Push(k, rp::G_COP_DISABLED, voice);
        Click(k);
        Push(k, Chance(60) ? rp::G_WRECKER : rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    case RK_PULL_OVER:
        Push(k, rp::G_PULL_OVER, rp::V_MEGAPHONE);
        break;
    case RK_TICKET: {
        // the warning at the stop (NFS4 004017D0 -> 005259B0, copspchN 32-40)
        PursuitState st;
        const bool last = PursuitRules_Get(suspectIdx, &st) &&
                          st.tickets == (st.ticketLimit > 0 ? st.ticketLimit : g_cfg.arrestTickets) - 1;
        if (g_toPlayer || g_nearStop) Push(k, last ? rp::G_LAST_WARNING : rp::G_WARNING, rp::V_MEGAPHONE);
        if (!g_toPlayer) {
            // an AI racer let go with a ticket: the unit reports the stop over the radio (user 2026-10-17)
            CallIn(k, voice, unit);
            Push(k, rp::G_ARREST_RADIO, voice, -1, -1, 4);
            Click(k);
            Push(k, rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
            Click(k);
        }
        break;
    }
    case RK_ARREST:
        // to the suspect, then the radio (0x2E: COP_ID, "Suspect apprehended", CLICK, DISP_CALL, CLICK)
        if (g_toPlayer) Push(k, rp::G_ARREST, rp::V_MEGAPHONE);
        CallIn(k, voice, unit);
        Push(k, rp::G_ARREST_RADIO, voice);
        Click(k);
        Push(k, rp::G_DISPATCH_ACK, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    case RK_STATUS: {
        // dispatch status call (dispA 80-83, NFS4 00416590), the unit answers with what it sees
        Click(k);
        Push(k, rp::G_UNIT, rp::V_DISPATCH, unit);
        Push(k, rp::G_STATUS_REQUEST, rp::V_DISPATCH, -1, -1, 0, 60);
        Click(k);
        const int v = SpeedValue(suspect);
        Push(k, rp::G_COP_ACK, voice, -1, -1, 0, 400);
        if (v) Push(k, rp::G_SPEED, voice, -1, -1, v);
        else Push(k, rp::G_IN_SIGHT, voice);
        if (v >= 180 && Chance(40)) Push(k, rp::G_CODE9, voice);
        Click(k);
        Push(k, rp::G_CONTINUE, rp::V_DISPATCH, -1, -1, 0, 250);
        Click(k);
        break;
    }
    default:
        break;
    }
}

const float kCooldownS[RK_COUNT] = {
    20.0f,  // start
    25.0f,  // reacquire
    30.0f,  // backup
    40.0f,  // roadblock request
    20.0f,  // roadblock set
    15.0f,  // evade
    25.0f,  // suspect crashed
    20.0f,  // cop disabled
    6.0f,   // pull over
    2.0f,   // ticket
    0.0f,   // arrest
    30.0f,  // status
    20.0f,  // roadblock run
    20.0f,  // not stopping
};
const char* const kKindName[RK_COUNT] = { "start", "reacquire", "backup", "roadblock request", "roadblock set",
                                          "evade", "suspect crashed", "cop disabled", "pull over", "ticket",
                                          "arrest", "status", "roadblock run", "not stopping" };

bool Megaphone(int kind) { return kind == RK_PULL_OVER || kind == RK_TICKET || kind == RK_ARREST; }

bool VoicePlaying() {
    return g_voice >= 0 && GCall(kFinished, g_voice) == 0;
}

void StopNow() {
    if (g_voice >= 0 && GCall(kFinished, g_voice) == 0) GCall(kStopVoice, g_voice);
    g_voice = -1;
    g_voiceKind = -1;
    g_qn = 0;
}

bool Exchange(int kind, int copIdx, int suspectIdx) {
    if (!g_installed || g_handle < 0 || kind < 0 || kind >= RK_COUNT) return false;
    const uint32_t tick = Tick();
    if (g_cooldown[kind] && tick < g_cooldown[kind]) return false;
    const bool busy = g_qn > 0 || VoicePlaying();
    const int pi = G<int>(kPlayerPerp);
    const int playerCar = (pi >= 0 && pi < CARS_MAX) ? G<int>(kPerps + 4 * pi) : 0;
    g_toPlayer = suspectIdx < 0 || !playerCar || Rd<int>(playerCar, 0x520) == suspectIdx;
    // the player (a cop) at an AI racer's stop hears the megaphone; a ticket far away is a radio report
    const int stopCar = !g_toPlayer && suspectIdx >= 0 ? CarByIndex(suspectIdx) : 0;
    g_nearStop = stopCar && Dist(playerCar, stopCar) < 50.0f;
    if (!g_toPlayer && Megaphone(kind) && kind != RK_ARREST && kind != RK_TICKET) return false;
    if (Megaphone(kind) && g_toPlayer) {
        // the suspect is spoken to: cut the radio chatter; a pull-over line still playing is
        // finished first unless this is the arrest (the race ends a few seconds after it)
        if (kind != RK_ARREST && g_voiceKind >= 0 && Megaphone(g_voiceKind) && VoicePlaying()) {
            g_qn = 0;
        } else {
            StopNow();
            g_nextPlay = tick + 2;
        }
    } else if (busy) {
        if (kind == RK_STATUS || kind == RK_REACQUIRE) return false;
        if (g_qn > kQueueMax - 20) return false;   // room for a whole exchange, never half of one
    }
    const int suspect = suspectIdx >= 0 ? CarByIndex(suspectIdx) : 0;
    if (copIdx < 0) copIdx = NearestCop(suspect, true);
    if (copIdx < 0) copIdx = NearestCop(suspect, false);
    if (copIdx < 0) copIdx = VirtualUnit(-1);
    BuildExchange(kind, copIdx, suspect, suspectIdx);
    g_cooldown[kind] = tick + (uint32_t)(kCooldownS[kind] * 64.0f);
    ++g_exchanges;
    if (g_cfg.log && g_exchanges <= 60) {
        const int c = SuspectColour(suspectIdx);
        Log("PUR12 radio: exchange %s: cop %d unit %s voice %d, suspect %d colour %08X -> %s, %d lines queued (tick %u)",
            kKindName[kind], copIdx, rp::kUnitNames[UnitOf(copIdx)], VoiceOf(copIdx), suspectIdx,
            (unsigned)BodyArgb(suspectIdx), c >= 0 ? rp::kColourWords[c] : "no colour", g_qn, tick);
    }
    return true;
}

// a line that stops well before its length was cut by someone else: log it (diagnostic)
uint32_t g_voiceStart = 0, g_voiceExpect = 0;
int g_voiceSlot = -1;
unsigned g_cutLogs = 0;
void NoteFinished(uint32_t tick) {
    if (g_voice < 0 || !g_voiceStart || VoicePlaying()) return;
    const uint32_t ran = tick - g_voiceStart;
    if (ran * 10 < g_voiceExpect * 6 && g_cfg.log && ++g_cutLogs <= 20)
        Log("PUR12 radio: slot %d stopped after %u ticks, its length is %u ticks", g_voiceSlot, ran, g_voiceExpect);
    g_voiceStart = 0;
}

void PlayNext(uint32_t tick) {
    NoteFinished(tick);
    if (!g_qn || g_handle < 0) return;
    if (VoicePlaying()) return;
    const Line l = g_queue[0];
    if (g_voice >= 0) {
        // the last line has just ended: the pause before the next one starts now
        // (150-300 ms, plus the extra pause some lines ask for, e.g. before dispatch answers)
        g_voice = -1;
        const int gap = g_cfg.gapMinMs + RandN(g_cfg.gapMaxMs - g_cfg.gapMinMs + 1) + l.gapMs10 * 10;
        g_nextPlay = tick + MsToTicks(gap);
        return;
    }
    if (tick < g_nextPlay) return;
    memmove(g_queue, g_queue + 1, sizeof(Line) * (size_t)(g_qn - 1));
    --g_qn;
    if (l.group == rp::G_CLICK && g_lastGroup == rp::G_CLICK) return;     // end click + next start click: one
    const int pi = PickPhrase(l);
    if (pi < 0) {
        if (g_cfg.log && g_played < 200) Log("PUR12 radio: no phrase for group %s voice %d unit %d colour %d value %d",
                                             rp::kGroupNames[l.group], l.voice, l.unit, l.colour, l.value);
        return;
    }
    const rp::Phrase& p = rp::kPhrases[pi];
    int pan = 0;
    if (g_cfg.pan > 0 && g_cfg.pan < 0x4000) {
        if (p.voice == rp::V_DISPATCH) pan = 0x10000 - g_cfg.pan;      // left of centre
        else if (p.voice >= rp::V_COP_A && p.voice <= rp::V_COP_C) pan = g_cfg.pan;
    }
    g_voice = (int)GCall(kPlay, g_handle, p.slot, pan, 0x7F, 0x40, 0x10000, 0x7F);
    g_voiceKind = l.kind;
    if (g_voice >= 0 && g_cfg.volume > 0.0f) {
        int vol = (int)((float)G<int>(kSfxVolume) * g_cfg.volume + 0.5f);
        if (vol > 127) vol = 127;
        if (vol < 0) vol = 0;
        GCall(kSetVolume, g_voice, vol);
    }
    g_lastSlot = p.slot;
    g_lastGroup = p.group;
    g_voiceStart = g_voice >= 0 ? tick : 0;
    g_voiceExpect = (uint32_t)p.ms * 64u / 1000u;
    g_voiceSlot = p.slot;
    g_lastTalk = tick;
    ++g_played;
    if (g_cfg.log && g_played <= 400)
        Log("PUR12 radio: slot %d [%s] \"%s\" -> voice %d (tick %u)", p.slot, rp::kGroupNames[p.group], p.text, g_voice, tick);
}

// ---- auto events (radio2_auto): the player's pursuit state from PUR3, roadblocks from PUR2

struct AutoState {
    bool valid = false;
    PursuitState prev;
    unsigned roadblocks = 0;
    float prevSpeed = 0.0f;
    uint32_t speedTick = 0;
    float evadePeak = 0.0f;
    uint8_t copWrecked[CARS_MAX] = {};
    uint32_t pursuitSince = 0;   // PUR13: one level, so backup is called after a while instead of on a level up
    bool backupCalled = false;
};
AutoState g_auto;

// PUR13: the AI racers' pursuits are on the radio too (start, ticket, evade, arrest; the megaphone only at the player's own stop)
struct AiWatch { int car = 0; PursuitState prev; bool valid = false; };
AiWatch g_aiWatch[CARS_MAX];

void AutoTickAi(uint32_t tick) {
    (void)tick;
    const int pi = G<int>(kPlayerPerp);
    const int n = G<int>(kPerpCount);
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        if (i == pi) continue;
        const int car = G<int>(kPerps + 4 * i);
        if (!car) continue;
        const int idx = Rd<int>(car, 0x520);
        if (idx < 0 || idx >= CARS_MAX) continue;
        PursuitState st;
        if (!PursuitRules_Get(idx, &st)) continue;
        AiWatch& w = g_aiWatch[idx];
        if (w.car != car) { w = AiWatch(); w.car = car; }
        if (w.valid) {
            if (st.inPursuit && !w.prev.inPursuit) Exchange(RK_PURSUIT_START, -1, idx);
            if (st.eventSeq != w.prev.eventSeq) {
                if (st.lastEvent == 2) Exchange(RK_TICKET, -1, idx);
                else if (st.lastEvent == 3) Exchange(RK_ARREST, -1, idx);
                else if (st.lastEvent == 4) Exchange(RK_EVADE, -1, idx);
            }
        }
        w.prev = st;
        w.valid = true;
    }
}

void AutoTick(uint32_t tick) {
    AutoTickAi(tick);
    const int pi = G<int>(kPlayerPerp);
    if (pi < 0 || pi > 15 || pi >= G<int>(kPerpCount)) return;
    const int car = G<int>(kPerps + 4 * pi);
    if (!car) return;
    const int idx = Rd<int>(car, 0x520);
    PursuitState st;
    if (!PursuitRules_Get(idx, &st)) return;
    const unsigned rb = CopAi_Roadblocks();
    const float v = Speed(car);
    if (!g_auto.valid) {
        g_auto.valid = true;
        g_auto.prev = st;
        g_auto.roadblocks = rb;
        g_auto.prevSpeed = v;
        g_auto.speedTick = tick;
        const int n = G<int>(kCopCount);
        for (int i = 0; i < n && i < CARS_MAX; ++i) {
            const int cop = G<int>(kCops + 4 * i);
            const int ci = cop ? Rd<int>(cop, 0x520) : -1;
            if (ci >= 0 && ci < CARS_MAX) g_auto.copWrecked[ci] = Rd<int>(cop, 0x42C) != 0;
        }
        return;
    }
    const PursuitState& pv = g_auto.prev;
    if (st.eventSeq != pv.eventSeq) {
        if (st.lastEvent == 1) Exchange(RK_PULL_OVER, -1, idx);
        else if (st.lastEvent == 2) Exchange(RK_TICKET, -1, idx);
        else if (st.lastEvent == 3) Exchange(RK_ARREST, -1, idx);
        else if (st.lastEvent == 4) Exchange(RK_EVADE, -1, idx);
    }
    if (st.inPursuit && !pv.inPursuit) {
        Exchange(RK_PURSUIT_START, -1, idx);
        g_auto.pursuitSince = tick;
        g_auto.backupCalled = false;
    }
    if (st.inPursuit && !g_auto.backupCalled && tick - g_auto.pursuitSince > 25u * 64u) {
        g_auto.backupCalled = true;
        Exchange(RK_BACKUP, -1, idx);
    }
    // told to pull over, drove off without a ticket (PUR3 "pull over ignored")
    if (pv.pullingOver && !st.pullingOver && st.eventSeq == pv.eventSeq && !st.arrested)
        Exchange(RK_NOT_STOPPING, -1, idx);
    if (st.level > pv.level) Exchange(RK_BACKUP, -1, idx);
    if (rb > g_auto.roadblocks) {
        // the nearest chasing unit asks for it, another unit (the one sent ahead) reports it set up
        // (a busy radio skips the request: the "roadblock is in place" report matters more)
        const int asker = NearestCop(car, true);
        if (g_qn <= 12) Exchange(RK_ROADBLOCK_REQUEST, asker, idx);
        Exchange(RK_ROADBLOCK_SET, asker >= 0 ? OtherCop(asker) : -1, idx);
    }
    // re-acquire: the evade timer ran past 40 % and a cop got close again
    if (st.inPursuit) {
        if (st.evadeProgress > g_auto.evadePeak) g_auto.evadePeak = st.evadeProgress;
        if (g_auto.evadePeak > 0.4f && st.evadeProgress < 0.05f) {
            g_auto.evadePeak = 0.0f;
            Exchange(RK_REACQUIRE, -1, idx);
        }
    } else {
        g_auto.evadePeak = 0.0f;
    }
    // the suspect crashed: lost more than 60 km/h within half a second while not pulling over
    if (tick - g_auto.speedTick >= 32) {
        if (st.inPursuit && !st.pullingOver && !st.arrested && g_auto.prevSpeed - v > 60.0f / 3.6f && v < 8.0f)
            Exchange(RK_SUSPECT_CRASHED, -1, idx);
        g_auto.prevSpeed = v;
        g_auto.speedTick = tick;
    }
    // a cop wrecked by a heavy hit (+42C set by 00494500)
    const int n = G<int>(kCopCount);
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int cop = G<int>(kCops + 4 * i);
        if (!cop) continue;
        const int ci = Rd<int>(cop, 0x520);
        if (ci < 0 || ci >= CARS_MAX) continue;
        const uint8_t w = Rd<int>(cop, 0x42C) != 0;
        if (w && !g_auto.copWrecked[ci] && st.inPursuit) Exchange(RK_COP_DISABLED, ci, idx);
        g_auto.copWrecked[ci] = w;
    }
    // chatter during a long pursuit
    if (st.inPursuit && !st.pullingOver && g_cfg.chatterS > 0.0f && !g_qn && st.lastEventAgoS > 10.0f &&
        tick - g_lastTalk > (uint32_t)(g_cfg.chatterS * 64.0f))
        Exchange(RK_STATUS, -1, idx);
    g_auto.prev = st;
    g_auto.roadblocks = rb;
}

void TickBody() {
    const uint32_t tick = Tick();
    if (tick == g_lastTick) return;
    if (g_newRace || (tick < g_lastTick && g_lastTick != 0xFFFFFFFF)) {   // a new race
        g_auto = AutoState();
        for (AiWatch& w : g_aiWatch) w = AiWatch();
        g_newRace = false;
    }
    g_lastTick = tick;
    if (g_handle < 0) return;
    if (g_cfg.autoEvents) AutoTick(tick);
    PlayNext(tick);
}

void __cdecl H_AudioUpdate() {
    NetPursuit_SirenCars(true);
    GOrig(kAudioUpdate);
    NetPursuit_SirenCars(false);
    Radio_Tick();
}

} // namespace

// ------------------------------------------------------------------- API ---

void PursuitRadio_Configure(const PursuitRadioConfig& cfg) {
    g_cfg = cfg;
    if (g_cfg.gapMinMs < 0) g_cfg.gapMinMs = 0;
    if (g_cfg.gapMaxMs < g_cfg.gapMinMs) g_cfg.gapMaxMs = g_cfg.gapMinMs;
}

// web: overrides in runtime/pu_pur.c: 004B0D70 from 004B684E, 004A6B80 from 004A8B35, 004A8120 from 004150E3
bool PursuitRadio_Install() {
    if (g_installed) return true;
    if (!g_cfg.enabled) return false;
    g_bankOk[0] = BankMatches("GameData/Sounds/SND_radio.bnk");
    g_bankOk[1] = BankMatches("GameData/Sounds/SND_radio_uk.bnk");
    g_bankOk[2] = BankMatches("GameData/Sounds/SND_radio_de.bnk");
    g_bankOk[3] = BankMatches("GameData/Sounds/SND_radio_fr.bnk");
    if (!g_bankOk[0]) {
        Log("PUR12 radio: GameData/Sounds/SND_radio.bnk missing or not the bank radio_phrases.h was built for "
            "(%d slots, %d phrases)", rp::kBankSlots, rp::kPhraseCount);
        return false;
    }
    const int* entry = (const int*)(uintptr_t)(kBankTable + 16 * kEntry);
    g_installed = true;
    Log("PUR12 radio: on; SND_radio.bnk (%d slots, %d phrases)%s%s%s; accent %d; bank entry %d (now handle %d data %08X), auto events %d",
        rp::kBankSlots, rp::kPhraseCount, g_bankOk[1] ? " + SND_radio_uk.bnk" : "",
        g_bankOk[2] ? " + SND_radio_de.bnk" : "", g_bankOk[3] ? " + SND_radio_fr.bnk" : "", g_cfg.accent, kEntry, entry[0],
        (unsigned)entry[2], g_cfg.autoEvents ? 1 : 0);
    return true;
}

// ---- web entry points (runtime/pu_pur.c) ----
extern "C" int pur_radio_on(void) { return g_installed; }
extern "C" void pur_radio_after_banks(void) { H_AfterBanks(); }
extern "C" void pur_radio_free_banks(void) { H_FreeBanks(); }
extern "C" void pur_radio_audio_update(void) { H_AudioUpdate(); }

bool Radio_Exchange(int kind, int copCarIndex, int suspectCarIndex) {
    bool ok = false;
    __try { ok = Exchange(kind, copCarIndex, suspectCarIndex); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR12 radio: fault in Radio_Exchange(%d)", kind);
    }
    return ok;
}

void Radio_Tick() {
    if (!g_installed) return;
    __try { TickBody(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR12 radio: fault in the tick");
    }
}

void Radio_Stop() {
    if (!g_installed) return;
    __try { StopNow(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR12 radio: fault in Radio_Stop");
    }
}

bool Radio_Talking() {
    if (!g_installed || g_handle < 0) return false;
    bool talking = false;
    __try { talking = VoicePlaying(); }
    __except (EXCEPTION_EXECUTE_HANDLER) { talking = false; }
    return talking;
}

bool Radio_Ready() { return g_installed && g_handle >= 0; }
#else
void PursuitRadio_Configure(const PursuitRadioConfig&) {}
bool PursuitRadio_Install() { Log("PUR12 radio: off (no gen/radio_phrases.h, see gen.sh)"); return false; }
bool Radio_Exchange(int, int, int) { return false; }
void Radio_Tick() {}
void Radio_Stop() {}
bool Radio_Talking() { return false; }
bool Radio_Ready() { return false; }
extern "C" int pur_radio_on(void) { return 0; }
extern "C" void pur_radio_after_banks(void) {}
extern "C" void pur_radio_free_banks(void) {}
extern "C" void pur_radio_audio_update(void) {}
#endif
