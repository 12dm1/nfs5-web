// nfs5-web PUR-W online: the PC wrapper's net_pursuit.cpp (NET2, _mod 6b84805; evidence docs/findings/NET2-network-hot-
// pursuit.md in the PC mod). Hot Pursuit in an online race: MODE "Hot pursuit" (setup record 0x14 = 3, web/online/
// netgather.mjs fills the racers up to 3 with bots). Every client appends the same cop cars at the network race build;
// the game's creator (slot 0) runs them and sends their state with its own car state; the others apply it.
// Entered from runtime/pu_pur.c (pur_net_*), which the ON1 overrides in runtime/pu_net.c and the hooks call.
// Not ported: the police car by the field's strength (the track's own list), player cops (their siren flag).
#include "pur_compat.h"
#include "pursuit_fx.h"
#include "pursuit_rules.h"
#include "../pu_cars.h"

namespace {

const uint32_t kGameType  = 0x006573E8;   // 3 = network
const uint32_t kRaceType  = 0x006573EC;   // 1 = pursuit
const uint32_t kModeVar   = 0x00657408;   // COMMSPOSITIONAL = the MODE combo (ON1 race modes)
const int kModeHotPursuit = 3;            // web row 3 ("Hot pursuit"; the PC's race mode 2)
const uint32_t kCops      = 0x00657414;
const uint32_t kNumCars   = 0x00658080;   // +4 player race cars, +8 opponent race cars
const uint32_t kCarInfo   = CARS_INFO;    // CARS1: per car, stride 0x580
const uint32_t kTrackName = 0x00657444;
const uint32_t kTracks    = 0x00691C90;   // nfs5.trk records (stride 0x4A8), count at 00691C94
const uint32_t kCarTable  = CARS_L_CARS;  // CARS1
const int kStride = 0x580;
const int kCiClass = 0x008, kCiAidrive = 0x144, kCiFile = 0x228, kCiSpec = 0x268, kCiAiSpec = 0x2A8,
          kCiSound = 0x2E8, kCiName = 0x534, kCiCarId = 0x574, kCiReady = 0x578;
const int kClassCop = 8;
const int kMaxCops = 5;

bool g_log = true;

struct CopCar { int id; char name[48], model[32], spec[32], ais[32], sound[16]; };
CopCar g_copCars[8];
int g_copCount = -1;

void LoadCopCars() {
    if (g_copCount >= 0) return;
    g_copCount = 0;
    char path[1024];
    FILE* f = fileio_resolve_game("FEData\\Data\\nfs5.car", path, sizeof path) ? fopen(path, "rb") : nullptr;
    if (!f) { Log("NET2: nfs5.car not readable"); return; }
    static uint8_t rec[0x670];
    while (fread(rec, 1, sizeof rec, f) == sizeof rec && g_copCount < 8) {
        if (*(const int16_t*)(rec + 0x1F4) != 2) continue;
        CopCar& c = g_copCars[g_copCount++];
        c.id = *(const uint16_t*)rec;
        snprintf(c.name, sizeof c.name, "%s", (const char*)rec + 0x002);
        snprintf(c.model, sizeof c.model, "%s", (const char*)rec + 0x07F);
        snprintf(c.spec, sizeof c.spec, "%s", (const char*)rec + 0x0B1);
        snprintf(c.ais, sizeof c.ais, "%s", (const char*)rec + 0x115);
        snprintf(c.sound, sizeof c.sound, "%s", (const char*)rec + 0x179);
        // the two 356B police records name the civilian model (N1 cop_cars does the same fix)
        if (_stricmp(c.model, "356B") == 0) snprintf(c.model, sizeof c.model, "%s", strstr(c.name, "German") ? "cop356_german" : "cop356");
    }
    fclose(f);
}

const CopCar* CopById(int id) {
    for (int i = 0; i < g_copCount; ++i) if (g_copCars[i].id == id) return &g_copCars[i];
    return nullptr;
}

// the race track's cop list (+8A, 5 car ids), German / French as H_CopModel
void TrackCops(int out[5]) {
    static const int kDefault[5] = { 219, 131, 219, 131, 219 };
    memcpy(out, kDefault, sizeof kDefault);
    const char* track = (const char*)(uintptr_t)kTrackName;
    const uint8_t* recs = *(const uint8_t* const*)(uintptr_t)kTracks;
    const int n = *(const int*)(uintptr_t)(kTracks + 4);
    for (int i = 0; recs && i < n && i < 64; ++i) {
        const uint8_t* r = recs + i * 0x4A8;
        if (_stricmp((const char*)r + 8, track) != 0) continue;
        bool any = false;
        for (int k = 0; k < 5; ++k) { out[k] = *(const int16_t*)(r + 0x8A + 2 * k); any = any || out[k] > 0; }
        if (!any) memcpy(out, kDefault, sizeof kDefault);
        break;
    }
    const bool german = _strnicmp(track, "germany", 7) == 0 || _strnicmp(track, "forest", 6) == 0 ||
                        _strnicmp(track, "autobahn", 8) == 0;
    for (int k = 0; k < 5; ++k) {
        if (german) { if (out[k] == 219) out[k] = 220; else if (out[k] == 131) out[k] = 211; }
        else { if (out[k] == 220) out[k] = 219; else if (out[k] == 211) out[k] = 131; }
    }
}

// A cop car's setup block as the single-player race setup writes it (the PC's net_cop_template.h, dumped from a fe=0
// race with car[N].class=cop): class 8, no parts / damage, GEOMCONFIG +32C..+50B all FF. The slot would otherwise keep
// the parts / geometry of the car there before, and the car visual init crashes (00523FD0).
void CleanCopBlock(uint8_t* ci) {
    memset(ci, 0, kStride);
    ci[0x000] = 0x0B;
    ci[0x116] = ci[0x11A] = ci[0x11E] = 0x32;
    ci[0x132] = ci[0x136] = 0x01;
    ci[0x13E] = ci[0x142] = 0x23;
    ci[0x14C] = 0x03;
    for (int o = 0x154; o <= 0x160; o += 4) *(float*)(ci + o) = 1.0f;   // 0000803F at +156/+15A/+15E/+162 (high halves)
    static const uint8_t kPaint[16] = { 0x0B, 0x04, 0xFF, 0xFF, 0x0B, 0x04, 0xFF, 0xFF, 0x0B, 0x04, 0xFF, 0xFF, 0x75, 0xAB, 0xC6, 0xFF };
    memcpy(ci + 0x218, kPaint, sizeof kPaint);
    memset(ci + 0x32C, 0xFF, 0x1E0);
    memset(ci + 0x510, 0xFF, 4);
}

// --- the cops' state over the network ------------------------------------------
// The host (slot 0) runs the cop AI and sends, with every own car state packet (0055D4D0 from 0048EE7A), one BE packet
// per AI cop: [BE][0x80 | car index][flags: 1 chases (+ECC bit 2, light bar / siren), 2 on the road (+7F)][0]
// [36-byte state of 004A0110][slice s16][direction s8][0]. web/online/netgather.mjs relays any slot byte. A client sees
// them at 0048F61E (the stock code then drops them: no member has slot 0x80+), and makes its own cop car a remote car:
// real physics + human control tasks and +DAC = 1, so the physics tick moves it to the packet target.
const uint32_t kBuildState = 0x004A0110;   // cdecl(body, car)
const uint32_t kSendLink   = 0x0055D4D0;   // cdecl(link, buf, len)
const uint32_t kApplyState = 0x004A0DF0;   // cdecl(car, body)
const uint32_t kTaskList   = 0x00606AD0;
const uint32_t kRealPhysics = 0x0049FD30, kHumanCtl = 0x004991E0, kPuppet = 0x00408360, kPuppetCtl = 0x00516950;
const uint32_t kResetPhysics = 0x0049E220;
const uint32_t kRemotePre = 0x0049AF70;    // priority-6 task of a remote / human car
const uint32_t kPlaceCop  = 0x00407890;    // cdecl(car, slice, dir, dir2, moving)

int OwnSlot() {
    const int c = *(const int*)(uintptr_t)0x00628C70;
    return c ? *(const int*)(uintptr_t)(c + 0xDC) : -1;
}

uint32_t g_raceTick = 0xFFFFFFFF;
bool g_remote[CARS_MAX];
unsigned g_hostPackets = 0, g_clientPackets = 0;

void NewRaceCheck() {
    const uint32_t tick = *(const uint32_t*)(uintptr_t)0x00606AC4;
    if (tick < g_raceTick || g_raceTick == 0xFFFFFFFF) memset(g_remote, 0, sizeof g_remote);
    g_raceTick = tick;
}

void MakeRemote(int car, int idx, const char* what) {
    const int list = *(const int*)(uintptr_t)kTaskList;
    const int n = list ? *(const int*)(uintptr_t)(list + 4) : 0;
    int swapped = 0;
    for (int i = 0; i < n && i < 512; ++i) {
        uint32_t* e = (uint32_t*)(uintptr_t)(list + 8 + i * 0x10);
        if ((int)e[2] != car) continue;
        // a remote car's tasks (the host's car on a client): 6 0049AF70, 1E real physics
        if (e[1] == kPuppet) { e[1] = e[0] == 6 ? kRemotePre : kRealPhysics; ++swapped; }
        else if (e[1] == kPuppetCtl) { e[1] = kHumanCtl; ++swapped; }
    }
    float* vel = (float*)(uintptr_t)(car + 0x33C);
    vel[0] = vel[1] = vel[2] = 0.0f;
    GCall(kResetPhysics, car);
    *(uint32_t*)(uintptr_t)(car + 0xE1C) = kRealPhysics;
    *(uint32_t*)(uintptr_t)(car + 0xE14) = kHumanCtl;
    *(int*)(uintptr_t)(car + 0xDAC) = 1;       // remote: moved to the network target
    *(int*)(uintptr_t)(car + 0xDA8) = 0;
    *(int*)(uintptr_t)(car + 0x70) = 0;
    g_remote[idx] = true;
    if (g_log) Log("NET2: %s car %d is the host's now (tasks swapped %d)", what, idx, swapped);
}

} // namespace

