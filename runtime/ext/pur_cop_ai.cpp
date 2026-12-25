// nfs5-web PUR-W: the PC wrapper's cop_ai.cpp (_mod 6b84805), moved car tables (runtime/pu_cars.h), game calls through
// GCall/GOrig (runtime/ext/pur_compat.h), hooks entered from runtime/pu_pur.c (pur_copai_* at the end).
#include "pur_compat.h"
#include "../pu_cars.h"
#include "cop_ai.h"
#include "pursuit_rules.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace {

const uint32_t kChaseVtbl   = 0x005B26C8;   // AIState_Chase vtable, [0] = update
const uint32_t kChaseUpdate = 0x0040CF70;   // __fastcall(this = chase state S)
const uint32_t kSimTick     = 0x00606AC4;
const uint32_t kAiObjects   = CARS_AI_HIGH;   // AI object per car index (car+520)
const uint32_t kTrackData   = 0x00628BC0;   // -> [count, ., ., slices]; stride 0x50, centre +4
const uint32_t kLinearTrack = 0x00657494;   // fe.txt LINEAR_TRACK (1 = point to point)
const uint32_t kDespawnDist = 0x005B25C8;   // 216.0f, read only by 004071E0 (00407258)
const uint32_t kPerception  = 0x005CBEDC;   // float[3] per SKILL {0.05, 0.1, 1.0}, read by 00403E40
const uint32_t kPlaceCar    = 0x004079C0;   // cdecl(car, slice, dir, pos[3], matrix[9]): the game's own placement
// PUR8: real physics. Car setup 00410D60 gives every AI-controlled car the puppet
// (+E1C 00408360, +E14 00516950); the human keeps 0049FD30 / 004991E0. With
// aidrive (+DA8) the human control 004991E0 runs the racers' speed planner
// 0040B650 (call at 00499227) and steering 0040BFE0 itself.
const uint32_t kRealPhysics = 0x0049FD30;
const uint32_t kHumanCtl    = 0x004991E0;
const uint32_t kPuppet      = 0x00408360;
const uint32_t kPuppetCtl   = 0x00516950;
const uint32_t kPlannerCall = 0x00499227;
const uint32_t kPlanner     = 0x0040B650;
const uint32_t kCarTable    = CARS_L_CARS;
const uint32_t kCarCountA   = 0x005E8B58;
// The per-car callbacks are copied into the sim task list at race start
// (00411130 -> 00414C30): [list] +4 count, entries of 0x10 from +8 = {priority,
// fn, arg, -}. Switching means rewriting this car's entries.
const uint32_t kTaskList    = 0x00606AD0;
const uint32_t kResetPhysics = 0x0049E220;  // cdecl(car): gears, controls, wheels (the respawn path 0040F694 uses it)
const uint32_t kRespawnCar   = 0x0040F540;  // cdecl(car, 1, 0): the game's own respawn on the car's slice
// PUR13 spawn director: state 1 (purgatory) of the cop update 00403E40 asks the
// spawn point picker 00405440 (fastcall, ecx = cop AI object) for a .cop record
// (0x48 bytes, copied): {type 1, slice, -, -, moving}; type 1 then goes to
// 00407890(car, slice, race dir, race dir, moving) and state 2 (moving) / 3.
const uint32_t kSpawnPickCall = 0x0040405E;
const uint32_t kSpawnPick     = 0x00405440;
// ... and places the car with 00407890 (call at 00404238) after the purgatory
// state's destructor 0040DFB0 has reset the despawn anchor +ED4 to the last
// racer, which is far away from a cop spawned ahead: it would despawn at once.
const uint32_t kSpawnPlaceCall = 0x00404238;
const uint32_t kSpawnPlace     = 0x00407890;
const uint32_t kPerps         = CARS_L_RACER;   // pursuable cars (racers)
const uint32_t kPerpCount     = 0x005E8AE8;
const uint32_t kCopList       = CARS_L_COPS;
const uint32_t kCopCount      = 0x005E8ABC;
const uint32_t kPlayerPerp    = 0x0065741C;
const uint32_t kReverse       = 0x00657430;
const uint32_t kRaceType      = 0x006573EC;   // 1 = pursuit
// The racers' line: [[005E671C] + 58] = (x, z) per slice (00403450, read by the
// racers' steering 0040BFE0).
const uint32_t kRacingLine    = 0x005E671C;
// The race clock starts at sim tick 0x1C0 (00415056 sets [00606AC0] = 1, the
// HUD race time is tick - 0x1C0): before that the countdown runs.
const int kGoTick = 0x1C0;
// Race standings: [00608B38 + 16*k] = car index in position k+1 (00416AC0), k < [005E8AE8].
const uint32_t kStandings = CARS_FINISH;

int SwapTasks(int car, uint32_t fromPhys, uint32_t toPhys, uint32_t fromCtl, uint32_t toCtl) {
    const int list = *(const int*)(uintptr_t)kTaskList;
    if (!list) return 0;
    const int n = *(const int*)(uintptr_t)(list + 4);
    int swapped = 0;
    for (int i = 0; i < n && i < 512; ++i) {
        uint32_t* e = (uint32_t*)(uintptr_t)(list + 8 + i * 0x10);
        if ((int)e[2] != car) continue;
        if (e[1] == fromPhys) { e[1] = toPhys; ++swapped; }
        else if (e[1] == fromCtl) { e[1] = toCtl; ++swapped; }
    }
    return swapped;
}

// Chase state S (0x94 bytes): +04 cop car, +48 target car, +90 barrier counter.
// Car: +008 slice (s16), +330 position, +3A8 half width, +520 index,
// +EAC wanted direction, +EB0 travel direction (flips to EAC below 8.9 m/s),
// +EB8 speed set-point (signed), +EC0 along-track speed (signed), +ED0 lateral,
// +ED4 despawn anchor car, +1024 top speed, +1078/+107C lateral target / gain,
// +1084 lateral grip (m/s^2), +1098 power multiplier, +109C top speed / brake multiplier.
// Cop AI object A = [005E6774 + 4*index]: +60 formation slot.

CopAiConfig g_cfg;
bool g_installed = false;
unsigned g_faults = 0;
unsigned g_takeovers = 0;
bool g_capsDumped = false;

using ChaseFn = void(__fastcall*)(int state);


struct CopState {
    int car = 0;
    int lastTick = 0;
    int dir = 0;            // committed direction (+1 / -1 along the slices)
    int switchTick = -100000;
    int pendingDir = 0;
    int pendingSince = 0;
    unsigned switches = 0;
    bool attack = false;    // ram / side push phase
    int phaseTick = 0;
    int wreckSince = -1;    // tick the wreck flag +42C was first seen
    int slowSince = -1;     // tick the target became slow
    float baseGrip = 0.0f;  // the car's own lateral grip +1084
    bool roadblock = false; // parked across the target's lane ahead of it
    float setpoint = 0.0f;  // governor speed for the real-physics driver (m/s)
    bool real = false;
    int stuckTicks = 0;     // real physics: wanted to move but did not
    int rbSince = 0;
    unsigned recoveries = 0;
    int target = 0;         // car chased at the last update
    int role = -1;          // Role
    int blk = 0;            // BlockPhase
    int blkSince = 0;
    int passSign = 0;       // blocker passes on this side of the target (+ED0 sign)
    int openSign = 0;       // side with more road beside the target
    bool soloBlock = false;
    int soloSince = 0;
    float tlatPrev = 0.0f;  // target's lateral at the last update, for its lateral speed
    int tlatTick = -1;
    float tlatVel = 0.0f;
    unsigned attacks = 0;   // attack phases started (a lone rear cop alternates ram / PIT)
    bool pitNow = false;    // this attack is a PIT
    int pitSign = 0;        // side of the target the PIT comes from (+ED0 sign)
    bool pitHit = false;    // the assist was applied in this PIT
    int pitPushSince = -1;  // tick the PIT push began (it waits until the cop is at the rear quarter)
    int lag = 0;            // 0 no, 1 catching up (sprint), 2 driving back to meet the field (circuit)
    int wrongSince = -1;    // tick the target started driving against the race (fast)
    int rdirSeen = 0;       // race direction (slice terms) at the cop's slice at the last update
    bool shoveNow = false;  // this attack is a side shove
    int shoveSign = 0;      // side of the target the cop shoves from (+ED0 sign)
    int shovePushSince = -1;
    int shoveLast = -1;     // tick of the last assist step
    unsigned shoveAssists = 0;
    int enc = 0;            // PUR14 encounter in progress: 1 roadblock, 2 rolling block, 3 head-on
    int encPhase = 0;
    int encSince = 0;
    int encTarget = 0;
    float encMinD = 1e9f;   // closest the target came during it
    int backTarget = 0;     // lag_back: the first racer coming towards the cop (route behind it)
    float backGap = 1e9f;   //   its route distance
    float backSpeed = 0.0f; //   its speed (m/s)
    int backTick = -1000;
    float turnX = 0.0f;     // roadblock encounter: the forward it turns to
    float turnZ = 0.0f;
    int turnTick = -1000;   //   ... as of this tick
    int turnLast = 0;       // the last race tick
};
unsigned g_pits = 0;
unsigned g_shoves = 0;
CopState g_cops[CARS_MAX];
bool g_fullRate[CARS_MAX];
int g_fullOld[CARS_MAX];

// Director (PUR13): per cop, how it was spawned and whether it waits in ambush.
struct DirCop {
    int car = 0;
    int spawns = 0;         // spawned by the director in this race
    int ambush = 0;         // 0 none, 1 roadblock (across the road), 2 roadside (facing the race)
    int slice = 0;
    float lat = 0.0f;
    bool placed = false;
    int since = 0;
    int gone = -1;          // tick it was first seen waiting in purgatory
    float holdS = 0.0f;     // longest wait (0 = ambush_hold_s)
    bool announced = false; // the roadblock was reported (radio) as a racer came near
    bool grid = false;      // started behind the grid
};
int g_rbAnnounced = -100000;
DirCop g_dir[CARS_MAX];
int g_dirRace = -1;         // first tick of the race the plan belongs to
int g_dirLast = 0;
int g_dirGrid = 0, g_dirAhead = 0, g_dirRoute = 0;
int g_dirAheadSlice = -1;
unsigned g_dirLogs = 0;
// spawn points used in this race: two cops on one spot overlap, the physics blows up
// (NaN positions; the slice search 004812C0 then loops for ever, on clients too)
int g_dirUsed[16];
int g_dirUsedN = 0;
int32_t g_spawnRec[0x48 / 4];

// Target speed history for the crash test (pounce).
struct TSpeed {
    int car = 0;
    int ticks[8] = {};
    float v[8] = {};
    int n = 0, head = 0;
    int pounceUntil = -1;
};
TSpeed g_tspeed[CARS_MAX];

enum Role { kRear = 0, kSide = 1, kSide2 = 2, kBlock = 3, kBack = 4, kSolo = 5 };
const char* const kRoleName[] = { "rear", "side", "side2", "block", "back", "solo" };
enum BlockPhase { kPass = 0, kMerge = 1, kBrake = 2, kPassed = 3 };
unsigned g_roleLogs = 0;
int g_lastRoadblock = -1000000;
unsigned g_roadblocks = 0;


template <class T> T Rd(int base, int off) { return *(const T*)(uintptr_t)(base + off); }
template <class T> void Wr(int base, int off, T v) { *(T*)(uintptr_t)(base + off) = v; }


struct Slices {
    const uint8_t* base = nullptr;
    int n = 0;
    bool ring = true;
    int Wrap(int i) const {
        if (ring) return ((i % n) + n) % n;
        return i < 0 ? 0 : (i >= n ? n - 1 : i);
    }
    const float* Centre(int i) const { return (const float*)(base + Wrap(i) * 0x50 + 4); }
    const uint8_t* Rec(int i) const { return base + Wrap(i) * 0x50; }
};

bool GetSlices(Slices& s) {
    const int* td = *(const int* const*)(uintptr_t)kTrackData;
    if (!td || td[0] < 8 || td[0] > 20000 || !td[3]) return false;
    s.base = (const uint8_t*)(uintptr_t)td[3];
    s.n = td[0];
    s.ring = *(const int*)(uintptr_t)kLinearTrack == 0;
    return true;
}

// Speed trail of every chased car: |along-track speed| at each slice it drove,
// with the tick. A cop behind its target uses it as the corner cap.
struct Trail {
    std::vector<float> speed;
    std::vector<float> lat;     // its lateral position (+ED0) there
    std::vector<int> stamp;
    int car = 0;
    int lastSlice = -1;
    int lastTick = 0;
};
Trail g_trails[CARS_MAX];

void RecordTrail(const Slices& s, int T, int tick) {
    const int idx = Rd<int>(T, 0x520);
    if (idx < 0 || idx >= CARS_MAX) return;
    Trail& tr = g_trails[idx];
    if (tr.car != T || (int)tr.speed.size() != s.n || tick < tr.lastTick) {
        tr.speed.assign(s.n, 0.0f);
        tr.lat.assign(s.n, 0.0f);
        tr.stamp.assign(s.n, -1000000);
        tr.car = T;
        tr.lastSlice = -1;
    }
    const int sl = Rd<int16_t>(T, 8);
    if (sl < 0 || sl >= s.n) return;
    const float v = std::fabs(Rd<float>(T, 0xEC0));
    const float lt = Rd<float>(T, 0xED0);
    // fill the slices passed since the last update (at most 8 back)
    if (tr.lastSlice >= 0 && tick - tr.lastTick < 32) {
        int ds = sl - tr.lastSlice;
        if (s.ring) { if (ds > s.n / 2) ds -= s.n; if (ds < -s.n / 2) ds += s.n; }
        const int step = ds > 0 ? 1 : -1;
        for (int k = 1; k < (ds > 0 ? ds : -ds) && k <= 8; ++k) {
            const int j = s.Wrap(tr.lastSlice + k * step);
            tr.speed[j] = v; tr.lat[j] = lt; tr.stamp[j] = tick;
        }
    }
    tr.speed[sl] = v; tr.lat[sl] = lt; tr.stamp[sl] = tick;
    tr.lastSlice = sl;
    tr.lastTick = tick;
}

// Race direction per slice, learned from the racers: the sign of the along-track
// speed (+EC0, against the slice's own forward) of racers passing at over 15 m/s.
// Branch roads are numbered after the main road and the slice forward of some
// of them runs against the race (forest: racers at 80 km/h with a negative +EC0
// - the cops took them for wrong-way drivers and turned round). Geometry could
// not tell (autobahn's main road is cut into dozens of index chains). No data
// yet: the race direction.
std::vector<int16_t> g_flow;     // + / - votes per slice
int g_flowN = 0;

void FlowReset(int n) { g_flow.assign(n > 0 ? n : 0, 0); g_flowN = n; }

void FlowLearn(int car) {
    const int s = Rd<int16_t>(car, 8);
    if (s < 0 || s >= g_flowN) return;
    const float v = Rd<float>(car, 0xEC0);
    if (v > 15.0f && g_flow[s] < 30000) ++g_flow[s];
    else if (v < -15.0f && g_flow[s] > -30000) --g_flow[s];
}

int RaceDirAt(const Slices& sl, int s) {
    const int rd = *(const int*)(uintptr_t)0x00657430 ? -1 : 1;
    if (g_flowN != sl.n || s < 0 || s >= sl.n) return rd;
    int sum = 0;
    for (int k = -6; k <= 6; ++k) {
        const int j = sl.ring ? sl.Wrap(s + k) : s + k;
        if (j >= 0 && j < sl.n) sum += g_flow[j];
    }
    if (sum >= 3) return 1;
    if (sum <= -3) return -1;
    return rd;
}

// Unit forward (x, z) of the track at slice i (towards i + 1).
void Forward(const Slices& s, int i, float& fx, float& fz) {
    const float* a = s.Centre(i);
    const float* b = s.Centre(i + 1);
    fx = b[0] - a[0]; fz = b[2] - a[2];
    const float l = std::sqrt(fx * fx + fz * fz);
    if (l > 1e-3f) { fx /= l; fz /= l; } else { fx = 0; fz = 1; }
}

// Cop minus target along the track in the +slice direction (m).
float AlongDelta(const Slices& s, int cop, int tgt, bool* jumped = nullptr) {
    const int sc = Rd<int16_t>(cop, 8), st = Rd<int16_t>(tgt, 8);
    int ds = sc - st;
    if (s.ring) {
        if (ds > s.n / 2) ds -= s.n;
        if (ds < -s.n / 2) ds += s.n;
    }
    const float* pc = (const float*)(uintptr_t)(cop + 0x330);
    const float* pt = (const float*)(uintptr_t)(tgt + 0x330);
    if (ds >= -20 && ds <= 20) {
        float fx, fz;
        Forward(s, st, fx, fz);
        return (pc[0] - pt[0]) * fx + (pc[2] - pt[2]) * fz;
    }
    // Far apart: sum the segment lengths between the two slices. A jump in the
    // slice chain (alternative routes are numbered after the main road) makes
    // that meaningless; then use the straight-line distance, signed by the
    // target's forward direction.
    const int step = ds > 0 ? 1 : -1;
    float d = 0;
    bool jump = false;
    for (int i = st, k = 0; k < (ds > 0 ? ds : -ds); ++k, i += step) {
        const float* a = s.Centre(i);
        const float* b = s.Centre(i + step);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        const float l = std::sqrt(dx * dx + dz * dz);
        if (l > 30.0f) { jump = true; break; }
        d += l;
    }
    const float ex = pc[0] - pt[0], ez = pc[2] - pt[2];
    const float eu = std::sqrt(ex * ex + ez * ez);
    if (jump || d > 4.0f * eu + 50.0f) {
        if (jumped) *jumped = true;
        float fx, fz;
        Forward(s, st, fx, fz);
        return (ex * fx + ez * fz) >= 0 ? eu : -eu;
    }
    return step * d;
}

