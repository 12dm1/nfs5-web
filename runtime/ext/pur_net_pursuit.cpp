// nfs5-web PUR-W online: the PC wrapper's net_pursuit.cpp (NET2, _mod 6b84805; evidence docs/findings/NET2-network-hot-
// pursuit.md in the PC mod). Hot Pursuit in an online race: MODE "Hot pursuit" (setup record 0x14 = 3, web/online/
// netgather.mjs fills the racers up to 3 with bots). Every client appends the same cop cars at the network race build;
// the game's creator (slot 0) runs them and sends their state with its own car state; the others apply it.
// Entered from runtime/pu_pur.c (pur_net_*), which the ON1 overrides in runtime/pu_net.c and the hooks call.
#include "pur_compat.h"
#include "pursuit_fx.h"
#include "pursuit_rules.h"
#include "../pu_cars.h"
#include "opp_similar.h"
#include <algorithm>
#include <vector>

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
std::vector<uint8_t> g_carFile;     // nfs5.car, 0x670 per record (PUR14: a bot's setup block names only its car id)
CopCar g_copCars[8];
int g_copCount = -1;

void LoadCopCars() {
    if (g_copCount >= 0) return;
    g_copCount = 0;
    char path[1024];
    FILE* f = fileio_resolve_game("FEData\\Data\\nfs5.car", path, sizeof path) ? fopen(path, "rb") : nullptr;
    if (!f) { Log("NET2: nfs5.car not readable"); return; }
    static uint8_t rec[0x670];
    while (fread(rec, 1, sizeof rec, f) == sizeof rec) {
        g_carFile.insert(g_carFile.end(), rec, rec + sizeof rec);
        if (*(const int16_t*)(rec + 0x1F4) != 2 || g_copCount >= 8) continue;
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

const uint8_t* CarRecById(int id) {
    for (size_t o = 0; id > 0 && o + 0x670 <= g_carFile.size(); o += 0x670)
        if (*(const uint16_t*)(g_carFile.data() + o) == (uint16_t)id) return g_carFile.data() + o;
    return nullptr;
}

const CopCar* CopById(int id) {
    for (int i = 0; i < g_copCount; ++i) if (g_copCars[i].id == id) return &g_copCars[i];
    return nullptr;
}

// the race track's cop list (+8A, 5 car ids), German / French as H_CopModel
void TrackCops(int out[5], float fieldIx) {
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
    for (int k = 0; k < 5; ++k) out[k] = PursuitFx_CopFor(out[k], fieldIx);     // PUR14: 993 Turbo against a strong field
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
// a player cop's siren: byte [2] bit 0 of its own BE car state (written before the send, runtime/pu_net.c), kept per slot
static bool g_slotSiren[8];
uint8_t NetPursuit_OwnFlags() {
    return (PursuitRules_HumanCop() && PursuitFx_PlayerSiren()) ? 1 : 0;
}
// car index -> slot through the member list (comms+260: node+8 player, player+40 slot, +4C car index)
bool NetPursuit_RemoteSiren(int carIdx) {
    const int c = *(const int*)(uintptr_t)0x00628C70;
    const uint32_t head = c ? *(const uint32_t*)(uintptr_t)(c + 0x260) : 0;
    int k = 0;
    for (uint32_t p = head ? *(const uint32_t*)(uintptr_t)head : 0; p && p != head && k < 16;
         p = *(const uint32_t*)(uintptr_t)p, ++k) {
        const uint32_t pl = *(const uint32_t*)(uintptr_t)(p + 8);
        if (pl && *(const int*)(uintptr_t)(pl + 0x4C) == carIdx) {
            const int slot = *(const int*)(uintptr_t)(pl + 0x40);
            return slot >= 0 && slot < 8 && g_slotSiren[slot];
        }
    }
    return false;
}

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

// PUR14: the strongest racer of the race's setup blocks (CARS_INFO + 0x580 n for n < racers; a police player is left out)
// picks the police car (PursuitFx_CopFor). Every PC of a network race has the same blocks, so every PC picks the same cars;
// single player calls it from the track record hook (004ED1DE), right before the cop models. As the PC's NET2 loop.
float PurFieldIndex(int racers, char* list, int listLen) {
    float best = 0.0f;
    size_t used = 0;
    if (list && listLen > 0) list[0] = 0;
    const uint8_t* table = (const uint8_t*)(uintptr_t)*(const uint32_t*)(uintptr_t)0x00628F84u;
    const int count = *(const int*)(uintptr_t)0x00628F80u;
    const char* simDir = (const char*)(uintptr_t)*(const uint32_t*)(uintptr_t)0x0065B2ACu;
    if (!table || !simDir) return 0.0f;
    for (int i = 0; i < racers && i < CARS_MAX; ++i) {
        const uint8_t* ci = (const uint8_t*)(uintptr_t)(kCarInfo + (uint32_t)i * kStride);
        if (_strnicmp((const char*)ci + kCiFile, "cop", 3) == 0 || !ci[kCiSpec]) continue;
        const int32_t* parts = (const int32_t*)(ci + 0x28);
        int nParts = 0;
        for (int k = 0; k < 20; ++k) nParts += parts[k] > 0;
        float ix;
        if (_stricmp((const char*)ci + kCiSpec, "default") == 0) {
            // a network bot's block: model + car id only (the same on every PC); its record with stock parts
            LoadCopCars();
            const uint8_t* rec = CarRecById(*(const int*)(ci + kCiCarId));
            ix = rec ? opp_similar_rec_index(table, count, simDir, rec, nullptr, 0, 1) : 0.0f;
            nParts = -1;
        } else {
            ix = opp_similar_setup_index(table, count, simDir, (const char*)ci + kCiSpec, (const char*)ci + kCiAiSpec, parts, 20);
        }
        if (ix > best) best = ix;
        if (list && (size_t)listLen > used) {
            const int w = snprintf(list + used, (size_t)listLen - used, " car %d '%.24s' %s%d parts IX %.0f;",
                                   i, nParts < 0 ? (const char*)ci + kCiFile : (const char*)ci + kCiSpec,
                                   nParts < 0 ? "stock " : "", nParts < 0 ? 0 : nParts, ix);
            if (w > 0) used = std::min((size_t)listLen - 1, used + (size_t)w);
        }
    }
    return best;
}

namespace {
// a car object's installed parts: +758h -> std::vector of part record pointers
int VectorParts(uint32_t obj, uint32_t* out, int cap) {
    const uint32_t vec = *(const uint32_t*)(uintptr_t)(obj + 0x758);
    if (!vec) return 0;
    const uint32_t b = *(const uint32_t*)(uintptr_t)vec, e = *(const uint32_t*)(uintptr_t)(vec + 4);
    if (!b || e < b || (e - b) / 4 > 64) return 0;
    int n = 0;
    for (uint32_t it = b; it != e && n < cap; it += 4) if (const uint32_t p = *(const uint32_t*)(uintptr_t)it) out[n++] = p;
    return n;
}
uint32_t Accessor(uint32_t name, uint32_t rtti) {          // 004B7AB0(name) + __RTDynamicCast to the list class
    if (!*(const uint32_t*)(uintptr_t)0x0065B3A8u) return 0;          // the accessor registry
    const uint32_t acc = GCall(0x004B7AB0u, name);
    return acc ? GCall(0x005A134Bu, acc, 0u, 0x005CD6A8u, rtti, 0u) : 0;
}
} // namespace

// PUR14 single player: at the track record call (004ED1DE) the setup blocks are not filled yet, so as the PC's
// OppSim_FieldIndex: the player's car of "zMergedList.Car" (a career car with its installed parts, else stock; a police
// car is left out) and the first `opponents` slots of "OpponentCar.Car" (+24h + 760h i: record at +4, parts at +758h).
float PurSpFieldIndex(int opponents, char* list, int listLen) {
    float best = 0.0f;
    size_t used = 0;
    if (list && listLen > 0) list[0] = 0;
    const uint8_t* table = (const uint8_t*)(uintptr_t)*(const uint32_t*)(uintptr_t)0x00628F84u;
    const int count = *(const int*)(uintptr_t)0x00628F80u;
    const char* simDir = (const char*)(uintptr_t)*(const uint32_t*)(uintptr_t)0x0065B2ACu;
    if (!table || !simDir) return 0.0f;
    auto note = [&](const char* who, uint32_t rec, int nParts, float ix) {
        if (ix > best) best = ix;
        if (list && (size_t)listLen > used) {
            const int w = snprintf(list + used, (size_t)listLen - used, " %s '%.24s' %d parts IX %.0f;", who,
                                   (const char*)(uintptr_t)(rec + 2), nParts, ix);
            if (w > 0) used = std::min((size_t)listLen - 1, used + (size_t)w);
        }
    };
    uint32_t parts[64];
    if (const uint32_t merged = Accessor(0x005D71A8u, 0x005D9468u)) {
        const uint32_t rec = GThis(*(const uint32_t*)(uintptr_t)(*(const uint32_t*)(uintptr_t)merged + 0x90), merged);
        if (rec && *(const int16_t*)(uintptr_t)(rec + 0x1F4) != 2) {
            const bool owned = (GThis(0x004F4DF0u, merged) & 0xFF) != 0;
            const uint32_t obj = owned ? GThis(*(const uint32_t*)(uintptr_t)(*(const uint32_t*)(uintptr_t)merged + 0x8C), merged) : 0;
            const int n = obj ? VectorParts(obj, parts, 64) : 0;
            note("player", rec, obj ? n : -1, opp_similar_rec_index(table, count, simDir, (const uint8_t*)(uintptr_t)rec, parts, n, !obj));
        }
    }
    if (const uint32_t opp = Accessor(0x005D9A04u, 0x005D9A18u))
        for (int i = 0; i < opponents && i < 7; ++i) {
            const uint32_t obj = opp + 0x24 + (uint32_t)i * 0x760, rec = obj + 4;
            if (!*(const char*)(uintptr_t)(rec + 2)) continue;
            const int n = VectorParts(obj, parts, 64);
            char who[16]; snprintf(who, sizeof who, "opp %d", i);
            note(who, rec, n, opp_similar_rec_index(table, count, simDir, (const uint8_t*)(uintptr_t)rec, parts, n, 0));
        }
    return best;
}

// ---- web entry points (runtime/pu_pur.c) ----

// 004B5051 (0048D6A0 at the network race build, runtime/pu_net.c after its bot-car fixes): NUMCARS still counts 8 player
// slots plus the AI opponents; right after, 004B4DA0 sets NUMCARS = NUMCARS - 8 + participants (comms+E5) and
// NUMPLAYERRACECARS = participants. The cops go at dense indices participants + opponents + k.
extern "C" int pur_net_own_flags(void) { return NetPursuit_Active() ? NetPursuit_OwnFlags() : -1; }

extern "C" void pur_net_after_build(void) {
    memset(g_slotSiren, 0, sizeof g_slotSiren);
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
    char list[256];
    const float fieldIx = PurFieldIndex(racers, list, sizeof list);
    int ids[5];
    TrackCops(ids, fieldIx);
    if (g_log) Log("PUR14 police cars:%s strongest IX %.0f -> %d %d %d %d %d", list, fieldIx, ids[0], ids[1], ids[2], ids[3], ids[4]);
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
    if (!(msg[1] & 0x80)) {                     // another player's car state: [2] bit 0 = its siren (a player cop)
        const int slot = msg[1];
        if (slot >= 8 || !NetPursuit_Active()) return;
        const bool on = (msg[2] & 1) != 0;
        if (on != g_slotSiren[slot] && g_log) Log("NET2: player in slot %d: siren %s", slot, on ? "on" : "off");
        g_slotSiren[slot] = on;
        return;
    }
    if (!NetPursuit_Client()) return;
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