bool NetPursuit_Active() {
    return *(const int*)(uintptr_t)kGameType == 3 && *(const int*)(uintptr_t)kModeVar == kModeHotPursuit;
}
bool NetPursuit_Client() { return NetPursuit_Active() && OwnSlot() > 0; }
// the PC race mode numbers (0 PvP, 1 PvE, 2 hot pursuit) the PC pursuit code asks for
int RaceModes_Current() {
    const int m = *(const int*)(uintptr_t)kModeVar;
    return m == kModeHotPursuit ? 2 : m == 2 ? 102 : m;
}
bool NetPursuit_RemoteSiren(int) { return false; }   // player cops: not ported

void NetPursuit_LeaveRace() {
    GCall(0x004AB270);
    GCall(0x004120F0);
    *(int*)(uintptr_t)0x00606A90 = 0;
    *(int*)(uintptr_t)0x00606A8C = 1;
    *(int*)(uintptr_t)0x00606A88 = 0;
    if (*(const int*)(uintptr_t)0x005E99F4 < 2) {
        *(int*)(uintptr_t)0x00657424 = 3;
        GCall(0x00416AC0, 1);
    }
    Log("NET2: the player leaves the race");
}

// ---- web entry points (runtime/pu_pur.c) ----

// 004B5051 (0048D6A0 at the network race build, runtime/pu_net.c after its bot-car fixes): NUMCARS still counts 8 player
// slots plus the AI opponents; right after, 004B4DA0 sets NUMCARS = NUMCARS - 8 + participants (comms+E5) and
// NUMPLAYERRACECARS = participants. The cops go at dense indices participants + opponents + k.
extern "C" void pur_net_after_build(void) {
    if (g_log)
        Log("NET2: network build: game type %d, MODE %d, cars %d (players %d, opponents %d), race type %d, cops %d",
            *(const int*)(uintptr_t)kGameType, *(const int*)(uintptr_t)kModeVar, *(const int*)(uintptr_t)kNumCars,
            *(const int*)(uintptr_t)(kNumCars + 4), *(const int*)(uintptr_t)(kNumCars + 8),
            *(const int*)(uintptr_t)kRaceType, *(const int*)(uintptr_t)kCops);
    if (!NetPursuit_Active()) return;
    LoadCopCars();
    const int comms = *(const int*)(uintptr_t)0x00628C70;
    const uint8_t e5 = comms ? *(const uint8_t*)(uintptr_t)(comms + 0xE5) : 0;
    int players = 0;
    for (int b = 0; b < 8; ++b) players += (e5 >> b) & 1;
    const int opponents = *(const int*)(uintptr_t)(kNumCars + 8);
    const int racers = players + opponents;
    int cops = CARS_MAX - racers;
    if (cops > kMaxCops) cops = kMaxCops;
    if (cops <= 0 || racers < 1) return;
    int ids[5];
    TrackCops(ids);
    for (int k = 0; k < cops; ++k) {
        const CopCar* c = CopById(ids[k % 5]);
        if (!c) c = CopById(219);
        if (!c) { Log("NET2: no police car record %d", ids[k % 5]); return; }
        uint8_t* ci = (uint8_t*)(uintptr_t)(kCarInfo + (uint32_t)(racers + k) * kStride);
        CleanCopBlock(ci);
        *(int*)(ci + 0x174) = racers + k;                // its car index
        snprintf((char*)ci + 0x17C, 32, "cop");          // driver name
        *(int*)(ci + kCiClass) = kClassCop;
        *(int*)(ci + kCiAidrive) = 0;
        snprintf((char*)ci + kCiFile, 32, "%s", c->model);
        snprintf((char*)ci + kCiSpec, 32, "%s", c->spec);
        snprintf((char*)ci + kCiAiSpec, 32, "%s", c->ais);
        snprintf((char*)ci + kCiSound, 16, "%s", c->sound);
        snprintf((char*)ci + kCiName, 32, "%s", c->name);
        *(int*)(ci + kCiCarId) = c->id;
        *(int*)(ci + kCiReady) = 1;
    }
    *(int*)(uintptr_t)kNumCars += cops;                 // 004B4DA0 then subtracts 8 and adds the players
    *(int*)(uintptr_t)kCops = 1;                         // a flag (cops on), as the race setup key 0x15
    *(int*)(uintptr_t)kRaceType = 1;
    Log("NET2: network hot pursuit on '%.15s': %d racers + %d cops (ids %d %d %d %d %d), race type 1, own slot %d",
        (const char*)(uintptr_t)kTrackName, racers, cops, ids[0], ids[1], ids[2], ids[3], ids[4], OwnSlot());
}