// Curvature (1/m) at slice i from the centres three slices either side.
float Kappa(const Slices& s, int i) {
    const float* p0 = s.Centre(i - 3);
    const float* p1 = s.Centre(i);
    const float* p2 = s.Centre(i + 3);
    const float ax = p1[0] - p0[0], az = p1[2] - p0[2];
    const float bx = p2[0] - p1[0], bz = p2[2] - p1[2];
    const float la = std::sqrt(ax * ax + az * az), lb = std::sqrt(bx * bx + bz * bz);
    if (la < 0.5f || lb < 0.5f) return 0.0f;
    float c = (ax * bx + az * bz) / (la * lb);
    c = c > 1 ? 1 : (c < -1 ? -1 : c);
    return std::acos(c) / (0.5f * (la + lb));
}

bool LineLat(const Slices& sl, int j, float& lat);

void DumpCaps(const Slices& s, float aLat) {
    char path[MAX_PATH] = {};
    snprintf(path, sizeof path, "dx11z_copcaps.csv");
    FILE* f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "slice,x,y,z,kappa,vcorner,lanes_l,lanes_r,w_l,w_r,line,lim_l,lim_r\n");
    for (int i = 0; i < s.n; ++i) {
        const float* c = s.Centre(i);
        const float k = Kappa(s, i);
        const uint8_t* rec = s.Rec(i);
        float line = 0.0f;
        char lineText[16] = "nan";
        if (LineLat(s, i, line)) _snprintf_s(lineText, sizeof lineText, _TRUNCATE, "%.2f", line);
        fprintf(f, "%d,%.2f,%.2f,%.2f,%.5f,%.1f,%d,%d,%.2f,%.2f,%s,%.2f,%.2f\n", i, c[0], c[1], c[2], k,
                k > 1e-4f ? std::sqrt(aLat / k) : 999.0f, *(const int*)(rec + 0x38),
                *(const int*)(rec + 0x3C), *(const float*)(rec + 0x48), *(const float*)(rec + 0x4C),
                lineText, *(const float*)(rec + 0x40), *(const float*)(rec + 0x44));
    }
    fclose(f);
    Log("PUR2 cop ai: corner caps of %d slices -> %s (a_lat %.1f)", s.n, path, (double)aLat);
}

// Highest speed that still makes every corner within `range` metres ahead
// (direction dir along the slices), braking at `brake`.
float CornerCap(const Slices& s, int slice, int dir, float aLat, float brake, float range,
                const Trail* tr, int tick, float slack) {
    float best = 1e9f, dist = 0;
    const int maxAge = (int)(g_cfg.trailMaxAge * 64);
    for (int k = 0; k < 400 && dist < range; ++k) {
        const int i = slice + dir * k;
        // Centre-line curvature is tighter than the line a car drives, so where
        // the target drove recently its speed (+ slack) is allowed as well.
        const float kappa = Kappa(s, i);
        float vc = kappa > 1e-4f ? std::sqrt(aLat / kappa) : 1e9f;
        const int w = s.Wrap(i);
        if (tr && !tr->speed.empty() && tick - tr->stamp[w] < maxAge) {
            const float vt = tr->speed[w] + slack;
            if (vt > vc) vc = vt;
        }
        if (vc < 1e8f) {
            const float v = std::sqrt(vc * vc + 2.0f * brake * dist);
            if (v < best) best = v;
        }
        const float* p1 = s.Centre(i);
        const float* q = s.Centre(i + dir);
        const float dx = q[0] - p1[0], dz = q[2] - p1[2];
        dist += std::sqrt(dx * dx + dz * dz);
        if (!s.ring && (i + dir < 0 || i + dir >= s.n)) break;
    }
    return best;
}

float Clamp(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

using PlaceFn = void(__cdecl*)(int car, int16_t slice, int dir, const float* pos, const float* matrix);
void GCallPlace(int car, int16_t slice, int dir, const float* pos, const float* matrix) { GCall(kPlaceCar, car, slice, dir, pos, matrix); }

// Put cop C across the target's lane `ahead` metres in front of it (direction
// tdir along the slices). False when the road ahead jumps or ends.
bool PlaceRoadblock(const Slices& sl, int C, int T, int tdir, float ahead) {
    int j = Rd<int16_t>(T, 8);
    float dist = 0;
    for (int k = 0; k < 400 && dist < ahead; ++k) {
        const int nj = j + tdir;
        if (!sl.ring && (nj < 0 || nj >= sl.n)) return false;
        const float* a = sl.Centre(j);
        const float* b = sl.Centre(nj);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        const float l = std::sqrt(dx * dx + dz * dz);
        if (l > 30.0f) return false;
        dist += l;
        j = sl.Wrap(nj);
    }
    float fx, fz;
    Forward(sl, j, fx, fz);
    const float rx = fz, rz = -fx;                 // +ED0 points this way (race_test)
    const uint8_t* rec = sl.Rec(j);
    const float left = -(*(const float*)(rec + 0x48) * (float)*(const int*)(rec + 0x38));
    const float right = *(const float*)(rec + 0x4C) * (float)*(const int*)(rec + 0x3C);
    float lat = Rd<float>(T, 0xED0);
    if (right > left) lat = Clamp(lat, left + 1.5f, right - 1.5f);
    const float* c = sl.Centre(j);
    const float pos[3] = { c[0] + rx * lat, c[1] + 0.7f, c[2] + rz * lat };
    // rows right / up / forward (+364 / +370 / +37C); keep the car's handedness
    const float* m = (const float*)(uintptr_t)(C + 0x364);
    const float det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
                      m[2] * (m[3] * m[7] - m[4] * m[6]);
    const float F[3] = { rx, 0.0f, rz }, U[3] = { 0.0f, 1.0f, 0.0f };
    float R[3] = { U[1] * F[2] - U[2] * F[1], U[2] * F[0] - U[0] * F[2], U[0] * F[1] - U[1] * F[0] };
    if (det < 0) { R[0] = -R[0]; R[1] = -R[1]; R[2] = -R[2]; }
    const float mat[9] = { R[0], R[1], R[2], U[0], U[1], U[2], F[0], F[1], F[2] };
    GCallPlace(C, (int16_t)j, tdir, pos, mat);
    if (g_cfg.log && ++g_roadblocks <= 30)
        Log("PUR3 roadblock: cop car %d placed %.0f m ahead of car %d at slice %d (lateral %.1f)",
            Rd<int>(C, 0x520), (double)dist, Rd<int>(T, 0x520), j, (double)lat);
    return true;
}

// Put cop C on slice j at lateral lat, across the road (roadblock) or facing
// the race direction rd.
void PlaceAt(const Slices& sl, int C, int j, float lat, bool across, int rd) {
    float fx, fz;
    Forward(sl, j, fx, fz);
    const float rx = fz, rz = -fx;                 // +ED0 points this way
    const float* c = sl.Centre(j);
    const float pos[3] = { c[0] + rx * lat, c[1] + 0.7f, c[2] + rz * lat };
    const float* m = (const float*)(uintptr_t)(C + 0x364);
    const float det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) +
                      m[2] * (m[3] * m[7] - m[4] * m[6]);
    const float F[3] = { across ? rx : fx * rd, 0.0f, across ? rz : fz * rd }, U[3] = { 0.0f, 1.0f, 0.0f };
    float R[3] = { U[1] * F[2] - U[2] * F[1], U[2] * F[0] - U[0] * F[2], U[0] * F[1] - U[1] * F[0] };
    if (det < 0) { R[0] = -R[0]; R[1] = -R[1]; R[2] = -R[2]; }
    const float mat[9] = { R[0], R[1], R[2], U[0], U[1], U[2], F[0], F[1], F[2] };
    GCallPlace(C, (int16_t)j, rd, pos, mat);
}

// Slice `metres` from slice s in direction dir (stops before a jump or the end
// of a point-to-point road); `walked` gets the distance actually covered.
int Walk(const Slices& sl, int s, int dir, float metres, float* walked = nullptr) {
    int j = sl.Wrap(s);
    float dist = 0;
    for (int k = 0; k < 4000 && dist < metres; ++k) {
        const int nj = j + dir;
        if (!sl.ring && (nj < 1 || nj >= sl.n - 1)) break;
        const float* a = sl.Centre(j);
        const float* b = sl.Centre(nj);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        const float l = std::sqrt(dx * dx + dz * dz);
        if (l > 30.0f) break;
        dist += l;
        j = sl.Wrap(nj);
    }
    if (walked) *walked = dist;
    return j;
}

// The race route is not always slice index order (Monte Carlo: 0..140, 557..592,
// 141..556, 593..622): the game's next-slice 004817D0 (thiscall on the track data
// [00628BC0], (slice, step, -1); the respawn loop 0040F673 uses it) follows the joins.
int RouteNext(int s, int dir) {
    void* track = *(void* const*)(uintptr_t)kTrackData;
    if (!track) return s;
    return (int)GThis(0x004817D0, GAddr(track), s, dir, -1);
}

// Slice `metres` along the race route from s (direction dir); `walked` = the distance covered.
int RouteWalk(const Slices& sl, int s, int dir, float metres, float* walked = nullptr) {
    int j = sl.Wrap(s);
    float dist = 0;
    for (int k = 0; k < 8000 && dist < metres; ++k) {
        const int nj = RouteNext(j, dir);
        if (nj == j || nj < 0 || nj >= sl.n) break;
        const float* a = sl.Centre(j);
        const float* b = sl.Centre(nj);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        dist += std::fmin(std::sqrt(dx * dx + dz * dz), 30.0f);
        j = nj;
    }
    if (walked) *walked = dist;
    return j;
}

float RouteLap(const Slices& sl, int s, int dir) {
    int j = sl.Wrap(s);
    float dist = 0;
    for (int k = 0; k < 8000; ++k) {
        const int nj = RouteNext(j, dir);
        if (nj == j || nj < 0 || nj >= sl.n) return 0.0f;
        const float* a = sl.Centre(j);
        const float* b = sl.Centre(nj);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        dist += std::fmin(std::sqrt(dx * dx + dz * dz), 30.0f);
        j = nj;
        if (j == sl.Wrap(s)) return dist;
    }
    return 0.0f;
}

// Lateral (+ED0) of the racers' line at slice j; false if there is none.
bool LineLat(const Slices& sl, int j, float& lat) {
    const int obj = *(const int*)(uintptr_t)kRacingLine;
    if (!obj) return false;
    const float* line = *(const float* const*)(uintptr_t)(obj + 0x58);
    if (!line) return false;
    const float* c = sl.Centre(j);
    float fx, fz;
    Forward(sl, j, fx, fz);
    const float x = line[2 * j], z = line[2 * j + 1];
    const float dx = x - c[0], dz = z - c[2];
    if (!(dx * dx + dz * dz < 40.0f * 40.0f)) return false;
    lat = dx * fz - dz * fx;                     // onto +ED0 = (fz, -fx)
    return true;
}

// Lateral (+ED0) where a racer last drove through slice j (the trails of the chased cars):
// the slice edges of the converted tracks are not where their road is.
bool DrivenLat(int j, float& lat) {
    int best = -1000000;
    for (int i = 0; i < CARS_MAX; ++i) {
        const Trail& tr = g_trails[i];
        if (!tr.car || j < 0 || j >= (int)tr.stamp.size() || tr.stamp[j] <= best) continue;
        if (Rd<uint32_t>(tr.car, 0x52C) & 0x20) continue;
        best = tr.stamp[j];
        lat = tr.lat[j];
    }
    return best > -1000000;
}

// Where cars drive at slice j: a racer's last pass, else the racers' line, else the centre.
float DriveLat(const Slices& sl, int j) {
    float lat = 0.0f;
    if (DrivenLat(j, lat) || LineLat(sl, j, lat)) return lat;
    return 0.0f;
}

// The slice's lanes (-(+48 * +38) .. +4C * +3C). The converted HS tracks have one lane a side around
// a slice centre that is not the road's (Empire: lanes -6..5, the racers' line at +11, the road
// about 0..20; the limits +40 / +44 say +-19.7): where the racers' line is outside the lanes, the
// same width centred on the line (lane_audit.py: racers outside the lanes on 20-55 % of slices).
void RoadEdges(const Slices& sl, int j, float& left, float& right) {
    const uint8_t* rec = sl.Rec(j);
    left = -(*(const float*)(rec + 0x48) * (float)*(const int*)(rec + 0x38));
    right = *(const float*)(rec + 0x4C) * (float)*(const int*)(rec + 0x3C);
    if (!(right > left + 2.0f)) { left = -4.0f; right = 4.0f; }
    float line;
    if (g_cfg.lineEdges && LineLat(sl, j, line) && (line < left + 1.0f || line > right - 1.0f)) {
        const float half = std::fmax(0.5f * (right - left), 4.0f);
        left = line - half;
        right = line + half;
    }
}

// Racers still racing: the leader and the rearmost along the race direction rd
// (circuit: slices unwrapped around the player's).
bool RacerSpan(const Slices& sl, int rd, int& lead, int& rear) {
    const int n = *(const int*)(uintptr_t)kPerpCount;
    const int pi = *(const int*)(uintptr_t)kPlayerPerp;
    int ref = -1;
    if (pi >= 0 && pi < n && pi < CARS_MAX) {
        const int car = *(const int*)(uintptr_t)(kPerps + 4 * pi);
        if (car) ref = Rd<int16_t>(car, 8);
    }
    float best = -1e9f, worst = 1e9f;
    lead = rear = -1;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!car || Rd<int>(car, 0xB50) != 0 || (Rd<uint32_t>(car, 0x52C) & 0x200)) continue;
        const int s = Rd<int16_t>(car, 8);
        if (s < 0 || s >= sl.n) continue;
        if (ref < 0) ref = s;
        int d = s - ref;
        if (sl.ring) { if (d > sl.n / 2) d -= sl.n; if (d < -sl.n / 2) d += sl.n; }
        const float key = (float)(d * rd);
        if (key > best) { best = key; lead = s; }
        if (key < worst) { worst = key; rear = s; }
    }
    return lead >= 0;
}

// Slices from a to b along the race direction (a circuit: the short way round).
int SlicesAhead(const Slices& sl, int rd, int a, int b) {
    int d = b - a;
    if (sl.ring) { if (d > sl.n / 2) d -= sl.n; if (d < -sl.n / 2) d += sl.n; }
    return d * rd;
}

// HPNET1: the last of the players in police cars who stand behind slice `from` (the rearmost racer's), -1 = none.
int RearPolice(const Slices& sl, int rd, int from) {
    const int n = *(const int*)(uintptr_t)kPerpCount;
    int last = -1, worst = 0;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!car || !(Rd<uint32_t>(car, 0x52C) & 0x200)) continue;
        const int s = Rd<int16_t>(car, 8);
        if (s < 0 || s >= sl.n) continue;
        const int d = SlicesAhead(sl, rd, from, s);
        if (d < worst) { worst = d; last = s; }
    }
    return last;
}

float LapLength(const Slices& sl) {
    float len = 0;
    for (int i = 0; i + 1 < sl.n; ++i) {
        const float* a = sl.Centre(i);
        const float* b = sl.Centre(i + 1);
        const float dx = b[0] - a[0], dz = b[2] - a[2];
        const float l = std::sqrt(dx * dx + dz * dz);
        if (l < 30.0f) len += l;
    }
    return len;
}

void NewRace(int tick);

int Director(int A) {
    const int C = Rd<int>(A, 4);
    const int idx = C ? Rd<int>(C, 0x520) : -1;
    if (idx < 0 || idx >= CARS_MAX) return 0;
    const int tick = *(const int*)(uintptr_t)kSimTick;
    Slices sl;
    if (!GetSlices(sl)) return 0;
    if (g_dirRace < 0 || tick < g_dirLast) NewRace(tick);
    g_dirLast = tick;
    DirCop& dc = g_dir[idx];
    if (dc.car != C) { dc = DirCop(); dc.car = C; }
    const int rd = *(const int*)(uintptr_t)kReverse ? -1 : 1;
    int lead, rear;
    if (!RacerSpan(sl, rd, lead, rear)) return 0;
    const int nCops = *(const int*)(uintptr_t)kCopCount;
    int aheadWant = g_cfg.aheadCops < nCops - 1 ? g_cfg.aheadCops : nCops - 1;
    // a circuit: circuit_grid behind the grid, the rest spread around the lap
    const bool spread = sl.ring && g_cfg.circuitSpread;
    if (spread) aheadWant = nCops - (g_cfg.circuitGrid < nCops ? g_cfg.circuitGrid : nCops);
    if (aheadWant < 0) aheadWant = 0;
    // a sprint (user 2026-12-03: three cops behind the grid, the pair ahead, then nobody for the rest of the route):
    // circuit_grid cops behind the grid as on a circuit, the roadblock pair, and the rest wait one by one along the
    // route past the pair (parked; they hunt once the leader has passed, as the pair does)
    int routeWant = 0;
    if (!sl.ring && g_cfg.circuitSpread) {
        routeWant = nCops - aheadWant - (g_cfg.circuitGrid < nCops ? g_cfg.circuitGrid : nCops);
        if (routeWant < 0) routeWant = 0;
    }
    const int gridWant = nCops - aheadWant - routeWant;
    int slice = -1;
    const char* what = "";
    float walked = 0, routeHold = 0.0f;
    if (dc.spawns == 0 && g_dirGrid < gridWant) {
        const int k = g_dirGrid++;
        slice = Walk(sl, rear, -rd, 25.0f + 10.0f * (float)k, &walked);
        // behind every player in a police car too: with two of them it stood between them (one alone is 3 slices behind the
        // last racer, there the 25 m are enough)
        const int last = RearPolice(sl, rd, rear);
        if (last >= 0) {
            const int past = Walk(sl, last, -rd, 10.0f + 10.0f * (float)k);
            if (SlicesAhead(sl, rd, slice, past) < 0) slice = past;
        }
        dc.ambush = 0;
        dc.grid = true;
        what = "behind the grid";
    } else if (dc.spawns == 0 && g_dirAhead < aheadWant && spread) {
        // evenly around the lap from the leader: k+1 of aheadWant+1 parts (5 cops, 1 on the
        // grid: 20 / 40 / 60 / 80 %); they patrol from the start (Patrol)
        const int k = g_dirAhead++;
        float lap = RouteLap(sl, lead, rd);
        if (lap < 500.0f) lap = LapLength(sl);
        slice = RouteWalk(sl, lead, rd, lap * (float)(k + 1) / (float)(aheadWant + 1), &walked);
        for (int tries = 0; tries < 12; ++tries) {             // keep 15 m from every other spawn
            bool taken = false;
            for (int u = 0; u < g_dirUsedN && !taken; ++u) {
                const float* a = sl.Centre(slice);
                const float* b = sl.Centre(g_dirUsed[u]);
                taken = (a[0] - b[0]) * (a[0] - b[0]) + (a[2] - b[2]) * (a[2] - b[2]) < 15.0f * 15.0f;
            }
            if (!taken) break;
            slice = RouteWalk(sl, slice, rd, 20.0f);
        }
        dc.ambush = 0;
        what = "around the lap (patrol)";
    } else if (dc.spawns == 0 && g_dirAhead < aheadWant) {
        const int k = g_dirAhead++;
        if (g_dirAheadSlice < 0) {
            float want;
            if (sl.ring) {
                want = LapLength(sl) * g_cfg.aheadFrac;
            } else {
                float rest = 0;
                Walk(sl, lead, rd, 1e9f, &rest);
                want = rest * g_cfg.aheadFrac;
            }
            if (want > g_cfg.aheadMaxM) want = g_cfg.aheadMaxM;
            if (want < g_cfg.aheadMinM) want = g_cfg.aheadMinM;
            g_dirAheadSlice = Walk(sl, lead, rd, want, &walked);
        }
        // spawn them a few slices apart; Govern then puts them across the road
        dc.slice = g_dirAheadSlice;
        slice = sl.Wrap(g_dirAheadSlice + rd * 3 * k);
        float left, right;
        RoadEdges(sl, dc.slice, left, right);
        const float w = right - left;
        float line;
        if (LineLat(sl, dc.slice, line) && line > left - 2.0f && line < right + 2.0f) {
            line = Clamp(line, left + 2.0f, right - 2.0f);
            // the first car on the racers' line, the second 5 m to the side with more road
            const float other = (right - line) > (line - left) ? line + 5.0f : line - 5.0f;
            dc.lat = (k & 1) ? Clamp(other, left + 2.0f, right - 2.0f) : line;
            what = "ahead (roadblock on the racers' line)";
        } else {
            dc.lat = (k & 1) ? left + 0.72f * w : left + 0.28f * w;
            what = "ahead (roadblock)";
        }
        dc.ambush = 1;
    } else if (dc.spawns == 0 && g_dirRoute < routeWant) {
        // past the roadblock pair's place: the rest of the route in routeWant + 1 parts
        const int k = g_dirRoute++;
        float rest = 0;
        Walk(sl, lead, rd, 1e9f, &rest);
        float from = g_cfg.aheadMaxM + 300.0f;
        if (from > rest * 0.6f) from = rest * 0.6f;
        const float want = from + (rest - from) * (float)(k + 1) / (float)(routeWant + 1);
        slice = Walk(sl, lead, rd, want, &walked);
        for (int tries = 0; tries < 12; ++tries) {             // keep 15 m from every other spawn
            bool taken = false;
            for (int u = 0; u < g_dirUsedN && !taken; ++u) {
                const float* a = sl.Centre(slice);
                const float* b = sl.Centre(g_dirUsed[u]);
                taken = (a[0] - b[0]) * (a[0] - b[0]) + (a[2] - b[2]) * (a[2] - b[2]) < 15.0f * 15.0f;
            }
            if (!taken) break;
            slice = Walk(sl, slice, rd, 20.0f);
        }
        dc.slice = slice;
        float left, right;
        RoadEdges(sl, dc.slice, left, right);
        float line;
        if (LineLat(sl, dc.slice, line) && line > left - 2.0f && line < right + 2.0f) {
            line = Clamp(line, left + 2.0f, right - 2.0f);
            dc.lat = Clamp((right - line) > (line - left) ? line + 5.0f : line - 5.0f, left + 2.0f, right - 2.0f);
        } else {
            dc.lat = left + 0.72f * (right - left);
        }
        dc.ambush = 2;                                          // at the roadside, off when a racer is close (AmbushHold)
        routeHold = 3600.0f;                                    // not the 150 s of an ambush: the field may be minutes away
        what = "along the route (waiting)";
    } else {
        if (dc.gone < 0) dc.gone = tick;
        if (tick - dc.gone < (int)(g_cfg.respawnDelayS * 64)) return 0;
        // back in purgatory (no despawn in a pursuit race, so rare): behind the
        // last racer, out of sight; it then catches up like any lagging cop
        slice = Walk(sl, rear, -rd, g_cfg.respawnBehindM, &walked);
        dc.ambush = 0;
        what = "behind the last racer";
    }
    if (g_dirUsedN < 16) g_dirUsed[g_dirUsedN++] = slice;
    memset(g_spawnRec, 0, sizeof g_spawnRec);
    g_spawnRec[0] = 1;
    g_spawnRec[1] = slice;
    g_spawnRec[4] = dc.ambush ? 0 : 1;                          // parked (state 3) / patrol (state 2, right lane)
    dc.spawns++;
    dc.holdS = routeHold;
    dc.placed = false;
    dc.since = tick;
    dc.gone = -1;
    Wr<int>(C, 0xED4, C);                                       // despawn anchor: itself until it chases
    if (g_cfg.log && ++g_dirLogs <= 60)
        Log("PUR13 spawn: cop car %d %s at slice %d (lead %d, rear %d, %.0f m), spawn %d, tick %d", idx, what,
            slice, lead, rear, (double)walked, dc.spawns, tick);
    return (int)(uintptr_t)g_spawnRec;
}

bool DirectorOn() { return g_cfg.director && *(const int*)(uintptr_t)kRaceType == 1; }

using PickFn = int(__fastcall*)(int A);
using SpawnPlaceFn = void(__cdecl*)(int car, int slice, int dir, int dir2, int moving);

void __cdecl H_SpawnPlace(int car, int slice, int dir, int dir2, int moving) {
    GOrig(kSpawnPlace, car, slice, dir, dir2, moving);
    __try {
        const int idx = Rd<int>(car, 0x520);
        if (idx >= 0 && idx < CARS_MAX && g_dir[idx].car == car && g_dir[idx].since == *(const int*)(uintptr_t)kSimTick)
            Wr<int>(car, 0xED4, car);                           // spawned by the director just now
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

int __fastcall H_SpawnPick(int A) {
    if (NetPursuit_Client()) return 0;               // NET2: the host places the cops
    if (!g_cfg.director || *(const int*)(uintptr_t)kRaceType != 1) return (int)GOrigThis(kSpawnPick, (uint32_t)A);
    __try { return Director(A); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR13 spawn: fault");
        return 0;
    }
}

// An ambush cop waits (across the road or at the roadside) until a racer is
// close behind it or has passed. True while it holds.
bool AmbushHold(const Slices& sl, int C, int idx, int tick) {
    DirCop& dc = g_dir[idx];
    if (dc.car != C || !dc.ambush) return false;
    const int rd = RaceDirAt(sl, dc.slice);
    if (!dc.placed) {
        PlaceAt(sl, C, dc.slice, dc.lat, dc.ambush == 1, rd);
        dc.placed = true;
        dc.since = tick;
        dc.announced = false;
        if (g_cfg.log && g_dirLogs <= 80)
            Log("PUR13 ambush: cop car %d %s at slice %d lateral %.1f, tick %d", idx,
                dc.ambush == 1 ? "across the road" : "waiting", dc.slice, (double)dc.lat, tick);
    }
    const float releaseM = dc.ambush == 1 ? g_cfg.roadblockReleaseM : g_cfg.ambushReleaseM;
    bool release = tick - dc.since > (int)((dc.holdS > 0.0f ? dc.holdS : g_cfg.ambushHoldS) * 64);
    const int n = *(const int*)(uintptr_t)kPerpCount;
    float nearest = 1e9f;
    const float* pc = (const float*)(uintptr_t)(C + 0x330);
    for (int i = 0; i < n && i < CARS_MAX && !release; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        const float* pr = (const float*)(uintptr_t)(R + 0x330);
        const float e = std::sqrt((pr[0] - pc[0]) * (pr[0] - pc[0]) + (pr[2] - pc[2]) * (pr[2] - pc[2]));
        if (e < nearest) nearest = e;
        if (e < releaseM) release = true;                   // close (straight line: branches too)
        else if (AlongDelta(sl, C, R) * (float)rd < -8.0f && e < 60.0f) release = true;   // it passed
    }
    // the radio reports a roadblock when the first racer comes within 500 m of it
    if (dc.ambush == 1 && !dc.announced && nearest < 500.0f) {
        dc.announced = true;
        if (tick - g_rbAnnounced > 10 * 64) { g_rbAnnounced = tick; ++g_roadblocks; }
    }
    if (release) {
        if (g_cfg.log && g_dirLogs <= 80)
            Log("PUR13 ambush: cop car %d drives off (racer %.0f m, %.1f s), tick %d", idx, (double)nearest,
                (tick - dc.since) / 64.0, tick);
        dc.ambush = 0;
        return false;
    }
    Wr<int>(C, 0xED4, C);
    const int eb = Rd<int>(C, 0xEB0);
    Wr<int>(C, 0xEAC, eb);
    Wr<float>(C, 0xEB8, 0.0f);
    Wr<float>(C, 0x1098, 1.0f);
    Wr<float>(C, 0x109C, 1.0f);
    Wr<float>(C, 0x1078, Rd<float>(C, 0xED0));
    Wr<float>(C, 0x107C, 0.0f);
    return true;
}

// A target that lost crash_drop of its speed within a second has crashed:
// every cop drives at it for pounce_s. True while that lasts.
bool Pounce(int T, int tick) {
    const int ti = Rd<int>(T, 0x520);
    if (ti < 0 || ti >= CARS_MAX) return false;
    TSpeed& h = g_tspeed[ti];
    if (h.car != T) { h = TSpeed(); h.car = T; }
    const float* vv = (const float*)(uintptr_t)(T + 0x33C);
    const float v = std::sqrt(vv[0] * vv[0] + vv[2] * vv[2]);
    const int last = h.n ? h.ticks[(h.head + 7) & 7] : -1000;
    if (tick < last) { h = TSpeed(); h.car = T; }
    if (tick - last >= 6) {
        float vmax = 0;
        for (int k = 0; k < h.n; ++k)
            if (tick - h.ticks[k] <= 64 && h.v[k] > vmax) vmax = h.v[k];
        if (vmax > 12.0f && v < (1.0f - g_cfg.crashDrop) * vmax && tick >= h.pounceUntil) {
            h.pounceUntil = tick + (int)(g_cfg.pounceS * 64);
            if (g_cfg.log && ++g_shoves <= 200)
                Log("PUR13 crash: car %d %.0f -> %.0f km/h within 1 s, cops pounce, tick %d", ti,
                    (double)(vmax * 3.6f), (double)(v * 3.6f), tick);
        }
        h.ticks[h.head] = tick;
        h.v[h.head] = v;
        h.head = (h.head + 1) & 7;
        if (h.n < 8) ++h.n;
    }
    return tick < h.pounceUntil;
}

// Role of cop idx among the cops chasing T (updated within the last 0.5 s),
// ranked by how far ahead of T they are. A blocker / side cop keeps its role
// unless another cop is clearly further ahead.
int RoleOf(const Slices& sl, int idx, int T, int tdir, int tick, int& n) {
    struct M { int i; float key; } m[CARS_MAX];
    n = 0;
    for (int i = 0; i < CARS_MAX; ++i) {
        const CopState& o = g_cops[i];
        if (!o.car || o.target != T || tick - o.lastTick > 32 || o.roadblock) continue;
        float key = AlongDelta(sl, o.car, T) * (float)tdir;
        if (o.role == kBlock) key += 15.0f;
        else if (o.role == kSide || o.role == kSide2) key += 5.0f;
        m[n++] = { i, key };
    }
    for (int a = 1; a < n; ++a)
        for (int b = a; b > 0 && m[b].key > m[b - 1].key; --b) { const M x = m[b]; m[b] = m[b - 1]; m[b - 1] = x; }
    int r = 0;
    while (r < n && m[r].i != idx) ++r;
    if (n <= 1) return kSolo;
    if (r == 0) return kBlock;
    if (r == 1) return kSide;
    if (r == n - 1) return kRear;
    return r == 2 ? kSide2 : kBack;
}

// Speed of the fastest racer still racing (m/s); a catching-up cop stays within lag_dv of it.
float FastestRacer() {
    const int n = *(const int*)(uintptr_t)kPerpCount;
    float best = 0.0f;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        const float* v = (const float*)(uintptr_t)(R + 0x33C);
        const float s = std::sqrt(v[0] * v[0] + v[2] * v[2]);
        if (s > best) best = s;
    }
    return best;
}

void Patrol(const Slices& sl, int C, int idx, int tick, bool quiet = false);
float RouteBehind(const Slices& sl, int copSlice, int rd, int tSlice, float maxM);

// lag_back: the first racer coming towards a cop that drives back against the race (the
// nearest one behind it along the route), every 8 ticks.
void BackTarget(const Slices& sl, CopState& cs, int C, int rd, int tick) {
    if (tick - cs.backTick < 8 && tick >= cs.backTick) return;
    cs.backTick = tick;
    cs.backTarget = 0;
    cs.backGap = 1e9f;
    const int n = *(const int*)(uintptr_t)kPerpCount;
    const int s = Rd<int16_t>(C, 8);
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        const float d = RouteBehind(sl, s, rd, Rd<int16_t>(R, 8), cs.backGap < 1e8f ? cs.backGap : 20000.0f);
        if (d >= 0.0f && d < cs.backGap) { cs.backGap = d; cs.backTarget = R; cs.backSpeed = std::fabs(Rd<float>(R, 0xEC0)); }
    }
}

// Highest speed from which a cop driving at a racer (closing at vr) still stops `free` metres
// before the meeting point: v^2 / 2b + vr v / b <= free.
float BrakeTo(float free, float vr) {
    if (free <= 0.0f) return 0.0f;
    const float b = g_cfg.brakeDecel;
    return -vr + std::sqrt(vr * vr + 2.0f * b * free);
}