// after the creator's own car state went out (0055D4D0, len 0x28): one packet per AI cop
extern "C" void pur_net_host_send(uint32_t link) {
    if (!NetPursuit_Active() || OwnSlot() != 0) return;
    const int n = *(const int*)(uintptr_t)kNumCars;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(kCarTable + 4 * i);
        if (!car) continue;
        const uint32_t f = *(const uint32_t*)(uintptr_t)(car + 0x52C);
        if (!(f & 0x20) || (f & 0x200)) continue;            // AI cops only
        static uint32_t pkt = 0;                              // guest memory: the game's send copies it
        if (!pkt) pkt = gheap_alloc(1, 0x2C, 1);
        uint8_t* p = (uint8_t*)(uintptr_t)pkt;
        memset(p, 0, 0x2C);
        p[0] = 0xBE;
        p[1] = (uint8_t)(0x80 | i);
        p[2] = (uint8_t)(((*(const uint32_t*)(uintptr_t)(car + 0xECC) & 2) ? 1 : 0) |
                         (*(const uint8_t*)(uintptr_t)(car + 0x7F) ? 2 : 0));
        GCall(kBuildState, pkt + 4, car);
        *(int16_t*)(p + 0x28) = *(const int16_t*)(uintptr_t)(car + 8);
        p[0x2A] = (uint8_t)(int8_t)(*(const int*)(uintptr_t)(car + 0xEB0) >= 0 ? 1 : -1);
        GCall(kSendLink, link, pkt, 0x2C);
        ++g_hostPackets;
    }
    if (g_log && (g_hostPackets & 2047) == 1) Log("NET2: %u cop packets sent", g_hostPackets);
}