// Lagging cop (PUR9 design). True while it drives its own way.
bool LagDrive(const Slices& sl, CopState& cs, int C, int idx, int tick, float topSpeed, float aLat) {
    const int rd = RaceDirAt(sl, Rd<int16_t>(C, 8));
    const int n = *(const int*)(uintptr_t)kPerpCount;
    float nearest = 1e9f;                       // straight-line distance of the nearest racer
    bool allBehind = true;                      // every racer clearly behind the cop on the same road
    bool coming = false;                        // a racer within ambush_turn_m behind the cop (heading for it)
    const float* pc = (const float*)(uintptr_t)(C + 0x330);
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        const float* pr = (const float*)(uintptr_t)(R + 0x330);
        const float e = std::sqrt((pr[0] - pc[0]) * (pr[0] - pc[0]) + (pr[2] - pc[2]) * (pr[2] - pc[2]));
        if (e < nearest) nearest = e;
        bool jumped = false;
        const float a = AlongDelta(sl, R, C, &jumped) * (float)rd;   // + = the racer is ahead of the cop
        if (jumped || a > -50.0f) allBehind = false;
        if (!jumped && a < 0.0f && e < g_cfg.ambushTurnM) coming = true;
    }
    if (nearest > 1e8f) { cs.lag = 0; return false; }
    const float limit = cs.lag ? g_cfg.lagExitM : g_cfg.lagM;
    int want = 0;
    if (nearest > limit) {
        // circuit with patrols: no U-turn against the race, the field comes round to it
        if (sl.ring) want = (g_cfg.lagBack || !(g_cfg.circuitSpread && g_cfg.patrolKmh > 0.0f)) ? 2 : 4;
        else want = allBehind ? 3 : 1;          // 3: ahead of every racer on a sprint -> wait
    }
    if (cs.lag == 2 && coming && !g_cfg.lagBack) want = 3;   // driving back, met the field (lag_back: the encounter)
    if (want != cs.lag && g_cfg.log && g_dirLogs <= 120) {
        ++g_dirLogs;
        static const char* const kLag[] = { "chases normally", "lags: full power after the leader",
                                            "lags: turns back to meet the field", "waits for the field",
                                            "lags: patrols on, the field comes round" };
        Log("PUR13 cop car %d %s (nearest racer %.0f m), tick %d", idx, kLag[want], (double)nearest, tick);
    }
    if (want == 3) {
        // wait on the racers' line here until a racer is close (AmbushHold)
        DirCop& dc = g_dir[idx];
        int j = Rd<int16_t>(C, 8);
        float left, right, line;
        RoadEdges(sl, j, left, right);
        dc.car = C;
        dc.slice = j;
        dc.lat = (LineLat(sl, j, line) && line > left - 2.0f && line < right + 2.0f) ? Clamp(line, left + 1.5f, right - 1.5f)
                                                                                 : Clamp(Rd<float>(C, 0xED0), left + 1.5f, right - 1.5f);
        dc.ambush = 2;
        dc.placed = false;
        dc.holdS = 25.0f;
        cs.lag = 0;
        return true;
    }
    cs.lag = want;
    if (!want) return false;
    if (want == 4) { Patrol(sl, C, idx, tick, true); return true; }
    const int dir = want == 1 ? rd : -rd;
    Wr<int>(C, 0xEAC, dir);
    const int eb0 = Rd<int>(C, 0xEB0);
    const float grip = g_cfg.farGrip > g_cfg.chaseGrip ? g_cfg.farGrip : g_cfg.chaseGrip;
    if (cs.baseGrip > 0.0f) Wr<float>(C, 0x1084, cs.baseGrip * grip);
    float vmax = topSpeed * (want == 1 || g_cfg.lagBack ? g_cfg.lagSpeed : 0.9f);
    if (want == 1) { const float lim = FastestRacer() + g_cfg.lagDv; if (lim < vmax) vmax = lim; }
    if (want == 2 && g_cfg.lagBack) {           // flat out at the field, stopping rb_setup_m before the first car
        BackTarget(sl, cs, C, rd, tick);
        if (cs.backTarget) {
            const float vb = BrakeTo(cs.backGap - g_cfg.rbSetupM, cs.backSpeed);
            if (vb < vmax) vmax = vb < 1.0f ? 1.0f : vb;
        }
    }
    const float cap = CornerCap(sl, Rd<int16_t>(C, 8), dir, aLat * grip, g_cfg.brakeDecel, g_cfg.lookaheadM, nullptr, tick, 0.0f);
    const float v = eb0 != dir ? 1.0f : (cap < vmax ? cap : vmax);
    Wr<float>(C, 0xEB8, (float)eb0 * (v < 0.5f ? 0.5f : v));
    cs.setpoint = v;
    Wr<float>(C, 0x1098, g_cfg.boostPower);
    Wr<float>(C, 0x109C, Clamp(vmax / topSpeed + 0.05f, 1.0f, g_cfg.lagSpeed));
    // lane: the racers' line when catching up; driving back, the other side of the road
    const int ahead = sl.Wrap(Rd<int16_t>(C, 8) + dir * 4);
    float left, right, line;
    RoadEdges(sl, ahead, left, right);
    float lat = 0.5f * (left + right);
    if (LineLat(sl, ahead, line)) {
        if (want == 1) lat = line;
        else lat = (line > 0.5f * (left + right)) ? left + 2.5f : right - 2.5f;
    }
    Wr<float>(C, 0x1078, Clamp(lat, left + 1.0f, right - 1.0f));
    Wr<float>(C, 0x107C, 15.0f);
    return true;
}

// --- PUR14 encounters -------------------------------------------------------
// Distance along the race route from the target's slice up to the cop's (the target behind
// the cop), or -1 when it is not behind within maxM.
// (walked forward from the target: backwards the next-slice crossed the joins by index)
float RouteBehind(const Slices& sl, int copSlice, int rd, int tSlice, float maxM) {
    int j = sl.Wrap(tSlice);
    float dist = 0;
    for (int k = 0; k < 2000 && dist <= maxM; ++k) {
        if (j == copSlice) return dist;
        const int nj = RouteNext(j, rd);
        if (nj == j || nj < 0 || nj >= sl.n) return -1.0f;
        const float* a = sl.Centre(j);
        const float* b = sl.Centre(nj);
        dist += std::fmin(std::sqrt((b[0] - a[0]) * (b[0] - a[0]) + (b[2] - a[2]) * (b[2] - a[2])), 30.0f);
        j = nj;
    }
    return -1.0f;
}

// Turn the standing cop on the spot towards the forward (fx, fz) by at most maxRad, about its own up, so that it keeps the
// road's slope. Not the game's placement (as before): that puts the car level and resets the suspension, so the wheels jumped
// 0.7 m and the body shook for as long as it stood across the road. False once it faces that way (within about 2 degrees).
bool TurnTowards(int C, float fx, float fz, float maxRad) {
    float* m = (float*)(uintptr_t)(C + 0x364);                   // rows right / up / forward
    float d = std::atan2(fz, fx) - std::atan2(m[8], m[6]);
    while (d > 3.14159265f) d -= 6.2831853f;
    while (d < -3.14159265f) d += 6.2831853f;
    if (std::fabs(d) < 0.035f) return false;
    const float a = -Clamp(d, -maxRad, maxRad);                  // atan2(z, x) grows against the turn about +y
    const float c = std::cos(a), sn = std::sin(a);
    const float u[3] = { m[3], m[4], m[5] };
    for (int row = 0; row < 9; row += 6) {                       // right and forward about up (Rodrigues)
        float* r = m + row;
        const float k = (u[0] * r[0] + u[1] * r[1] + u[2] * r[2]) * (1.0f - c);
        const float x[3] = { u[1] * r[2] - u[2] * r[1], u[2] * r[0] - u[0] * r[2], u[0] * r[1] - u[1] * r[0] };
        float o[3];
        for (int i = 0; i < 3; ++i) o[i] = r[i] * c + x[i] * sn + u[i] * k;
        memcpy(r, o, sizeof o);
    }
    memcpy((void*)(uintptr_t)(C + 0x490), m, 9 * sizeof(float)); // the second copy the placement writes too
    return true;
}

// Drive along the slices in direction dir at v (corner cap), at lateral lat (+ED0).
void DriveAt(const Slices& sl, int C, int dir, float v, float lat, float look, float power, float aLat, int tick) {
    Wr<int>(C, 0xEAC, dir);
    const int eb0 = Rd<int>(C, 0xEB0);
    const float cap = CornerCap(sl, Rd<int16_t>(C, 8), dir, aLat, g_cfg.brakeDecel, g_cfg.lookaheadM, nullptr, tick, 0.0f);
    float vv = eb0 != dir ? 1.0f : (cap < v ? cap : v);
    Wr<float>(C, 0xEB8, (float)eb0 * (vv < 0.5f ? 0.5f : vv));
    Wr<float>(C, 0x1098, power);
    Wr<float>(C, 0x109C, 1.0f);
    float left, right;
    RoadEdges(sl, Rd<int16_t>(C, 8), left, right);
    Wr<float>(C, 0x1078, Clamp(lat, left + 1.0f, right - 1.0f));
    Wr<float>(C, 0x107C, look);
    Wr<int>(C, 0xED4, C);
}

const char* const kEncName[] = { "-", "roadblock", "rolling block", "head-on" };
unsigned g_encLogs = 0;
int g_crashUntil[CARS_MAX];        // tick an AI racer's encounter crash ends (+42C cleared then)
int g_crashCar[CARS_MAX];
unsigned g_aiCrashes = 0;

// A cop ahead of its target on a circuit prepares a meeting (user 2026-10-16). True while it
// drives the cop; then the normal chase takes over.
bool Encounter(const Slices& sl, CopState& cs, int C, int idx, int T, int tick, float aLat) {
    if (!g_cfg.encounter || !sl.ring) { cs.enc = 0; return false; }
    const bool back = g_cfg.lagBack && cs.lag == 2;     // it drives back at the field (LagDrive)
    if (!cs.enc && back && cs.backTarget) T = cs.backTarget;
    if (cs.enc) {                                        // keep the target it set up for
        bool known = false;
        const int np = *(const int*)(uintptr_t)kPerpCount;
        for (int i = 0; i < np && i < CARS_MAX && !known; ++i) known = *(const int*)(uintptr_t)(kPerps + 4 * i) == cs.encTarget;
        if (known && Rd<int>(cs.encTarget, 0xB50) == 0) T = cs.encTarget;
        else cs.enc = 0;
    }
    const int tIdx = Rd<int>(T, 0x520);
    PursuitState ps;
    const float pS = PursuitRules_Get(tIdx, &ps) ? ps.pursuitS : 0.0f;
    const int s = Rd<int16_t>(C, 8), ts = Rd<int16_t>(T, 8);
    const int rd = RaceDirAt(sl, s);
    const float d = RouteBehind(sl, s, rd, ts, g_cfg.encounterM * 1.2f);
    const float* pc = (const float*)(uintptr_t)(C + 0x330);
    const float* pt = (const float*)(uintptr_t)(T + 0x330);
    const float e = std::sqrt((pt[0] - pc[0]) * (pt[0] - pc[0]) + (pt[2] - pc[2]) * (pt[2] - pc[2]));
    const float vt = std::fabs(Rd<float>(T, 0xEC0));
    if (!cs.enc) {
        if (ps.arrested || d < 60.0f || d > g_cfg.encounterM || vt < 8.0f) return false;
        int mode = g_cfg.encounter;
        if (mode == 4) mode = pS >= g_cfg.headOnAfterS ? 3 : ((idx & 1) ? 1 : 2);
        if (mode == 5) mode = pS >= g_cfg.headOnAfterS ? 3 : 1;
        if (mode < 1 || mode > 3) return false;
        if (mode != 2 && d < g_cfg.encounterMinM) return false;   // too late to set it up
        cs.enc = mode;
        cs.encPhase = 0;
        cs.encSince = tick;
        cs.encTarget = T;
        cs.encMinD = 1e9f;
        if (g_cfg.log && ++g_encLogs <= 300)
            Log("PUR14 encounter: cop car %d %s for car %d (%.0f m behind, %.0f km/h, pursuit %.0f s)%s, tick %d", idx,
                kEncName[mode], tIdx, (double)d, (double)(vt * 3.6f), (double)pS, back ? ", came back at it" : "", tick);
    }
    if (e < cs.encMinD) cs.encMinD = e;
    const char* why = nullptr;
    if (ps.arrested) why = "arrested";
    else if (e < 4.5f) why = "contact";
    else if (d < 0.0f) why = e < 40.0f ? "passed" : "lost";
    else if (vt < 3.0f && e < 40.0f) why = "target stopped";
    else if (tick - cs.encSince > (int)((cs.enc == 1 ? g_cfg.rbHoldS + 20.0f : 30.0f) * 64)) why = "timeout";
    // an AI racer that runs into the encounter car fast is wrecked for a moment (a real-physics car would be)
    if (why && why[0] == 'c' && g_cfg.aiCrashKmh > 0.0f && vt * 3.6f > g_cfg.aiCrashKmh &&
        !(Rd<uint32_t>(T, 0x52C) & 4) && Rd<int>(T, 0xDAC) == 0 && tIdx >= 0 && tIdx < CARS_MAX) {
        Wr<int>(T, 0x42C, 1);
        g_crashCar[tIdx] = T;
        g_crashUntil[tIdx] = tick + (int)(g_cfg.aiCrashS * 64);
        if (g_cfg.log && ++g_aiCrashes <= 200)
            Log("PUR14 ai crash: car %d hits cop car %d at %.0f km/h, wrecked %.1f s, tick %d", tIdx, idx,
                (double)(vt * 3.6f), (double)g_cfg.aiCrashS, tick);
    }
    if (why) {
        if (g_cfg.log && ++g_encLogs <= 300)
            Log("PUR14 encounter end: cop car %d %s -> %s (closest %.1f m, target %.0f km/h), tick %d", idx,
                kEncName[cs.enc], why, (double)cs.encMinD, (double)(vt * 3.6f), tick);
        cs.enc = 0;
        return false;
    }
    const float tlat = Rd<float>(T, 0xED0);
    switch (cs.enc) {
    case 1: {                                            // roadblock
        if (cs.encPhase == 0) {
            if (back && d > g_cfg.rbSetupM + 10.0f) {    // still coming at it: brake to stop rb_setup_m before it
                const float vb = BrakeTo(d - g_cfg.rbSetupM, vt);
                DriveAt(sl, C, -rd, vb < 1.0f ? 1.0f : vb, tlat, 15.0f, g_cfg.boostPower, aLat, tick);
                return true;
            }
            if (!back && d > g_cfg.rbSetupM) {
                DriveAt(sl, C, rd, g_cfg.rbApproachKmh / 3.6f, tlat, 15.0f, 1.0f, aLat, tick);
                return true;
            }
            cs.encPhase = 1;
            cs.encSince = tick;
        }
        // stop, then swing across the target's lane (the way that is the shorter turn)
        Wr<int>(C, 0xEAC, Rd<int>(C, 0xEB0));
        Wr<float>(C, 0xEB8, 0.0f);
        Wr<float>(C, 0x1098, 1.0f);
        Wr<float>(C, 0x109C, 1.0f);
        Wr<float>(C, 0x1078, Rd<float>(C, 0xED0));
        Wr<float>(C, 0x107C, 0.0f);
        Wr<int>(C, 0xED4, C);
        const float* v = (const float*)(uintptr_t)(C + 0x33C);
        if (std::sqrt(v[0] * v[0] + v[2] * v[2]) < 4.0f) {
            float fx, fz;
            Forward(sl, s, fx, fz);
            const float* m = (const float*)(uintptr_t)(C + 0x364);
            const float ax = (m[6] * fz - m[8] * fx) >= 0.0f ? fz : -fz;   // across, the nearer way round
            const float az = (m[6] * fz - m[8] * fx) >= 0.0f ? -fx : fx;
            cs.turnX = ax; cs.turnZ = az;                          // the race tick turns it (smoothly)
            cs.turnTick = tick;
        }
        return true;
    }
    case 2: {                                            // rolling block
        const float back = Rd<float>(C, 0x3B0) + Rd<float>(T, 0x3B0);   // half lengths
        if (cs.encPhase == 0 && d <= g_cfg.rollGoM) cs.encPhase = 1;
        if (cs.encPhase == 1 && d <= g_cfg.rollBrakeM + back) { cs.encPhase = 2; cs.encSince = tick; }
        if (cs.encPhase == 2 && tick - cs.encSince > (int)(g_cfg.rollBrakeS * 64)) {
            if (g_cfg.log && ++g_encLogs <= 300)
                Log("PUR14 encounter end: cop car %d rolling block -> brake check done (closest %.1f m, target %.0f km/h), tick %d",
                    idx, (double)cs.encMinD, (double)(vt * 3.6f), tick);
            cs.enc = 0;
            return false;
        }
        float v = g_cfg.rollKmh / 3.6f;
        float power = 1.0f;
        if (cs.encPhase == 1) { v = vt - 1.5f; if (v < g_cfg.rollKmh / 3.6f) v = g_cfg.rollKmh / 3.6f; power = g_cfg.boostPower; }
        if (cs.encPhase == 2) { v = vt * g_cfg.rollBrake; power = 1.0f; }
        DriveAt(sl, C, rd, v, tlat, 30.0f, power, aLat, tick);
        return true;
    }
    case 3:                                              // head-on: round and at it, in its lane
        DriveAt(sl, C, -rd, g_cfg.headOnKmh / 3.6f, tlat, 30.0f, g_cfg.chasePower, aLat, tick);
        return true;
    default:
        cs.enc = 0;
        return false;
    }
}

// PUR14: a held racer (pulled over, the meter filling) within attend_m of cop C, or 0
int AttendTarget(int C) {
    if (g_cfg.attendM <= 0.0f) return 0;
    const float* pc = (const float*)(uintptr_t)(C + 0x330);
    const int n = *(const int*)(uintptr_t)kPerpCount;
    int best = 0;
    float bd = g_cfg.attendM;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        PursuitState ps;
        if (!PursuitRules_Get(Rd<int>(R, 0x520), &ps) || ps.arrested || !ps.pullingOver) continue;
        const float* pr = (const float*)(uintptr_t)(R + 0x330);
        const float e = std::sqrt((pr[0] - pc[0]) * (pr[0] - pc[0]) + (pr[2] - pc[2]) * (pr[2] - pc[2]));
        if (e < bd) { bd = e; best = R; }
    }
    return best;
}