// 0048F61E: a received BE packet (ebx = the message); slot byte 0x80 | car index = one of the host's cops
extern "C" void pur_net_packet(uint32_t msgAddr) {
    const uint8_t* msg = (const uint8_t*)(uintptr_t)msgAddr;
    if (!(msg[1] & 0x80) || !NetPursuit_Client()) return;
    NewRaceCheck();
    const int idx = msg[1] & 0x7F;
    if (idx >= CARS_MAX) return;
    const int car = *(const int*)(uintptr_t)(kCarTable + 4 * idx);
    if (!car || !(*(const uint32_t*)(uintptr_t)(car + 0x52C) & 0x20)) return;
    // the host's cop is on the road (+7F): a client cop still parked in the purgatory is let out at the host's slice by
    // the stock cop placement 00407890 (its tasks are reset there, so it is made remote again after)
    const bool active = (msg[2] & 2) != 0;
    if (active && !*(const uint8_t*)(uintptr_t)(car + 0x7F)) {
        const int slice = *(const int16_t*)(msg + 0x28);
        const int dir = (int8_t)msg[0x2A] >= 0 ? 1 : -1;
        GCall(kPlaceCop, car, slice, dir, dir, 1);
        g_remote[idx] = false;
        if (g_log) Log("NET2: cop car %d let out at slice %d (host)", idx, slice);
    }
    if (!g_remote[idx]) MakeRemote(car, idx, "cop");
    GCall(kApplyState, car, msgAddr + 4);
    uint32_t& ecc = *(uint32_t*)(uintptr_t)(car + 0xECC);
    ecc = (msg[2] & 1) ? (ecc | 2u) : (ecc & ~2u);
    if (g_log && (++g_clientPackets & 1023) == 1) Log("NET2: %u cop packets from the host applied", g_clientPackets);
}

// 00490140 from 0049B9C8: the physics tick moves a remote car (+DAC) to its packet target only when 00490140(car index)
// <= 2; that says 3 for a car no member owns - the host's cops. Those are "fresh" (0).
extern "C" int pur_net_cop_fresh(int idx) {
    return idx >= 0 && idx < CARS_MAX && g_remote[idx] && NetPursuit_Client();
}

// 004A0DF0: a member car got its state packet. On a client a host bot (an AI racer every PC builds as AI) becomes a
// remote car at its first packet, or its local AI fights the packets and its stuck timer puts it back on its slice
// (PC NET1 "host bots jumped on clients every 5 s"). Only in a network hot pursuit here (ON1's PvE keeps its behaviour).
extern "C" void pur_net_fed_car(uint32_t car) {
    if (!car || !NetPursuit_Client()) return;
    const uint32_t f = *(const uint32_t*)(uintptr_t)(car + 0x52C);
    if (!(f & 0x8) || (f & 0x20)) return;                         // an AI racer, not a cop
    NewRaceCheck();
    for (int i = 0; i < CARS_MAX; ++i)
        if (*(const uint32_t*)(uintptr_t)(kCarTable + 4 * i) == car) {
            if (!g_remote[i]) MakeRemote((int)car, i, "bot");
            return;
        }
}