void Govern(int S) {
    const int C = Rd<int>(S, 0x04);
    int T = Rd<int>(S, 0x48);
    if (!C || !T || C == T) return;
    if (const int held = AttendTarget(C)) T = held;     // stay with a racer being pulled over
    const int idx = Rd<int>(C, 0x520);
    if (idx < 0 || idx >= CARS_MAX) return;
    const int A = *(const int*)(uintptr_t)(kAiObjects + 4 * idx);
    const int slot = A ? Rd<int>(A, 0x60) : 0;
    const int tick = *(const int*)(uintptr_t)kSimTick;
    Slices sl;
    if (!GetSlices(sl)) return;

    CopState& cs = g_cops[idx];
    if (cs.car != C || tick < cs.lastTick || tick > cs.lastTick + 640) {
        const float keepGrip = cs.car == C ? cs.baseGrip : 0.0f;   // +1084 may still be boosted
        cs = CopState();
        cs.car = C;
        cs.baseGrip = keepGrip;
        cs.dir = Rd<int>(C, 0xEB0) >= 0 ? 1 : -1;
        if (g_cfg.log && ++g_takeovers <= 40)
            Log("PUR2 cop ai: car %d slot %d chases car %d (tick %d)", idx, slot, Rd<int>(T, 0x520), tick);
    }
    cs.lastTick = tick;
    cs.target = T;

    if (g_cfg.stunS >= 0 && Rd<int>(C, 0x42C) != 0) {
        if (cs.wreckSince < 0) cs.wreckSince = tick;
        if (tick - cs.wreckSince >= (int)(g_cfg.stunS * 64)) {
            Wr<int>(C, 0x42C, 0);
            Wr<int16_t>(C, 0x418, 0);
            cs.wreckSince = -1;
            if (g_cfg.log && ++cs.recoveries <= 3)
                Log("PUR2 cop ai: car %d recovers from a wreck (tick %d)", idx, tick);
        }
    } else {
        cs.wreckSince = -1;
    }

    RecordTrail(sl, T, tick);
    if (g_cfg.noRecover) Wr<int>(S, 0x90, 0);
    if (AmbushHold(sl, C, idx, tick)) { cs.setpoint = 0.0f; return; }
    if (DirectorOn()) Wr<int>(C, 0xED4, C);          // pursuit race: cops never despawn, laggers catch up
    else if (g_cfg.anchorTarget) Wr<int>(C, 0xED4, T);
    const bool pounce = Pounce(T, tick);

    const float vt = Rd<float>(T, 0xEC0);
    const float along = AlongDelta(sl, C, T);

    // Direction: follow the target's travel direction; drive at a slow target.
    // A change has to be wanted for confirmS and needs holdoffS since the last.
    // A slow target close behind the cop: stop and block instead of turning.
    const bool slowTarget = std::fabs(vt) < g_cfg.followMinSpeed;
    if (!slowTarget) cs.slowSince = -1;
    else if (cs.slowSince < 0) cs.slowSince = tick;
    const bool waitAhead = slowTarget && along * cs.dir > 0 && std::fabs(along) < g_cfg.aheadWaitM &&
                           tick - cs.slowSince < (int)(g_cfg.aheadWaitS * 64);
    // PUR13 (user: cops turned round at a fork and fell behind): follow the race
    // direction; turn only for a target that drives against the race faster than
    // 8 m/s for 3 s (a bot rolling back after a crash is not that), and never
    // for a slow target close by - stand next to it instead.
    const int rdir = RaceDirAt(sl, Rd<int16_t>(C, 8));
    // onto a road numbered the other way: the same heading is the other slice direction now
    if (cs.rdirSeen != 0 && rdir != cs.rdirSeen) { cs.dir = -cs.dir; cs.pendingDir = 0; }
    cs.rdirSeen = rdir;
    if (!slowTarget && vt * (float)RaceDirAt(sl, Rd<int16_t>(T, 8)) < -8.0f) { if (cs.wrongSince < 0) cs.wrongSince = tick; }
    else cs.wrongSince = -1;
    const bool wrongWay = cs.wrongSince >= 0 && tick - cs.wrongSince > 3 * 64;
    // PUR14: a target the rules hold (pulled over) - close in from either side
    const bool converge = slowTarget && g_cfg.convergeM > 0.0f && std::fabs(along) < g_cfg.convergeM &&
                          std::fabs(along) > g_cfg.stopGap + 4.0f && PursuitRules_Held(Rd<int>(T, 0x520));
    int want;
    if (!slowTarget) want = wrongWay ? -rdir : rdir;
    else if (converge) want = along > 0 ? -1 : 1;
    else if (std::fabs(along) < 25.0f) want = cs.dir;
    else {
        // a cop already past a stopped target waits ahead of it (it will come; turning
        // round costs the puppet seconds) - unless it has stood for 4 s within 120 m
        const bool pastIt = along * (float)cs.dir > 0.0f;
        const bool longStop = tick - cs.slowSince > 4 * 64 && std::fabs(along) < 120.0f;
        want = (pastIt && !longStop) ? cs.dir : (along > 0 ? -1 : 1);
    }
    (void)waitAhead;
    if (want != cs.dir) {
        if (cs.pendingDir != want) { cs.pendingDir = want; cs.pendingSince = tick; }
        if (tick - cs.pendingSince >= (int)(g_cfg.confirmS * 64) &&
            (converge || tick - cs.switchTick >= (int)(g_cfg.holdoffS * 64))) {
            cs.dir = want;
            cs.switchTick = tick;
            cs.pendingDir = 0;
            ++cs.switches;
        }
    } else {
        cs.pendingDir = 0;
    }
    // Roadblock: hold still across the target's lane until it arrives or passes.
    const int tdir = vt >= 0 ? 1 : -1;
    if (cs.roadblock) {
        const float aheadOfT = along * tdir;           // + = cop still in front of the target
        if (aheadOfT < -10.0f || std::fabs(along) < g_cfg.roadblockReleaseM ||
            std::fabs(vt) < 3.0f || tick - cs.rbSince > (int)(g_cfg.roadblockHoldS * 64)) {
            cs.roadblock = false;
            if (g_cfg.log) Log("PUR3 roadblock released: cop car %d, target %.0f m, %.0f km/h, %.1f s",
                               idx, (double)along, (double)(std::fabs(vt) * 3.6f), (tick - cs.rbSince) / 64.0);
        } else {
            const int eb = Rd<int>(C, 0xEB0);
            Wr<int>(C, 0xEAC, eb);
            Wr<float>(C, 0xEB8, 0.0f);
            cs.setpoint = 0.0f;                         // the racers' driver stops too
            Wr<float>(C, 0x1098, 1.0f);
            Wr<float>(C, 0x109C, 1.0f);
            Wr<float>(C, 0x1078, Rd<float>(C, 0xED0));
            Wr<float>(C, 0x107C, 0.0f);
            return;
        }
    } else if (g_cfg.roadblockLevel > 0 && !DirectorOn()) {
        const int pAi = A ? Rd<int>(A, 0x58) : 0;
        const int lvl = pAi ? Rd<int>(pAi, 0x94) : 0;
        if (lvl >= g_cfg.roadblockLevel && along * tdir < -g_cfg.roadblockFromM && std::fabs(vt) > 15.0f &&
            tick - g_lastRoadblock > (int)(g_cfg.roadblockCooldownS * 64) &&
            PlaceRoadblock(sl, C, T, tdir, g_cfg.roadblockAheadM)) {
            cs.roadblock = true;
            cs.rbSince = tick;
            cs.dir = tdir;
            cs.switchTick = tick;
            g_lastRoadblock = tick;
            return;
        }
    }

    const int dir = cs.dir;
    Wr<int>(C, 0xEAC, dir);

    // Speed set-point along the cop's travel direction.
    const int eb0 = Rd<int>(C, 0xEB0);
    float topSpeed = Rd<float>(C, 0x1024);
    if (!(topSpeed > 20.0f && topSpeed < 150.0f)) topSpeed = 90.0f;
    if (!(cs.baseGrip > 0.0f)) cs.baseGrip = Rd<float>(C, 0x1084);
    float aLat = cs.baseGrip * g_cfg.cornerMargin;
    aLat = Clamp(aLat, 4.0f, 25.0f);
    if (g_cfg.dumpCaps && !g_capsDumped) { g_capsDumped = true; DumpCaps(sl, aLat); }
    if (DirectorOn() && Encounter(sl, cs, C, idx, T, tick, aLat)) { cs.setpoint = std::fabs(Rd<float>(C, 0xEB8)); return; }
    if (DirectorOn() && LagDrive(sl, cs, C, idx, tick, topSpeed, aLat)) return;
    const float z = along * dir;                       // + = cop ahead along its direction
    const float tlat = Rd<float>(T, 0xED0), clat = Rd<float>(C, 0xED0);
    if (cs.tlatTick >= 0 && tick > cs.tlatTick && tick - cs.tlatTick < 32) {
        const float lv = (tlat - cs.tlatPrev) * 64.0f / (float)(tick - cs.tlatTick);
        cs.tlatVel += (Clamp(lv, -15.0f, 15.0f) - cs.tlatVel) * 0.5f;
    } else {
        cs.tlatVel = 0.0f;
    }
    cs.tlatPrev = tlat;
    cs.tlatTick = tick;
    const float hwSum = Rd<float>(T, 0x3A8) + Rd<float>(C, 0x3A8);
    const float hlSum = Rd<float>(T, 0x3B0) + Rd<float>(C, 0x3B0);
    // road beside the target (+ED0 coordinates)
    const uint8_t* trec = sl.Rec(Rd<int16_t>(T, 8));
    const float tLeft = -(*(const float*)(trec + 0x48) * (float)*(const int*)(trec + 0x38));
    const float tRight = *(const float*)(trec + 0x4C) * (float)*(const int*)(trec + 0x3C);
    const bool edges = tRight > tLeft + 2.0f;
    const float freeR = edges ? tRight - tlat : 6.0f, freeL = edges ? tlat - tLeft : 6.0f;
    if (cs.openSign == 0 || (cs.openSign > 0 ? freeL > freeR + 1.5f : freeR > freeL + 1.5f))
        cs.openSign = freeR >= freeL ? 1 : -1;

    int pack = 1;
    int role = RoleOf(sl, idx, T, tdir, tick, pack);
    const int perpAi = A ? Rd<int>(A, 0x58) : 0;
    if (perpAi && Rd<int>(perpAi, 0x94) < g_cfg.boxLevel) {
        if (role == kBlock) role = kSide;
        if (role == kSolo) role = kRear;
    }
    if (role != cs.role) {
        if (g_cfg.log && ++g_roleLogs <= 80)
            Log("PUR10 cop car %d: %s -> %s (pack of %d chasing car %d, %.0f m)", idx,
                cs.role >= 0 ? kRoleName[cs.role] : "-", kRoleName[role], pack, Rd<int>(T, 0x520), (double)z);
        if (role == kSolo) { cs.soloBlock = false; cs.soloSince = tick; }
        cs.role = role;
        cs.blk = kPass;
        cs.passSign = 0;
    }
    // A lone cop rams for a while, then tries to get in front.
    bool blocking = role == kBlock;
    if (role == kSolo) {
        const float len = cs.soloBlock ? g_cfg.soloBlockS : g_cfg.soloRearS;
        if (tick - cs.soloSince >= (int)(len * 64) || (cs.soloBlock && cs.blk == kPassed)) {
            cs.soloBlock = !cs.soloBlock;
            cs.soloSince = tick;
            cs.blk = kPass;
            cs.passSign = 0;
        }
        blocking = cs.soloBlock;
    }
    // Block: pass on one side, merge onto the target's line ahead of it, brake.
    const float front = hlSum + 1.5f;                  // its rear clear of the target's nose
    const bool overlap = std::fabs(clat - tlat) < hwSum - 0.3f;
    if (blocking) {
        switch (cs.blk) {
        case kPass:
            if (z >= front) cs.blk = kMerge;
            break;
        case kMerge:
            if (z < 0.5f * hlSum) cs.blk = kPass;
            else if (std::fabs(clat - tlat) < 1.0f) { cs.blk = kBrake; cs.blkSince = tick; }
            break;
        case kBrake:
            if (z < -hlSum) { cs.blk = kPassed; cs.blkSince = tick; }
            break;
        default:
            if (tick - cs.blkSince > 64) cs.blk = kPass;
            break;
        }
        if (cs.blk == kPass || cs.blk == kPassed) {
            if (cs.passSign == 0) {
                // the side it is on, unless there is no room there
                const int cur = clat >= tlat ? 1 : -1;
                const float room = cur > 0 ? freeR : freeL;
                cs.passSign = room - Rd<float>(T, 0x3A8) > 2.0f * Rd<float>(C, 0x3A8) + 0.6f ? cur : -cur;
            }
        } else {
            cs.passSign = 0;
        }
    }
    const bool rear = role == kRear || (role == kSolo && !blocking);
    const bool side = role == kSide || role == kSide2;
    float zDes = rear ? -g_cfg.rearGap : (side ? 0.0f : (blocking ? g_cfg.blockGap : -g_cfg.backGap));
    // PIT: its nose at the target's rear wheel
    const float zPit = -(0.9f * Rd<float>(C, 0x3B0) + 0.4f * Rd<float>(T, 0x3B0));

    // Aggression: in position, alternate holding with a ram (rear) or a side push.
    const bool inPos = std::fabs(zDes - z) < 6.0f && std::fabs(vt) > 10.0f && (rear || side);
    const float holdS = rear ? g_cfg.ramHoldS : g_cfg.sideHoldS;
    const float hitS = rear ? g_cfg.ramAttackS : g_cfg.sidePushS;
    if (hitS <= 0 || (!inPos && !cs.attack)) {
        cs.attack = false;
        if (!inPos) cs.phaseTick = tick;
    } else if (!cs.attack && tick - cs.phaseTick >= (int)(holdS * 64)) {
        cs.attack = true; cs.phaseTick = tick;
        ++cs.attacks;
        // side cop: PIT / shove (side_attack); second side cop: PIT; lone cop: ram, PIT, shove
        bool wantPit = false, wantShove = false;
        if (role == kSide) {
            wantShove = g_cfg.sideAttack == 1 || (g_cfg.sideAttack == 2 && (cs.attacks & 1) == 1);
            wantPit = !wantShove;
        } else if (role == kSide2) {
            wantPit = true;
        } else if (role == kSolo) {
            wantPit = cs.attacks % 3 == 2;
            wantShove = cs.attacks % 3 == 0;
        }
        cs.pitNow = g_cfg.pit && wantPit && !slowTarget && !pounce;
        cs.shoveNow = g_cfg.shove && wantShove && !slowTarget && !pounce;
        cs.pitSign = clat >= tlat ? 1 : -1;
        cs.shoveSign = cs.openSign;
        cs.pitHit = false;
        cs.pitPushSince = -1;
        cs.shovePushSince = -1;
        cs.shoveLast = -1;
        if (cs.shoveNow && g_cfg.log && ++g_shoves <= 200)
            Log("PUR13 shove: cop car %d goes for the %s side of car %d (road %.1f / %.1f m), %.0f km/h, tick %d", idx,
                cs.shoveSign > 0 ? "+" : "-", Rd<int>(T, 0x520), (double)freeL, (double)freeR,
                (double)(std::fabs(vt) * 3.6f), tick);
        if (cs.pitNow && g_cfg.log && ++g_pits <= 40)
            Log("PUR10 pit: cop car %d at the %s rear quarter of car %d, %.0f km/h, tick %d", idx,
                cs.pitSign > 0 ? "+" : "-", Rd<int>(T, 0x520), (double)(std::fabs(vt) * 3.6f), tick);
    } else if (cs.attack && (cs.pitNow ? (tick - cs.phaseTick >= 4 * 64 ||
                                           (cs.pitPushSince >= 0 && tick - cs.pitPushSince >= (int)(g_cfg.pitPushS * 64)))
                             : cs.shoveNow ? (tick - cs.phaseTick >= 5 * 64 || pounce ||
                                           (cs.shovePushSince >= 0 && tick - cs.shovePushSince >= (int)(g_cfg.shoveS * 64)))
                                        : tick - cs.phaseTick >= (int)(hitS * 64))) {
        cs.attack = false; cs.phaseTick = tick;
        cs.pitNow = false;
        cs.shoveNow = false;
    }
    if (!cs.attack) { cs.pitNow = false; cs.shoveNow = false; }
    // PUR14 late ram: a target in pursuit for late_ram_s - the rear cop rams without pauses
    if (g_cfg.lateRamS > 0.0f && rear && !slowTarget && std::fabs(z) < 30.0f) {
        PursuitState tps;
        if (PursuitRules_Get(Rd<int>(T, 0x520), &tps) && tps.pursuitS >= g_cfg.lateRamS) {
            cs.attack = true;
            cs.pitNow = false;
            cs.shoveNow = false;
        }
    }
    // a PIT first gets its nose to the rear wheel (up to 4 s), then steers into it for pit_push_s
    if (cs.pitNow && cs.pitPushSince < 0 && std::fabs(z - zPit) < 1.5f) cs.pitPushSince = tick;
    const bool pitPush = cs.pitNow && cs.pitPushSince >= 0;
    if (cs.attack && rear && !cs.pitNow)
        zDes = -hlSum + 1.0f;                                         // bumper into bumper
    if (cs.pitNow) zDes = zPit;
    // PIT assist: the cop's side touches the target behind its centre -> yaw kick
    if (pitPush && !cs.pitHit && g_cfg.pitYaw > 0.0f && std::fabs(vt) > 8.0f &&
        Rd<uint32_t>(T, 0xE1C) == kRealPhysics) {
        const float* pt = (const float*)(uintptr_t)(T + 0x330);
        const float* pc = (const float*)(uintptr_t)(C + 0x330);
        const float fx = Rd<float>(T, 0x37C), fz = Rd<float>(T, 0x384);
        const float fl = std::sqrt(fx * fx + fz * fz);
        if (fl > 0.1f) {
            const float dx = pc[0] - pt[0], dz = pc[2] - pt[2];
            const float lon = (dx * fx + dz * fz) / fl, lat = (fx * dz - fz * dx) / fl;
            if (lon < -0.3f * Rd<float>(T, 0x3B0) && lon > -hlSum && std::fabs(lat) < hwSum + 0.6f) {
                // pushing the rear away from the cop turns the nose towards it
                const float kick = lat > 0 ? -g_cfg.pitYaw : g_cfg.pitYaw;
                Wr<float>(T, 0x38C, Rd<float>(T, 0x38C) + kick);
                cs.pitHit = true;
                if (g_cfg.log && g_pits <= 60)
                    Log("PUR10 pit hit: cop car %d, car %d yaw %+.2f (lon %.1f lat %.1f, %.0f km/h), tick %d",
                        idx, Rd<int>(T, 0x520), (double)kick, (double)lon, (double)lat,
                        (double)(std::fabs(vt) * 3.6f), tick);
            }
        }
    }
    // Shove: level with the target's front half on the side with more road, then
    // steer into it for shove_s; a car on real physics gets lateral velocity
    // into the push while the sides touch.
    const float zShove = 0.35f * Rd<float>(T, 0x3B0);
    if (cs.shoveNow) {
        zDes = zShove;
        const float sideLat = tlat + (float)cs.shoveSign * (hwSum + g_cfg.sideGap);
        if (cs.shovePushSince < 0 && std::fabs(z - zShove) < 2.5f && std::fabs(clat - sideLat) < 3.0f &&
            (clat - tlat) * (float)cs.shoveSign > 0.0f)
            cs.shovePushSince = tick;
    }
    const bool shovePush = cs.shoveNow && cs.shovePushSince >= 0;
    if (shovePush && g_cfg.shoveAccel > 0.0f && std::fabs(vt) > 6.0f && Rd<uint32_t>(T, 0xE1C) == kRealPhysics) {
        const float* pt = (const float*)(uintptr_t)(T + 0x330);
        const float* pc = (const float*)(uintptr_t)(C + 0x330);
        const float fx = Rd<float>(T, 0x37C), fz = Rd<float>(T, 0x384);
        const float fl = std::sqrt(fx * fx + fz * fz);
        const bool onSide = (clat - tlat) * (float)cs.shoveSign > 0.0f;
        if (fl > 0.1f && onSide) {
            const float dx = pc[0] - pt[0], dz = pc[2] - pt[2];
            const float lon = (dx * fx + dz * fz) / fl, lat = (fx * dz - fz * dx) / fl;
            if (std::fabs(lon) < 0.9f * hlSum && std::fabs(lat) < hwSum + 0.8f) {
                float rfx, rfz;
                Forward(sl, Rd<int16_t>(T, 8), rfx, rfz);
                const float rx = rfz, rz = -rfx;                 // +ED0 direction
                const float px = -(float)cs.shoveSign * rx, pz = -(float)cs.shoveSign * rz;
                float* vv = (float*)(uintptr_t)(T + 0x33C);
                const float u = vv[0] * px + vv[2] * pz;
                const float dt = cs.shoveLast >= 0 ? Clamp((tick - cs.shoveLast) / 64.0f, 0.0f, 0.15f) : 1.0f / 16.0f;
                const float add = Clamp(g_cfg.shoveMaxV - u, 0.0f, g_cfg.shoveAccel * dt);
                if (add > 0.0f) {
                    vv[0] += px * add;
                    vv[2] += pz * add;
                    if (g_cfg.log && ++cs.shoveAssists <= 3 && g_shoves <= 200)
                        Log("PUR13 shove contact: cop car %d pushes car %d %+.2f m/s (lateral now %.1f), lon %.1f lat %.1f, tick %d",
                            idx, Rd<int>(T, 0x520), (double)add, (double)(u + add), (double)lon, (double)lat, tick);
                }
            }
        }
        cs.shoveLast = tick;
    }
    // Pounce: drive straight at a target that has just crashed.
    if (pounce) {
        blocking = false;
        zDes = role == kBlock ? hlSum + 1.0f : (side ? 0.0f : -(hlSum + 0.5f));
    }
    // On the target's line: sit just in front of it, brake once it is at the bumper.
    if (blocking && cs.blk == kBrake) zDes = hlSum + 2.0f;
    const bool braking = blocking && cs.blk == kBrake && overlap && z <= hlSum + 5.0f;
    const float gap = zDes - z;                        // + = it has to go faster
    float power = 1.0f, speedMul = 1.0f;
    float v;
    if (eb0 != dir) {
        v = 1.0f;                                      // turning round: the puppet brakes anyway
    } else if (slowTarget) {
        const float d = std::fabs(along) - g_cfg.stopGap;
        v = (d > 0 && z < 0) ? std::sqrt(2.0f * g_cfg.brakeDecel * d) : 0.0f;
        if (d > g_cfg.boostGap) { power = g_cfg.boostPower; speedMul = g_cfg.boostSpeed; }
    } else {
        v = vt * dir + Clamp(g_cfg.kp * gap, -g_cfg.dvBack, g_cfg.dvFwd);
        if (braking)                                   // at its bumper: slow it down
            v = g_cfg.brakeDv > 0.0f ? vt * dir - g_cfg.brakeDv : vt * dir * g_cfg.brakeCheck;
        if (gap > g_cfg.farGap) {
            const float lim = std::fabs(vt) + g_cfg.lagDv;         // flat out, but not 340 km/h
            v = topSpeed * g_cfg.boostSpeed < lim ? topSpeed * g_cfg.boostSpeed : lim;
        }
        power = g_cfg.chasePower;
        // ahead but slower than the target: get up to speed before it arrives
        if (z > 0 && Rd<float>(C, 0xEC0) * dir < vt * dir - 3.0f) power = g_cfg.boostPower;
        if (gap > g_cfg.boostGap) { power = g_cfg.boostPower; speedMul = g_cfg.boostSpeed; }
        else if (cs.attack || (rear && gap > -5.0f)) power = g_cfg.ramPower;
        if (cs.pitNow || cs.shoveNow) { v = vt * dir + Clamp(1.5f * gap, -g_cfg.dvBack, 4.0f); power = g_cfg.ramPower; }
        if (pounce) { v = vt * dir + Clamp(1.5f * gap, -g_cfg.dvBack, 8.0f); power = g_cfg.boostPower; }
    }
    // Out of sight well behind: more lateral grip so it keeps up on twisty roads.
    const bool farBehind = gap > g_cfg.farGripGap && cs.baseGrip > 0.0f;
    const float grip = farBehind ? (g_cfg.farGrip > g_cfg.chaseGrip ? g_cfg.farGrip : g_cfg.chaseGrip)
                                 : g_cfg.chaseGrip;
    if (cs.baseGrip > 0.0f) Wr<float>(C, 0x1084, cs.baseGrip * grip);
    aLat *= grip;
    const int tIdx = Rd<int>(T, 0x520);
    const Trail* trail = (tIdx >= 0 && tIdx < CARS_MAX && g_trails[tIdx].car == T) ? &g_trails[tIdx] : nullptr;
    const float slack = g_cfg.trailSlack + Clamp(gap * g_cfg.trailSlackPerM, 0.0f, g_cfg.trailSlackMax);
    const float cap = CornerCap(sl, Rd<int16_t>(C, 8), dir, aLat, g_cfg.brakeDecel, g_cfg.lookaheadM,
                                trail, tick, slack);
    v = Clamp(v, 0.0f, cap < topSpeed * speedMul ? cap : topSpeed * speedMul);
    Wr<float>(C, 0xEB8, (float)eb0 * (v < 0.5f ? 0.5f : v));
    cs.setpoint = v;
    if (cs.real) {
        const float* vv = (const float*)(uintptr_t)(C + 0x33C);
        const float sp = std::sqrt(vv[0] * vv[0] + vv[2] * vv[2]);
        cs.stuckTicks = (sp < 2.0f && v > 8.0f) ? cs.stuckTicks + 4 : 0;   // the chase update runs every 4 ticks
        if (cs.stuckTicks > 4 * 64) {
            Wr<int>(C, 0x540, 0);
            GCall(kRespawnCar, C, 1, 0);
            cs.stuckTicks = 0;
            if (g_cfg.log && ++g_takeovers <= 60) Log("PUR8 cop car %d: stuck, respawned", idx);
        }
    }
    if (g_cfg.realPhysics && !cs.real) {
        const int sw = SwapTasks(C, kPuppet, kRealPhysics, kPuppetCtl, kHumanCtl);
        if (sw == 2) {
            // the puppet keeps no wheel state: start the real model from rest
            float* vel = (float*)(uintptr_t)(C + 0x33C);
            vel[0] = vel[1] = vel[2] = 0.0f;
            float* ang = (float*)(uintptr_t)(C + 0x388);
            ang[0] = ang[1] = ang[2] = 0.0f;
            GCall(kResetPhysics, C);
            Wr<uint32_t>(C, 0xE1C, kRealPhysics);
            Wr<uint32_t>(C, 0xE14, kHumanCtl);
            Wr<int>(C, 0xDA8, 1);
            cs.real = true;
            if (g_cfg.log && g_takeovers <= 40) Log("PUR8 cop car %d: real physics + racers' driver", idx);
        } else if (sw) {
            SwapTasks(C, kRealPhysics, kPuppet, kHumanCtl, kPuppetCtl);    // undo a partial swap
        }
    }
    Wr<float>(C, 0x1098, power);
    Wr<float>(C, 0x109C, speedMul);

    // Lateral: rear and back cops on the target's line; side cops alongside it,
    // the first on the side with more road; a blocker passes beside it, then
    // takes its line.
    float sideSign = 0.0f;
    if (role == kSide) sideSign = (float)cs.openSign;
    else if (role == kSide2) sideSign = (float)-cs.openSign;
    else if (blocking && (cs.blk == kPass || cs.blk == kPassed)) sideSign = (float)cs.passSign;
    if (cs.pitNow) sideSign = (float)cs.pitSign;
    if (cs.shoveNow) sideSign = (float)cs.shoveSign;
    if (slowTarget && !side) sideSign = 0.0f;          // a stopped target: straight at it
    if (pounce) sideSign = 0.0f;                       // a crashed target: everyone at it
    float clearance = (cs.attack && side) ? -0.8f : (blocking ? g_cfg.sideGap + 0.5f : g_cfg.sideGap);
    if (cs.pitNow) clearance = pitPush ? -g_cfg.pitOverlap : 0.3f;
    if (cs.shoveNow) clearance = shovePush ? -g_cfg.shoveOverlap : g_cfg.sideGap;
    float lat = tlat + sideSign * (hwSum + clearance);
    if (blocking && cs.blk != kPass && cs.blk != kPassed && z > 0)
        lat += Clamp(cs.tlatVel * g_cfg.blockLead, -3.0f, 3.0f);   // cut off a swerve
    // Well behind: follow the target's own line a few slices ahead of the cop
    // instead of aiming at where the target is now (the outside of a corner).
    if (gap > g_cfg.trailLineGap && trail) {
        const int ahead = sl.Wrap(Rd<int16_t>(C, 8) + dir * 4);
        if (tick - trail->stamp[ahead] < (int)(g_cfg.trailMaxAge * 64)) lat = trail->lat[ahead];
    }
    float left, right;
    RoadEdges(sl, Rd<int16_t>(C, 8), left, right);
    lat = Clamp(lat, left + 1.0f, right - 1.0f);
    Wr<float>(C, 0x1078, lat);
    Wr<float>(C, 0x107C, ((rear && std::fabs(gap) < 25.0f) || cs.attack || pounce || (blocking && z > 0)) ? 30.0f : 15.0f);
}

void __fastcall H_Chase(int state) {
    GOrigThis(kChaseUpdate, (uint32_t)state);
    if (NetPursuit_Client()) return;                 // NET2: the host drives the cops
    __try { Govern(state); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR2 cop ai: fault in chase state %08X", state);
    }
}

using PlannerFn = void(__cdecl*)(int car);

// Racers' speed planner for an AI-driven car; a real-physics cop gets its
// target speed (+EB8, signed) capped by the pursuit governor.
void __cdecl H_Planner(int car) {
    GOrig(kPlanner, car);
    __try {
        if (!(Rd<uint32_t>(car, 0x52C) & 0x20)) return;
        const int idx = Rd<int>(car, 0x520);
        if (idx < 0 || idx >= CARS_MAX || !g_cops[idx].real) return;
        const float cap = g_cops[idx].setpoint;
        const float eb8 = Rd<float>(car, 0xEB8);
        if (eb8 > cap) Wr<float>(car, 0xEB8, cap);
        else if (eb8 < -cap) Wr<float>(car, 0xEB8, -cap);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

} // namespace

unsigned CopAi_Roadblocks() { return g_roadblocks; }

// HPNET1: the roadblocks of the game that runs the police, for the radio of the others (its counter's low byte, from the
// state packet of that player)
void CopAi_NetRoadblocks(int from, uint8_t count) {
    static int whose = -1;
    static uint8_t last = 0;
    if (from == whose) g_roadblocks += (uint8_t)(count - last);
    whose = from;
    last = count;
}

// HPNET1: this game runs the police from now on (pur_net_pursuit.cpp pur_net_take_over). A car on the road goes on from
// where it is, as a patrol of the stock state machine (state 2, made as 00403E40 makes it) that chases as soon as it meets
// somebody wanted; one that is off the road comes back as any lost cop does, behind the last racer.
namespace { void NewRace(int tick); }
void CopAi_TakeOver(int car, bool road) {
    __try {
        const int tick = *(const int*)(uintptr_t)kSimTick;
        const int idx = Rd<int>(car, 0x520);
        const int A = idx >= 0 && idx < CARS_MAX ? *(const int*)(uintptr_t)(kAiObjects + 4 * idx) : 0;
        if (!A) return;
        if (g_dirRace != tick) NewRace(tick);
        DirCop& dc = g_dir[idx];
        dc = DirCop();
        dc.car = car;
        dc.spawns = 1;
        dc.since = tick;
        Wr<int>(car, 0xED4, car);
        if (!road) return;
        const uint32_t mem = GCall(0x0040B530u, 8);
        if (!mem) return;
        const uint32_t patrol = GThis(0x0040B5D0u, mem, car);
        if (const uint32_t old = Rd<uint32_t>(A, 8)) GThis(*(const uint32_t*)(uintptr_t)(*(const uint32_t*)(uintptr_t)old + 4), old, 1);
        Wr<uint32_t>(A, 0x08, patrol);
        Wr<int>(A, 0x0C, 2);
        Wr<int>(A, 0x20, 0);
        Wr<int>(A, 0x54, 0);
        Wr<int>(A, 0x58, 0);
        Wr<int>(A, 0x64, -1);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

void CopAi_PullOver(int car) {
    __try {
        Slices sl;
        if (!GetSlices(sl)) return;
        const int s = Rd<int16_t>(car, 8);
        if (s < 0 || s >= sl.n) return;
        float left, right;
        RoadEdges(sl, s, left, right);
        const int rd = RaceDirAt(sl, s);
        Wr<float>(car, 0x1078, rd > 0 ? right - 1.5f : left + 1.5f);
        Wr<float>(car, 0x107C, 15.0f);
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

namespace {

// Silent hunt (user, PUR13): a cop that chases nobody (patrol, no siren) and has
// no racer within lag_m drives to meet the field: on a circuit backwards along
// the track towards the racers, on a sprint fast towards the leader (or back
// towards the racers when they are all behind it).
int g_silent[CARS_MAX];
unsigned g_silentLogs = 0;

void SilentHunt(const Slices& sl, int C, int idx, int tick) {
    const int rd = RaceDirAt(sl, Rd<int16_t>(C, 8));
    const int n = *(const int*)(uintptr_t)kPerpCount;
    float nearest = 1e9f;
    bool allBehind = true;
    const float* pc = (const float*)(uintptr_t)(C + 0x330);
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        const float* pr = (const float*)(uintptr_t)(R + 0x330);
        const float e = std::sqrt((pr[0] - pc[0]) * (pr[0] - pc[0]) + (pr[2] - pc[2]) * (pr[2] - pc[2]));
        if (e < nearest) nearest = e;
        bool jumped = false;
        const float a = AlongDelta(sl, R, C, &jumped) * (float)rd;
        if (jumped || a > -50.0f) allBehind = false;
    }
    int& mode = g_silent[idx];
    const float limit = mode ? g_cfg.lagExitM : g_cfg.lagM;
    int want = 0;
    if (nearest < 1e8f && nearest > limit) want = (sl.ring || allBehind) ? 2 : 1;
    // Sprint (user): go to the race leader and ride behind it at its speed (no siren).
    // the leader = the racer with the most race distance (+AF8, what the results use)
    int leader = 0;
    if (!sl.ring) {
        float best = -1e30f;
        for (int i = 0; i < n && i < CARS_MAX; ++i) {
            const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
            if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
            const float d = Rd<float>(R, 0xAF8);
            if (d > best) { best = d; leader = R; }
        }
        if (leader) want = 4;
    }
    if (want != mode && g_cfg.log && ++g_silentLogs <= 60)
        Log("PUR13 cop car %d (no pursuit) %s (nearest racer %.0f m), tick %d", idx,
            want == 0 ? "patrols" : (want == 1 ? "drives fast after the leader" :
                                     (want == 2 ? "drives back to meet the racers" : "goes to the race leader")),
            (double)nearest, tick);
    mode = want;
    if (!want) return;
    if (want == 4) {
        // + = the leader is ahead of the cop; branches (slice jumps): assume it is
        bool jumped = false;
        const float a = AlongDelta(sl, leader, C, &jumped) * (float)rd;
        const float* lv = (const float*)(uintptr_t)(leader + 0x33C);
        const float vL = std::sqrt(lv[0] * lv[0] + lv[2] * lv[2]);
        float topSpeed = Rd<float>(C, 0x1024);
        if (!(topSpeed > 20.0f && topSpeed < 150.0f)) topSpeed = 90.0f;
        const float grip = Rd<float>(C, 0x1084);
        const float aLat = Clamp(grip * g_cfg.cornerMargin, 4.0f, 25.0f);
        float v;
        bool roadside = false;
        const float vCatch = topSpeed * g_cfg.lagSpeed < vL + g_cfg.lagDv ? topSpeed * g_cfg.lagSpeed : vL + g_cfg.lagDv;
        if (jumped || a > 70.0f) v = vCatch;                                   // catch up
        else if (a > -15.0f) v = vL + Clamp(0.5f * (a - 40.0f), -8.0f, 8.0f);  // ride 40 m behind it
        else { v = 0.6f * vL; roadside = true; }                              // ahead of it: let it by
        Wr<int>(C, 0xEAC, rd);
        const int eb0 = Rd<int>(C, 0xEB0);
        const float cap = CornerCap(sl, Rd<int16_t>(C, 8), rd, aLat, g_cfg.brakeDecel, g_cfg.lookaheadM, nullptr, tick, 0.0f);
        v = Clamp(v, 0.0f, cap < vCatch ? cap : vCatch);
        if (eb0 != rd) v = 1.0f;
        Wr<float>(C, 0xEB8, (float)eb0 * (v < 0.5f ? 0.5f : v));
        Wr<float>(C, 0x1098, g_cfg.boostPower);
        Wr<float>(C, 0x109C, Clamp(vCatch / topSpeed + 0.05f, 1.0f, g_cfg.lagSpeed));
        const int ahead = sl.Wrap(Rd<int16_t>(C, 8) + rd * 4);
        float left, right, line;
        RoadEdges(sl, ahead, left, right);
        float lat = 0.5f * (left + right);
        if (roadside) lat = rd > 0 ? right - 2.5f : left + 2.5f;
        else if (LineLat(sl, ahead, line)) lat = line;
        Wr<float>(C, 0x1078, Clamp(lat, left + 1.0f, right - 1.0f));
        Wr<float>(C, 0x107C, 15.0f);
        Wr<int>(C, 0xED4, C);
        return;
    }
    const int dir = want == 1 ? rd : -rd;
    Wr<int>(C, 0xEAC, dir);
    const int eb0 = Rd<int>(C, 0xEB0);
    float topSpeed = Rd<float>(C, 0x1024);
    if (!(topSpeed > 20.0f && topSpeed < 150.0f)) topSpeed = 90.0f;
    const float grip = Rd<float>(C, 0x1084);
    const float aLat = Clamp(grip * g_cfg.cornerMargin, 4.0f, 25.0f);
    float vmax = topSpeed * (want == 1 ? g_cfg.lagSpeed : 0.9f);
    if (want == 1) { const float lim = FastestRacer() + g_cfg.lagDv; if (lim < vmax) vmax = lim; }
    const float cap = CornerCap(sl, Rd<int16_t>(C, 8), dir, aLat, g_cfg.brakeDecel, g_cfg.lookaheadM, nullptr, tick, 0.0f);
    const float v = eb0 != dir ? 1.0f : (cap < vmax ? cap : vmax);
    Wr<float>(C, 0xEB8, (float)eb0 * (v < 0.5f ? 0.5f : v));
    Wr<float>(C, 0x1098, g_cfg.boostPower);
    Wr<float>(C, 0x109C, Clamp(vmax / topSpeed + 0.05f, 1.0f, g_cfg.lagSpeed));
    const int ahead = sl.Wrap(Rd<int16_t>(C, 8) + dir * 4);
    float left, right, line;
    RoadEdges(sl, ahead, left, right);
    float lat = 0.5f * (left + right);
    if (LineLat(sl, ahead, line)) lat = want == 1 ? line : ((line > 0.5f * (left + right)) ? left + 2.5f : right - 2.5f);
    Wr<float>(C, 0x1078, Clamp(lat, left + 1.0f, right - 1.0f));
    Wr<float>(C, 0x107C, 15.0f);
    Wr<int>(C, 0xED4, C);
}

// Circuit patrol (user 2026-10-16): a cop that chases nobody drives the lap in the race
// direction on the right side at patrol_kmh (under the corner cap). The racers come up
// behind it, and speeding near it starts the pursuit (the offence detector).
void Patrol(const Slices& sl, int C, int idx, int tick, bool quiet) {
    const int s = Rd<int16_t>(C, 8);
    const int rd = RaceDirAt(sl, s);
    int& mode = g_silent[idx];
    static int lastLog[CARS_MAX];
    if (!quiet && mode != 5 && g_cfg.log && (tick < lastLog[idx] || tick - lastLog[idx] > 10 * 64) && ++g_silentLogs <= 60) {
        lastLog[idx] = tick;
        Log("PUR13 cop car %d (no pursuit) patrols the lap at %.0f km/h, tick %d", idx, (double)g_cfg.patrolKmh, tick);
    }
    if (!quiet) mode = 5;
    Wr<int>(C, 0xEAC, rd);
    const int eb0 = Rd<int>(C, 0xEB0);
    const float grip = Rd<float>(C, 0x1084);
    const float aLat = Clamp(grip * g_cfg.cornerMargin, 4.0f, 25.0f);
    const float vP = g_cfg.patrolKmh / 3.6f;
    const float cap = CornerCap(sl, s, rd, aLat, g_cfg.brakeDecel, g_cfg.lookaheadM, nullptr, tick, 0.0f);
    const float v = eb0 != rd ? 1.0f : (cap < vP ? cap : vP);              // turning round first: slow
    Wr<float>(C, 0xEB8, (float)eb0 * (v < 0.5f ? 0.5f : v));
    Wr<float>(C, 0x1098, 1.0f);
    Wr<float>(C, 0x109C, 1.0f);
    int ahead = s;
    for (int k = 0; k < 4; ++k) ahead = RouteNext(ahead, rd);
    float left, right;
    RoadEdges(sl, ahead, left, right);
    // The right-hand side, but off the racers' line by patrol_side_m and at least patrol_edge_m from the
    // slice edge: the edges of the converted tracks lie outside their walls (UK 2026-10-16: right - 2.5
    // pressed a patrol into the wall at 70 km/h, and the respawn put it back there).
    const float base = DriveLat(sl, ahead);
    const float lo = std::fmin(left, base - 3.0f), hi = std::fmax(right, base + 3.0f);   // edges, widened to it
    float lat = rd > 0 ? std::fmin(base + g_cfg.patrolSideM, hi - g_cfg.patrolEdgeM)
                       : std::fmax(base - g_cfg.patrolSideM, lo + g_cfg.patrolEdgeM);
    if (rd > 0 ? lat < base : lat > base) lat = base;                       // a narrow road: on the line
    Wr<float>(C, 0x1078, Clamp(lat, lo + 1.0f, hi - 1.0f));
    Wr<float>(C, 0x107C, g_cfg.patrolGain);
    Wr<int>(C, 0xED4, C);
}

// A parked cop (a roadblock nobody triggered) on a sprint: the leader is past it.
bool LeaderPassed(const Slices& sl, int C) {
    const int rd = RaceDirAt(sl, Rd<int16_t>(C, 8));
    const int n = *(const int*)(uintptr_t)kPerpCount;
    int leader = 0;
    float best = -1e30f;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int R = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (!R || Rd<int>(R, 0xB50) != 0 || (Rd<uint32_t>(R, 0x52C) & 0x200)) continue;
        const float d = Rd<float>(R, 0xAF8);
        if (d > best) { best = d; leader = R; }
    }
    if (!leader) return false;
    bool jumped = false;
    const float a = AlongDelta(sl, leader, C, &jumped) * (float)rd;
    return !jumped && a > 30.0f;
}

// A cop that wants to drive (set-point over 5 m/s) but has moved less than 5 m in
// 5 s is stuck (after a crash, against a wall): the game's own respawn puts it
// back on the road at its slice (user's rule for the bots, applied to cops).
struct CopStuck { int car = 0; float pos[3] = {}; int since = 0; int resetTick = -1000000; float resetPos[3] = {}; };
CopStuck g_copStuck[CARS_MAX];
int g_idleWreck[CARS_MAX];          // the wreck flag outside a chase: first tick seen + 1
unsigned g_idleWrecks = 0;
unsigned g_copResets = 0, g_copMoves = 0;

// The respawn left it where it was (stuck again within 20 s, within 15 m): put it on the racers'
// line stuck_move_m further along its way, facing that way, when no racer is within stuck_seen_m
// of either spot (no jump in sight) and no car within 8 m of the new one (overlapping cars -> NaN).
bool MoveStuckCop(int C, int idx, int tick) {
    Slices sl;
    if (!GetSlices(sl) || g_cfg.stuckMoveM <= 0.0f) return false;
    const int s = Rd<int16_t>(C, 8);
    if (s < 0 || s >= sl.n) return false;
    const int dir = Rd<int>(C, 0xEAC) < 0 ? -1 : 1;
    const float* p = (const float*)(uintptr_t)(C + 0x330);
    const int nCars = *(const int*)(uintptr_t)kCarCountA;
    auto nearest = [&](const float* q, bool racersOnly) {
        float d = 1e9f;
        for (int i = 0; i < nCars && i < CARS_MAX; ++i) {
            const int c = *(const int*)(uintptr_t)(kCarTable + 4 * i);
            if (!c || c == C || (racersOnly && (Rd<uint32_t>(c, 0x52C) & 0x20))) continue;
            const float* o = (const float*)(uintptr_t)(c + 0x330);
            const float x = std::sqrt((o[0] - q[0]) * (o[0] - q[0]) + (o[2] - q[2]) * (o[2] - q[2]));
            if (x < d) d = x;
        }
        return d;
    };
    if (nearest(p, true) < g_cfg.stuckSeenM) return false;
    int j = s;
    for (int t = 0; t < 4; ++t) {
        j = RouteWalk(sl, j, dir, t == 0 ? g_cfg.stuckMoveM : 15.0f);
        const float lat = DriveLat(sl, j);
        float fx, fz;
        Forward(sl, j, fx, fz);
        const float* c = sl.Centre(j);
        const float q[3] = { c[0] + fz * lat, c[1], c[2] - fx * lat };
        if (nearest(q, true) < g_cfg.stuckSeenM) return false;
        if (nearest(q, false) < 8.0f) continue;
        Wr<int>(C, 0x540, 0);
        PlaceAt(sl, C, j, lat, false, dir);
        float* vel = (float*)(uintptr_t)(C + 0x33C);
        vel[0] = vel[1] = vel[2] = 0.0f;
        if (g_cfg.log && ++g_copMoves <= 40)
            Log("PUR13 cop car %d stuck again at slice %d: moved onto the racers' line at slice %d (lateral %.1f), tick %d",
                idx, s, j, (double)lat, tick);
        return true;
    }
    return false;
}

void CopStuckCheck(int C, int idx, int tick, bool holding) {
    CopStuck& s = g_copStuck[idx];
    const float* p = (const float*)(uintptr_t)(C + 0x330);
    const float dx = p[0] - s.pos[0], dz = p[2] - s.pos[2];
    const bool wants = std::fabs(Rd<float>(C, 0xEB8)) > 5.0f && !holding && Rd<int>(C, 0x42C) == 0;
    if (s.car != C || tick < s.since || dx * dx + dz * dz > 25.0f || !wants) {
        s.car = C;
        memcpy(s.pos, p, sizeof s.pos);
        s.since = tick;
        return;
    }
    if (tick - s.since < 5 * 64) return;
    const float rx = p[0] - s.resetPos[0], rz = p[2] - s.resetPos[2];
    if (tick - s.resetTick < 20 * 64 && rx * rx + rz * rz < 15.0f * 15.0f && MoveStuckCop(C, idx, tick)) {
        memcpy(s.pos, (const float*)(uintptr_t)(C + 0x330), sizeof s.pos);
        s.since = tick;
        s.resetTick = -1000000;
        return;
    }
    if (g_cfg.log && ++g_copResets <= 40)
        Log("PUR13 cop car %d stuck (moved %.1f m in 5 s, set-point %.0f km/h): back on the road at slice %d, tick %d",
            idx, (double)std::sqrt(dx * dx + dz * dz), (double)(std::fabs(Rd<float>(C, 0xEB8)) * 3.6f), Rd<int16_t>(C, 8), tick);
    Wr<int>(C, 0x540, 0);
    GCall(kRespawnCar, C, 1, 0);
    memcpy(s.pos, (const float*)(uintptr_t)(C + 0x330), sizeof s.pos);
    memcpy(s.resetPos, s.pos, sizeof s.pos);
    s.since = tick;
    s.resetTick = tick;
}

// Change cop car (PUR9, NFS4's "Change Cop Car"): on the key, the player's car and
// the next AI cop swap places: each is put where the other was with the game's own
// placement (004079C0: slice, direction, position, rows right / up / forward) and
// takes over the other's velocity. The player's real-physics car gets its gears /
// wheels reset first (0049E220).
bool g_swapDown = false;
int g_lastSwapTick = -1000000;
int g_swapNext = 0;
unsigned g_swaps = 0;

bool GameFocused() {
    return true;     // web: the page's keys only reach the game while it has the focus
}

// Drivetrain of a car (from a raw record probe, 2026-10-15): gear +D82 (0 R, 1 N,
// 2 first ...), the gear asked for +D7E (the box follows it a few ticks later;
// the automatic's own choice too), previous gear +D81, engine rpm +DB4 (the
// puppets keep both too); the 4 wheel blocks at +7EC step +C4, wheel spin at +70
// (+85C ...) = forward speed x a per-car ratio (993: -16 per m/s; forward = the
// matrix row at +37C); gear ratios at [+760] + 0x190 + 4 * gear. The reset
// 0049E220 puts the box in first / neutral, zeroes the drivetrain speeds +35C /
// +D60 the automatic shifts by, sets the hold counter +DB0 to 60 (0049DD20 brakes
// fully below 64) and leaves the wheel spin, so after a swap the car braked on its
// engine and the automatic dropped to first.
float g_wheelRatio = -16.0f;       // the player's wheel spin per m/s, learned while driving

void WheelRatioTick(int car) {
    const float* v = (const float*)(uintptr_t)(car + 0x33C);
    const float* m = (const float*)(uintptr_t)(car + 0x364);
    const float sp = v[0] * m[6] + v[1] * m[7] + v[2] * m[8];
    if (sp < 8.0f) return;
    float w[4];
    for (int i = 0; i < 4; ++i) w[i] = Rd<float>(car, 0x85C + 0xC4 * i) / sp;
    std::sort(w, w + 4);
    const float r = 0.5f * (w[1] + w[2]);                         // the median: no spinning / locked wheel
    if (r < -40.0f || r > -5.0f) return;
    g_wheelRatio += (r - g_wheelRatio) * 0.05f;
}

void SyncDrivetrain(int player, int8_t gear, float rpm, const float* vel, const float* mat) {
    const float fwd = vel[0] * mat[6] + vel[1] * mat[7] + vel[2] * mat[8];   // + = forwards
    for (int i = 0; i < 4; ++i) Wr<float>(player, 0x85C + 0xC4 * i, g_wheelRatio * fwd);
    int g = gear;
    if (g < 2) g = 2;                                                       // first gear, never R / N
    const int spec = Rd<int>(player, 0x760);
    while (g > 2 && spec && Rd<float>(spec, 0x190 + 4 * g) == 0.0f) --g;   // not past this car's top gear
    Wr<int8_t>(player, 0xD82, (int8_t)g);
    Wr<int8_t>(player, 0xD81, (int8_t)g);
    Wr<int8_t>(player, 0xD7E, (int8_t)g);
    if (rpm > 0.0f) Wr<float>(player, 0xDB4, rpm);
    Wr<float>(player, 0x35C, fwd);
    Wr<float>(player, 0xD60, fwd);
    if (Rd<int>(player, 0xDB0) < 0x40) Wr<int>(player, 0xDB0, 0x40);   // no respawn brake hold
}

void SwapTick(const Slices& sl, int tick) {
    if (!g_cfg.swapKey) return;
    const bool down = GameFocused() && (GetAsyncKeyState(g_cfg.swapKey) & 0x8000) != 0;
    bool press = down && !g_swapDown;
    g_swapDown = down;
    if (g_cfg.swapTestS > 0.0f && tick > kGoTick && (tick - kGoTick) % (int)(g_cfg.swapTestS * 64) == 0) press = true;
    if (!press || tick < kGoTick) return;
    const int pi = *(const int*)(uintptr_t)kPlayerPerp;
    int player = 0;
    const int nCars = *(const int*)(uintptr_t)kCarCountA;
    for (int i = 0; i < nCars && i < CARS_MAX && !player; ++i) {
        const int c = *(const int*)(uintptr_t)(kCarTable + 4 * i);
        if (c && (Rd<uint32_t>(c, 0x52C) & 4)) player = c;            // the human's car
    }
    (void)pi;
    if (!player) return;
    if (!(Rd<uint32_t>(player, 0x52C) & 0x220) && !g_cfg.swapAny) return;  // only a cop player changes cars
    // the next active AI cop after the last one taken
    const int n = *(const int*)(uintptr_t)kCopCount;
    int C = 0;
    for (int k = 0; k < n && k < CARS_MAX && !C; ++k) {
        const int j = (g_swapNext + k) % (n > 0 ? n : 1);
        const int cop = *(const int*)(uintptr_t)(kCopList + 4 * j);
        if (cop && cop != player && Rd<uint8_t>(cop, 0x7F) && !(Rd<uint32_t>(cop, 0x52C) & 4)) { C = cop; g_swapNext = j + 1; }
    }
    if (!C) return;
    struct Pose { int16_t slice; int dir; float pos[3]; float mat[9]; float vel[3]; };
    auto take = [](int car, Pose& p) {
        p.slice = Rd<int16_t>(car, 8);
        p.dir = Rd<int>(car, 0xEB0) >= 0 ? 1 : -1;
        memcpy(p.pos, (const void*)(uintptr_t)(car + 0x330), sizeof p.pos);
        memcpy(p.mat, (const void*)(uintptr_t)(car + 0x364), sizeof p.mat);
        memcpy(p.vel, (const void*)(uintptr_t)(car + 0x33C), sizeof p.vel);
    };
    Pose a, b;
    take(player, a);
    take(C, b);
    const int8_t cGear = Rd<int8_t>(C, 0xD82);
    const float cRpm = Rd<float>(C, 0xDB4);
    const float* rd = sl.Centre(a.slice);
    (void)rd;
    GCall(kResetPhysics, player);
    GCallPlace(player, b.slice, b.dir, b.pos, b.mat);
    GCallPlace(C, a.slice, a.dir, a.pos, a.mat);
    memcpy((void*)(uintptr_t)(player + 0x33C), b.vel, sizeof b.vel);
    memcpy((void*)(uintptr_t)(C + 0x33C), a.vel, sizeof a.vel);
    float* w = (float*)(uintptr_t)(player + 0x388);
    w[0] = w[1] = w[2] = 0.0f;
    SyncDrivetrain(player, cGear, cRpm, b.vel, b.mat);
    const float va = std::sqrt(a.vel[0] * a.vel[0] + a.vel[2] * a.vel[2]);
    Wr<float>(C, 0xEB8, (float)Rd<int>(C, 0xEB0) * va);
    g_lastSwapTick = tick;
    if (g_cfg.log && ++g_swaps <= 50)
        Log("PUR9 change cop car: player <-> cop car %d (slices %d <-> %d, %.0f / %.0f km/h), gear %d rpm %.0f wheels %.1f, tick %d",
            Rd<int>(C, 0x520), a.slice, b.slice, (double)(va * 3.6f),
            (double)(std::sqrt(b.vel[0] * b.vel[0] + b.vel[2] * b.vel[2]) * 3.6f), (int)Rd<int8_t>(player, 0xD82),
            (double)Rd<float>(player, 0xDB4), (double)Rd<float>(player, 0x85C), tick);
}

// Per sim tick in a pursuit race: cops stand still through the countdown, and
// cops that chase nobody hunt silently.
// nothing of the race before is left: the plan, and (HPNET1) what the cops did and where the racers drove in it - at the
// start of a second race those ticks were all "later than now", so the roles went to cops of the first one
void NewRace(int tick) {
    for (int k = 0; k < CARS_MAX; ++k) {
        g_dir[k] = DirCop();
        g_cops[k] = CopState();
        g_trails[k] = Trail();
        g_tspeed[k] = TSpeed();
        g_silent[k] = g_idleWreck[k] = g_crashCar[k] = 0;
        g_fullRate[k] = false;
    }
    g_dirRace = g_dirLast = tick;
    g_dirGrid = g_dirAhead = g_dirRoute = 0;
    g_dirAheadSlice = -1;
    g_dirUsedN = 0;
    g_rbAnnounced = -100000;
    FlowReset(0);
}

void PursuitRaceTick() {
    if (!DirectorOn()) return;
    const int tick = *(const int*)(uintptr_t)kSimTick;
    if (g_cfg.latDebug > 0 && tick % 32 == 0) {      // test: one cop's lateral state, twice a second
        const int c = *(const int*)(uintptr_t)(kCarTable + 4 * g_cfg.latDebug);
        if (c && g_cfg.latDebug < *(const int*)(uintptr_t)kCarCountA)
            Log("PUR13 lat cop %d tick %d slice %d ed0 %.1f eb4 %.1f t1074 %.1f t1078 %.1f gain %.0f lane %d v %.0f",
                g_cfg.latDebug, tick, Rd<int16_t>(c, 8), Rd<float>(c, 0xED0), Rd<float>(c, 0xEB4), Rd<float>(c, 0x1074),
                Rd<float>(c, 0x1078), Rd<float>(c, 0x107C), Rd<int>(c, 0x1020), Rd<float>(c, 0xEC4) * 3.6f);
    }
    {
        const int nc = *(const int*)(uintptr_t)kCarCountA;
        for (int i = 0; i < nc && i < CARS_MAX; ++i) {
            const int c = *(const int*)(uintptr_t)(kCarTable + 4 * i);
            if (c && (Rd<uint32_t>(c, 0x52C) & 4)) { WheelRatioTick(c); break; }
        }
        // PUR9 change cop car (key N): off for now, user 2026-10-15 ("problems, a long fix")
        // Slices ss;
        // if (GetSlices(ss)) SwapTick(ss, tick);
    }
    // a new race (also a restart of the same one): the sim tick went back
    if (tick < g_dirLast || g_dirRace < 0) {
        NewRace(tick);
        if (g_cfg.log) Log("PUR13 director: new race at tick %d", tick);
    }
    g_dirLast = tick;
    {
        Slices fs;
        if (GetSlices(fs)) {
            if (g_flowN != fs.n) FlowReset(fs.n);
            const int np = *(const int*)(uintptr_t)kPerpCount;
            for (int k = 0; k < np && k < CARS_MAX; ++k) {
                const int R = *(const int*)(uintptr_t)(kPerps + 4 * k);
                if (R && Rd<int>(R, 0xB50) == 0 && !(Rd<uint32_t>(R, 0x52C) & 0x200)) FlowLearn(R);
            }
        }
    }
    // PUR14: an AI racer's encounter crash is over (unless the rules hold it now: pulled over)
    for (int k = 0; k < CARS_MAX; ++k) {
        const int R = g_crashCar[k];
        if (!R) continue;
        if (Rd<int>(R, 0x520) != k) { g_crashCar[k] = 0; continue; }
        if (tick < g_crashUntil[k]) {
            // the stock AI clears +42C at once: hold it every tick and take the speed off
            Wr<int>(R, 0x42C, 1);
            float* v = (float*)(uintptr_t)(R + 0x33C);
            v[0] *= 0.9f; v[2] *= 0.9f;
            continue;
        }
        if (!PursuitRules_Held(k)) Wr<int>(R, 0x42C, 0);
        g_crashCar[k] = 0;
    }
    Slices sl;
    if (!GetSlices(sl)) return;
    const int n = *(const int*)(uintptr_t)kCopCount;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int C = *(const int*)(uintptr_t)(kCopList + 4 * i);
        if (!C || !Rd<uint8_t>(C, 0x7F)) continue;
        const int idx = Rd<int>(C, 0x520);
        if (idx < 0 || idx >= CARS_MAX) continue;
        const int A = *(const int*)(uintptr_t)(kAiObjects + 4 * idx);
        if (!A) continue;
        // countdown; then a grid cop waits until the racers in front of it have pulled away 25 m (at most 10 s)
        bool hold = tick < kGoTick;
        if (!hold && g_dir[idx].car == C && g_dir[idx].grid && tick < kGoTick + 10 * 64) {
            const float* pc = (const float*)(uintptr_t)(C + 0x330);
            const int np = *(const int*)(uintptr_t)kPerpCount;
            for (int k = 0; k < np && k < CARS_MAX && !hold; ++k) {
                const int R = *(const int*)(uintptr_t)(kPerps + 4 * k);
                if (!R) continue;
                const float* pr = (const float*)(uintptr_t)(R + 0x330);
                if (std::sqrt((pr[0] - pc[0]) * (pr[0] - pc[0]) + (pr[2] - pc[2]) * (pr[2] - pc[2])) < 25.0f) hold = true;
            }
            if (!hold) g_dir[idx].grid = false;
        }
        if (hold) {
            Wr<int>(C, 0xEAC, Rd<int>(C, 0xEB0));
            Wr<float>(C, 0xEB8, 0.0f);
            float* vel = (float*)(uintptr_t)(C + 0x33C);
            vel[0] = vel[1] = vel[2] = 0.0f;
            continue;
        }
        // A heavy hit outside a chase (patrol, driving back to the field) sets the wreck flag +42C too,
        // and only the chase update clears it (stun_s): the cop stood until the next pursuit (Summit
        // 2026-10-16: 207 s).
        if (g_cfg.stunS >= 0 && Rd<int>(C, 0x42C) != 0 && (g_cops[idx].car != C || tick - g_cops[idx].lastTick > 16)) {
            int& since = g_idleWreck[idx];                  // tick + 1, 0 = none
            if (since <= 0 || since > tick + 1) since = tick + 1;
            if (tick + 1 - since >= (int)(g_cfg.stunS * 64)) {
                Wr<int>(C, 0x42C, 0);
                Wr<int16_t>(C, 0x418, 0);
                since = 0;
                if (g_cfg.log && ++g_idleWrecks <= 40)
                    Log("PUR14 cop car %d recovers from a wreck outside a chase, tick %d", idx, tick);
            }
        } else {
            g_idleWreck[idx] = 0;
        }
        const int state = Rd<int>(A, 0x0C);
        if (state == 2 && sl.ring && g_cfg.patrolKmh > 0.0f) Patrol(sl, C, idx, tick);
        else if (state == 2 || (state == 3 && !sl.ring && LeaderPassed(sl, C))) SilentHunt(sl, C, idx, tick);
        else g_silent[idx] = 0;
        const bool holding = (g_dir[idx].car == C && g_dir[idx].ambush) || g_cops[idx].roadblock;
        CopStuckCheck(C, idx, tick, holding);
        CopState& tc = g_cops[idx];
        // A cop standing in wait keeps the full simulation rate (+10B8: the game's "not by distance" flag). Farther than 128 m
        // from the player the ground step 0049BD40 runs every 8 ticks and gives 8 ticks of gravity at once: on a slope the body
        // sank 0.35 m and was thrown back, over and over.
        const bool still = (g_dir[idx].car == C && g_dir[idx].ambush && g_dir[idx].placed) || tc.roadblock ||
                           (tc.car == C && tc.enc == 1 && tc.encPhase == 1);
        if (still != g_fullRate[idx]) {
            g_fullRate[idx] = still;
            if (still) g_fullOld[idx] = Rd<int>(C, 0x10B8);
            Wr<int>(C, 0x10B8, still ? 1 : g_fullOld[idx]);
        }
        // a roadblock car swings across the road: the chase update (16 Hz) sets where to, about 1 rad/s
        if (tc.car == C && tc.enc == 1 && tick - tc.turnTick <= 16) {
            const int dt = tick - tc.turnLast;
            if (dt > 0) TurnTowards(C, tc.turnX, tc.turnZ, 0.015f * (float)(dt > 4 ? 4 : dt));
        }
        tc.turnLast = tick;
        // The stock chase update runs the lane planner before Govern writes the target (and resets
        // +1078 to 1.0 with gain 1 on the way, 0040CD70): the puppet would aim at the old one. This
        // tick runs after the AI scheduler and before the car tasks, so the target is set here.
        if (g_cfg.forceLat && Rd<float>(C, 0x107C) > 1.0f) Wr<float>(C, 0xEB4, Rd<float>(C, 0x1078));
    }
}

} // namespace

void CopAi_Tick() {
    if (!g_cfg.enabled || NetPursuit_Client()) return;
    __try { PursuitRaceTick(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR13 race tick: fault");
    }
    if (!g_cfg.realPhysics) return;
    // A cop that left the chase (patrol, purgatory) goes back to the puppet.
    const int n = *(const int*)(uintptr_t)kCarCountA;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(kCarTable + 4 * i);
        if (!car || !(Rd<uint32_t>(car, 0x52C) & 0x20) || !g_cops[i].real) continue;
        const int A = *(const int*)(uintptr_t)(kAiObjects + 4 * i);
        if (A && Rd<int>(A, 0x0C) == 4) continue;
        SwapTasks(car, kRealPhysics, kPuppet, kHumanCtl, kPuppetCtl);
        Wr<uint32_t>(car, 0xE1C, kPuppet);
        Wr<uint32_t>(car, 0xE14, kPuppetCtl);
        Wr<int>(car, 0xDA8, 0);
        g_cops[i].real = false;
        if (g_cfg.log) Log("PUR8 cop car %d: back to the puppet (state %d)", i, A ? Rd<int>(A, 0x0C) : -1);
    }
}

void CopAi_Configure(const CopAiConfig& cfg) { g_cfg = cfg; }
bool CopAi_Wanted() { return g_cfg.enabled; }
bool CopAi_LagBack() { return g_cfg.enabled && g_cfg.encounter && g_cfg.lagBack; }

// The puppet's lane planner (00402A40) takes the lateral target +1078 only when the lane test
// 00402790 agrees with the lane scores; otherwise it aims at a lane (+EB4). On the converted tracks
// the lanes are partly off the road (Empire: target +13, lane +1, the wall at +4.5), so a cop
// pressed into the wall wherever its line ran outside them. For a cop the target always wins.
const uint32_t kLaneTestCall = 0x00402A72;    // call 00402790 (cdecl, car) -> 1 = +EB4 = +1078
const uint32_t kLaneTest     = 0x00402790;
unsigned g_laneForced = 0;

int __cdecl H_LaneTest(int car) {
    __try {
        if (g_cfg.forceLat && car && (Rd<uint32_t>(car, 0x52C) & 0x20) && Rd<float>(car, 0x107C) > 0.0f) {
            Wr<float>(car, 0xEB4, Rd<float>(car, 0x1078));
            ++g_laneForced;
            return 1;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
    return (int)GOrig(kLaneTest, car);
}

// web: the hooks are overrides in runtime/pu_pur.c: 0040CF70 (the chase vtable's update), 00405440 from 0040405E,
// 00407890 from 00404238, 00402790 from 00402A72; they ask the flags below. cop_physics (PUR8, off on the PC) is not ported.
bool g_hookDirector = false, g_hookLane = false;
bool CopAi_Install() {
    if (g_installed || !g_cfg.enabled) return g_installed;
    if (*(const uint32_t*)(uintptr_t)kChaseVtbl != kChaseUpdate ||
        *(const float*)(uintptr_t)kDespawnDist != 216.0f) {
        Log("PUR2 cop ai: chase vtable / despawn constant not as expected, not installed");
        return false;
    }
    if (g_cfg.despawnM > 0) WriteBytes(kDespawnDist, &g_cfg.despawnM, 4);
    g_hookDirector = g_cfg.director;
    if (g_hookDirector)
        Log("PUR13 spawn director: picker call %08X wrapped (%d ahead, a returning cop %.0f m behind the last racer)",
            kSpawnPickCall, g_cfg.aheadCops, (double)g_cfg.respawnBehindM);
    if (g_cfg.lagFree) {
        const float one[3] = { 1.0f, 1.0f, 1.0f };
        WriteBytes(kPerception, one, sizeof one);
    }
    g_hookLane = g_cfg.forceLat;
    if (g_hookLane) Log("PUR14 cop ai: lane test call %08X wrapped (a cop's lateral target always wins)", kLaneTestCall);
    g_cfg.realPhysics = false;
    g_installed = true;
    Log("PUR2 cop ai: chase update 0040CF70 wrapped (vtable %08X); despawn %.0f m, lag-free %d, "
        "no recover %d, anchor=target %d, hold-off %.1f s, kp %.2f, boost %.1f/%.1f",
        kChaseVtbl, (double)g_cfg.despawnM, (int)g_cfg.lagFree, (int)g_cfg.noRecover,
        (int)g_cfg.anchorTarget, (double)g_cfg.holdoffS, (double)g_cfg.kp,
        (double)g_cfg.boostPower, (double)g_cfg.boostSpeed);
    return true;
}

// ---- web entry points (runtime/pu_pur.c) ----
extern "C" int pur_copai_on(void) { return g_installed; }
extern "C" void pur_copai_chase(uint32_t state) { H_Chase((int)state); }
extern "C" int pur_copai_director_on(void) { return g_installed && g_hookDirector; }
extern "C" int pur_copai_spawn_pick(uint32_t A) { return H_SpawnPick((int)A); }
extern "C" void pur_copai_spawn_place(int car, int slice, int dir, int dir2, int moving) { H_SpawnPlace(car, slice, dir, dir2, moving); }
extern "C" int pur_copai_lane_on(void) { return g_installed && g_hookLane; }
extern "C" int pur_copai_lane_test(int car) { return H_LaneTest(car); }

int CopAi_LastSwapTick() { return g_lastSwapTick; }
