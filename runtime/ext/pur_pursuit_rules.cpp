// nfs5-web PUR-W: the PC wrapper's pursuit_rules.cpp (_mod 6b84805), moved car tables (runtime/pu_cars.h), game calls
// through GCall/GOrig (runtime/ext/pur_compat.h), hooks entered from runtime/pu_pur.c (pur_rules_* at the end).
#include "pur_compat.h"
#include "../pu_cars.h"
#include "../pu_netrace.h"
#include "pursuit_rules.h"
#include "cop_ai.h"
#include "pursuit_fx.h"
#include <cmath>
#include <cstdint>
#include <cstring>

namespace {

const uint32_t kSchedCall   = 0x004150A9;   // call 00406720 (AI scheduler) in the sim step 00414FF0
const uint32_t kScheduler   = 0x00406720;
const uint32_t kSimTick     = 0x00606AC4;
const uint32_t kAiObjects   = CARS_AI_HIGH;   // AI object per car index (car+520)
const uint32_t kPerps       = CARS_L_RACER;   // pursuable cars (flag 0x100)
const uint32_t kPerpCount   = 0x005E8AE8;
const uint32_t kCops        = CARS_L_COPS;
const uint32_t kCopCount    = 0x005E8ABC;
const uint32_t kStockLevel0 = 0x005CB7D0;   // level record 0 (0x34 bytes): +00 cop quota, +04 SuperCop quota
const uint32_t kLimitCall   = 0x004039A4;   // call 0040AF60 (returns the constant 22 m/s) in the offence detector 00403990
const uint32_t kLimitFn     = 0x0040AF60;
const uint32_t kTrackName   = 0x00657444;
const uint32_t kPlayerPerp  = 0x0065741C;   // the player's index in the racer list 005E8E2C
// The offence detector 00403990 (thiscall, ecx = perp AI object) sits in slot 2
// of the perp vtables; it flags speeding (1) and the oncoming lane (2) anywhere on
// the track as soon as any cop is out.
const uint32_t kDetector    = 0x00403990;
const uint32_t kDetectorSlots[4] = { 0x005B24D8, 0x005B254C, 0x005B2568, 0x005B2578 };
const uint32_t kNumLaps     = 0x006573F0;   // fe.txt NUM_LAPS (point to point: 1)
const uint32_t kLinear      = 0x00657494;   // fe.txt LINEAR_TRACK

// Perp AI object P: +70 cops chasing, +78 wanted reason (0 = not wanted), +94 level, +9C level record.
// Cop AI object A: +0C state (4 = chase), +58 perp AI object it chases.
// Car: +07F active, +330 position, +33C velocity, +520 index, +B50 race status (0 = racing).

PursuitRulesConfig g_cfg;
bool g_installed = false;
unsigned g_faults = 0;
uint32_t g_lastTick = 0xFFFFFFFF;
uint8_t g_levelRecs[6][0x34];

struct Perp {
    int car = 0;
    uint32_t lastTick = 0;
    bool inPursuit = false;
    uint32_t pursuitStart = 0;
    uint32_t levelSince = 0;
    int level = 0;
    int tickets = 0;
    uint32_t cooldownUntil = 0;
    int bustTicks = 0;
    bool pulling = false;
    uint32_t pullOverUntil = 0;
    bool arrested = false;
    uint32_t lastCopNear = 0;
    uint32_t graceUntil = 0;
    unsigned evades = 0, busts = 0;
    int lastEvent = 0;
    uint32_t lastEventTick = 0;
    unsigned eventSeq = 0;
    uint32_t arrestTick = 0;
    bool raceEnded = false;
    bool aiHeld = false;        // we set the AI racer's wreck flag (+42C) to stop it
    float meter = 0.0f;         // ticket meter 0..1
    uint32_t meterTick = 0;     // tick of the last meter step (the rules do not run every sim tick)
    uint32_t meterEvent = 0;    // tick of the last "pull over" event (meter started filling)
    float pos[3] = {};          // position at the last tick (reset detection)
    bool posValid = false;
    uint32_t pursuitTicks = 0;  // time in pursuit in this race (PursuitState::pursuitS)
    uint32_t pursuitLast = 0;
};
Perp g_perps[CARS_MAX];
int g_copResult = 0;          // PUR9: 1 cops win, 2 cops lose (player as a cop)
// HPNET1: how the race ended, for the results page: it opens over the replay, where the rules start anew
const uint32_t kLoopMode = 0x005E99F4;   // the race loop's mode, 2 = a replay
uint32_t g_endArrested = 0;              // a bit a car
int g_endCop = -1, g_endResult = 0;      // the police player's car, g_copResult
uint32_t g_copResultTick = 0;
bool g_copEnded = false;

template <class T> T Rd(int base, int off) { return *(const T*)(uintptr_t)(base + off); }
template <class T> void Wr(int base, int off, T v) { *(T*)(uintptr_t)(base + off) = v; }

int AiOf(int car) {
    const int idx = Rd<int>(car, 0x520);
    return (idx >= 0 && idx < CARS_MAX) ? *(const int*)(uintptr_t)(kAiObjects + 4 * idx) : 0;
}

// The player as a cop: class HumanCop (+52C 0x200) - in the racer lists, but hunts.
// The player's own cop car (HUD, siren key, the cop team's result): the local one only.
int HumanCopCar() {
    const int pi = *(const int*)(uintptr_t)kPlayerPerp;
    const int car = (pi >= 0 && pi < CARS_MAX) ? *(const int*)(uintptr_t)(kPerps + 4 * pi) : 0;
    return car && (Rd<uint32_t>(car, 0x52C) & 0x200) ? car : 0;
}

// Every human cop car in the race (NET2: other players' too) - they count as cops.
int HumanCops(int* out, int cap) {
    const int n = *(const int*)(uintptr_t)kPerpCount;
    int k = 0;
    for (int i = 0; i < n && i < CARS_MAX && k < cap; ++i) {
        const int car = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (car && (Rd<uint32_t>(car, 0x52C) & 0x200) && Rd<int>(car, 0xB50) == 0) out[k++] = car;
    }
    return k;
}

float Dist(int a, int b) {
    const float* pa = (const float*)(uintptr_t)(a + 0x330);
    const float* pb = (const float*)(uintptr_t)(b + 0x330);
    const float dx = pa[0] - pb[0], dz = pa[2] - pb[2];
    return std::sqrt(dx * dx + dz * dz);
}

float Speed(int car) {
    const float* v = (const float*)(uintptr_t)(car + 0x33C);
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

void ApplyLevel(int P, int level) {
    uint8_t* rec = g_levelRecs[level < 0 ? 0 : (level > 5 ? 5 : level)];
    if (Rd<int>(P, 0x94) != level) Wr<int>(P, 0x94, level);
    if (Rd<uint32_t>(P, 0x9C) != (uint32_t)(uintptr_t)rec) Wr<uint32_t>(P, 0x9C, (uint32_t)(uintptr_t)rec);
}

// Tickets that mean arrest: arrest_tickets, or with 0 half the laps rounded up (a sprint: 1).
// PUR14 survey (8 laps on every circuit): an AI racer collects about 0.44 tickets a lap, so
// ceil(laps / 2) arrests about half of them by the finish at any race length; "= laps"
// arrested almost nobody (2 laps 15 %, 8 laps 0 %). User 2026-10-16.
int TicketLimit() {
    if (g_cfg.arrestTickets > 0) return g_cfg.arrestTickets;
    const int laps = *(const int*)(uintptr_t)kNumLaps;
    // bench (PUR14 survey, every circuit, 8 laps): about half the AI racers reach laps + 1 tickets
    // by the finish when lagging cops drive back to block, ceil(laps / 2) without that
    const int n = *(const int*)(uintptr_t)kLinear ? 1 : (CopAi_LagBack() ? laps + 1 : (laps + 1) / 2);
    return n < 1 ? 1 : (n > 99 ? 99 : n);
}

void Ticket(Perp& st, int car, uint32_t tick, const char* how) {
    st.tickets++;
    st.busts++;
    st.pulling = false;
    st.bustTicks = 0;
    st.meter = 0.0f;
    st.cooldownUntil = tick + (uint32_t)(g_cfg.cooldownS * 64);
    st.lastEvent = 2; st.lastEventTick = tick; st.eventSeq++;
    const int idx = Rd<int>(car, 0x520);
    const int limit = TicketLimit();
    if (g_cfg.log) Log("PUR3 ticket: car %d ticket %d/%d (%s) level %d tick %u", idx, st.tickets,
                       limit, how, st.level, tick);
    if (st.tickets < limit) {
        const int P = AiOf(car);
        if (P) Wr<int>(P, 0x78, 0);                    // let go: wanted again only for a new offence
        st.inPursuit = false;
        st.graceUntil = tick + (uint32_t)(g_cfg.graceTicketS * 64);
    }
    if (st.tickets >= limit) {
        st.arrested = true;
        st.graceUntil = 0xFFFFFFFF;
        st.lastEvent = 3; st.lastEventTick = tick; st.eventSeq++;
        st.arrestTick = tick;
        if (g_cfg.log) Log("PUR3 arrested: car %d after %u s of pursuit, tick %u", idx,
                           (tick - st.pursuitStart) / 64, tick);
    }
}

float AiLimit(int car);
float NearestCop(int car);

// HPNET1: in an online pursuit one game judges a car, its owner's (a player's own; the driver's for the bots), and the others
// show what it says four times a second (the state packet of runtime/pu_netrace.c). Before, an arrest or a ticket was known
// on one PC only: a police player never got a result, the cops held on to racers already let go, no radio, no HUD.
struct Said { bool any = false; uint32_t at = 0; uint8_t p[24] = {}; };
Said g_said[CARS_MAX];

void Mirror(Perp& st, int car, int P, uint32_t tick, const uint8_t* p) {
    const bool pursuit = (p[2] & 2) != 0, arrested = (p[2] & 8) != 0;
    if (pursuit && !st.inPursuit) st.pursuitStart = st.levelSince = tick;
    if (arrested && !st.arrested) st.arrestTick = tick;
    if (pursuit && st.pursuitLast && tick > st.pursuitLast && tick - st.pursuitLast < 64) st.pursuitTicks += tick - st.pursuitLast;
    st.pursuitLast = tick;
    st.inPursuit = pursuit;
    st.pulling = (p[2] & 4) != 0;
    st.arrested = arrested;
    st.tickets = p[3];
    st.meter = p[4] / 255.0f;
    st.level = p[5] > 5 ? 5 : p[5];
    st.lastCopNear = tick - (uint32_t)(p[6] / 255.0f * g_cfg.evadeS * 64.0f);
    const unsigned seq = p[18] | (unsigned)p[19] << 8;
    if (seq != (st.eventSeq & 0xFFFF)) { st.eventSeq = seq; st.lastEvent = p[16]; st.lastEventTick = tick; }
    ApplyLevel(P, st.level);
    const bool hunted = (p[2] & 1) != 0 && !arrested && Rd<int>(car, 0xB50) == 0;
    if ((Rd<int>(P, 0x78) != 0) != hunted) Wr<int>(P, 0x78, hunted ? 1 : 0);
}

// the own car after its arrest in an online race: it stays in the race, so it is stopped and kept there (the controls
// 004991E0 reads right after the AI scheduler: 005E9664 buttons, bit 0 the handbrake, +2 throttle, +3 brake)
void HoldOwnCar(int car) {
    uint8_t* in = (uint8_t*)(uintptr_t)0x005E9664u;
    const bool rolls = Speed(car) > 1.5f;
    in[0] = (uint8_t)((in[0] & ~1u) | (rolls ? 0u : 1u));
    in[2] = 0;
    in[3] = rolls ? 127 : 0;                               // the brake of a standing car is its reverse gear
}

void TickPerp(int car, uint32_t tick) {
    const int idx = Rd<int>(car, 0x520);
    if (idx < 0 || idx >= CARS_MAX) return;
    const int P = AiOf(car);
    if (!P) return;
    Perp& st = g_perps[idx];
    if (st.car != car || tick < st.lastTick) {
        st = Perp();
        st.car = car;
        st.level = g_cfg.levels ? 0 : g_cfg.maxLevel;
        if (g_cfg.log && idx == *(const int*)(uintptr_t)kPlayerPerp)
            Log("PUR13 rules: %s, laps %d, linear %d -> arrest at %d tickets, level %d%s",
                g_cfg.wantedFromStart ? "everyone wanted from the start" : "wanted by offences",
                *(const int*)(uintptr_t)kNumLaps, *(const int*)(uintptr_t)kLinear, TicketLimit(), st.level,
                g_cfg.levels ? " (escalates)" : " (fixed)");
    }
    st.lastTick = tick;
    if (Rd<uint32_t>(car, 0x52C) & 0x200) {                      // the player is a cop: never a suspect
        if (Rd<int>(P, 0x78) != 0) Wr<int>(P, 0x78, 0);
        st.inPursuit = false; st.pulling = false; st.meter = 0.0f;
        return;
    }
    ApplyLevel(P, st.level);
    // an AI racer driven on this PC (not the human, not a network car)
    const bool ai = (Rd<uint32_t>(car, 0x52C) & 4) == 0 && Rd<int>(car, 0xDAC) == 0;
    // NET2: in a network pursuit each PC judges its own player (meter, tickets, arrest);
    // another player's car is only made wanted here, on the host, so its cops chase it
    const bool net = NetPursuit_Active();
    const int pi0 = *(const int*)(uintptr_t)kPlayerPerp;
    const bool own = pi0 >= 0 && pi0 < CARS_MAX && car == *(const int*)(uintptr_t)(kPerps + 4 * pi0);
    if (net && !own && ((Rd<uint32_t>(car, 0x52C) & 4) || !pu_net_driving())) {     // HPNET1: judged by its owner
        const Said& said = g_said[idx];
        if (said.any && (tick - said.at < 3 * 64 || st.arrested)) { Mirror(st, car, P, tick, said.p); return; }
        if (st.arrested) { if (Rd<int>(P, 0x78) != 0) Wr<int>(P, 0x78, 0); return; }
    }
    // (below: this PC's own cars, and a car whose owner says nothing: a player with a page from before HPNET1)
    const bool remoteHuman = net && !ai && !own;
    const bool judgeWanted = ai ? g_cfg.huntAi : (Rd<int>(car, 0xDAC) == 0 || (remoteHuman && !NetPursuit_Client()));
    if (ai && st.aiHeld && !st.pulling && !st.arrested) {
        Wr<int>(car, 0x42C, 0);
        st.aiHeld = false;
    }
    if (Rd<int>(car, 0xB50) != 0 && !st.arrested) return;   // finished or out of the race

    // A jump of the car = a reset (respawn). Wanted with a cop near: ticket at once.
    const float* pos = (const float*)(uintptr_t)(car + 0x330);
    const float jump = st.posValid ? std::sqrt((pos[0] - st.pos[0]) * (pos[0] - st.pos[0]) +
                                               (pos[2] - st.pos[2]) * (pos[2] - st.pos[2])) : 0.0f;
    st.pos[0] = pos[0]; st.pos[1] = pos[1]; st.pos[2] = pos[2];
    st.posValid = true;
    const bool swapped = (int)tick - CopAi_LastSwapTick() <= 2;     // change cop car, not a reset
    if (jump > 8.0f && !swapped && !ai && !remoteHuman && !st.arrested && Rd<int>(P, 0x78) != 0 && g_cfg.resetTicketM > 0.0f &&
        tick >= st.cooldownUntil) {
        const float d = NearestCop(car);
        if (g_cfg.log) Log("PUR13 reset: car %d jumped %.0f m, nearest cop %.0f m%s, tick %u", idx, (double)jump,
                           (double)d, d < g_cfg.resetTicketM ? " -> ticket" : "", tick);
        if (d < g_cfg.resetTicketM) {
            st.pulling = false;
            Ticket(st, car, tick, "reset");
            if (st.arrested) return;
        }
    }

    // Grace after an evade / arrest: not wanted.
    if (tick < st.graceUntil && Rd<int>(P, 0x78) != 0) Wr<int>(P, 0x78, 0);
    if (st.arrested) {
        if (ai) {
            Wr<int>(car, 0x42C, 1);                            // stays where it was stopped
            if (Rd<int>(P, 0x78) != 0) Wr<int>(P, 0x78, 0);    // no longer chased
            st.aiHeld = true;
            CopAi_PullOver(car);
            if (!st.raceEnded) {
                // out of the race at once (the cops look for the next car); as 00416170 does it
                st.raceEnded = true;
                Wr<int>(car, 0xB50, 3);
                Wr<int>(car, 0xB14, 0);
                Wr<int>(car, 0xB24, 99999);
            }
            return;
        }
        // the race ends a moment later, so the arrest line is heard
        if (g_cfg.arrestAction == 1 && !st.raceEnded &&
            tick - st.arrestTick >= (uint32_t)(g_cfg.arrestEndS * 64)) {
            st.raceEnded = true;
            // out of the race the way the game marks a wrecked car (00416170): status 3,
            // finish tick 0, race time 99999 - otherwise the results took time 0 as a record
            Wr<int>(car, 0xB50, 3);
            Wr<int>(car, 0xB14, 0);
            Wr<int>(car, 0xB24, 99999);
            // HPNET1: online the arrested player stays in the race as one who has finished does: the summary is up, the
            // others learn it, its game runs the cops and the bots on if it did (it left before: no result for anybody)
            if (net && own) pu_netrace_end(NR_ARRESTED);
        }
        if (net && own && st.raceEnded) HoldOwnCar(car);
        return;
    }

    // Pursuit mode: every racer is wanted (except during the grace after an evade).
    if (g_cfg.wantedFromStart && Rd<int>(P, 0x78) == 0 && tick >= st.graceUntil && judgeWanted) {
        Wr<int>(P, 0x78, 1);
        if (g_cfg.log && st.evades < 8) Log("PUR13 car %d wanted (pursuit mode), tick %u", idx, tick);
    }

    // Chasing cops: distance to the nearest one chasing this perp.
    float dmin = 1e9f, dany = 1e9f;
    int chasing = 0;
    const int nCops = *(const int*)(uintptr_t)kCopCount;
    for (int i = 0; i < nCops && i < CARS_MAX; ++i) {
        const int cop = *(const int*)(uintptr_t)(kCops + 4 * i);
        if (!cop || !Rd<uint8_t>(cop, 0x7F)) continue;
        const int A = AiOf(cop);
        if (A && Rd<int>(A, 0x0C) > 1) { const float d = Dist(cop, car); if (d < dany) dany = d; }
        // NET2 client: the cops are the host's; one with its chase flag on (sent by the
        // host: +ECC bit 2) counts as chasing whoever it is near
        if (NetPursuit_Client() && (Rd<uint32_t>(cop, 0xECC) & 2)) {
            const float d = Dist(cop, car);
            if (d < dany) dany = d;
            ++chasing;
            if (d < dmin) dmin = d;
            continue;
        }
        if (!A || Rd<int>(A, 0x0C) != 4 || Rd<int>(A, 0x58) != P) continue;
        ++chasing;
        const float d = Dist(cop, car);
        if (d < dmin) dmin = d;
    }

    // the players' cop cars (PUR9 phase 2, NET2 other PCs' too) chase like AI cops
    int hcs[8];
    for (int h = 0, nh = HumanCops(hcs, 8); h < nh; ++h) {
        if (hcs[h] == car) continue;
        const float d = Dist(hcs[h], car);
        if (d < dany) dany = d;
        if (d < dmin) dmin = d;
        if (d < g_cfg.evadeDist) ++chasing;
    }

    // Speeding past a cop makes anyone wanted (the stock detector covers only
    // the human, and with AI opponents in the race not even reliably that).
    if (judgeWanted && Rd<int>(P, 0x78) == 0 && tick >= st.graceUntil &&
        dany < g_cfg.aiWantedM && Speed(car) > AiLimit(car)) {
        Wr<int>(P, 0x78, 1);
        if (g_cfg.log) Log("PUR10 %s car %d wanted: %.0f km/h, cop %.0f m, tick %u", ai ? "AI racer" : "player",
                           idx, (double)(Speed(car) * 3.6f), (double)dany, tick);
    }
    const bool wanted = Rd<int>(P, 0x78) != 0;
    if (!wanted) {
        if (st.inPursuit && g_cfg.log) Log("PUR3 pursuit over (not wanted): car %d tick %u", idx, tick);
        st.inPursuit = false;
        st.pulling = false;
        st.bustTicks = 0;
        return;
    }
    if (!st.inPursuit) {
        if (!chasing || dmin > g_cfg.engageM) return;   // a cop far away chasing it is not a pursuit yet
        st.inPursuit = true;
        st.pursuitStart = tick;
        st.levelSince = tick;
        st.lastCopNear = tick;
        if (g_cfg.log) Log("PUR3 pursuit: car %d wanted (reason %d), level %d, cop %.0f m, tick %u", idx,
                           Rd<int>(P, 0x78), st.level, (double)dmin, tick);
    }

    if (st.pursuitLast && tick > st.pursuitLast && tick - st.pursuitLast < 64) st.pursuitTicks += tick - st.pursuitLast;
    st.pursuitLast = tick;

    // Escalation by pursuit time.
    if (g_cfg.levels && st.level < g_cfg.maxLevel && tick - st.levelSince >= (uint32_t)(g_cfg.levelUpS * 64)) {
        st.level++;
        st.levelSince = tick;
        ApplyLevel(P, st.level);
        if (g_cfg.log) Log("PUR3 level up: car %d level %d (%d cops), tick %u", idx, st.level,
                           g_cfg.levelCops[st.level], tick);
    }

    // Evade: no chasing cop near for evadeS.
    if (dmin < g_cfg.evadeDist) st.lastCopNear = tick;
    else if (tick - st.lastCopNear >= (uint32_t)(g_cfg.evadeS * 64)) {
        st.evades++;
        st.lastEvent = 4; st.lastEventTick = tick; st.eventSeq++;
        st.inPursuit = false;
        st.pulling = false;
        st.bustTicks = 0;
        if (g_cfg.levels && st.level > 0) st.level--;
        ApplyLevel(P, st.level);
        st.graceUntil = tick + (uint32_t)(g_cfg.graceS * 64);
        Wr<int>(P, 0x78, 0);
        if (g_cfg.log) Log("PUR3 evaded: car %d after %u s, level now %d, tick %u", idx,
                           (tick - st.pursuitStart) / 64, st.level, tick);
        return;
    }

    if (remoteHuman) { st.meter = 0.0f; st.pulling = false; return; }   // judged on its own PC

    // Ticket meter. An AI racer caught slow next to a cop gives up: it coasts to
    // a stop (wreck flag) until the ticket.
    const float kmh = Speed(car) * 3.6f;
    const float dcop = NearestCop(car);
    if (tick < st.cooldownUntil) {
        st.meter = 0.0f;
    } else {
        float rate = dcop < g_cfg.meterDist ? -g_cfg.meterDrain : -g_cfg.meterDrainFar;
        if (dcop < g_cfg.meterDist) {
            if (kmh <= 5.0f) rate = g_cfg.meterRate5;
            else if (kmh <= 10.0f) rate = g_cfg.meterRate10;
            else if (kmh <= 15.0f) rate = g_cfg.meterRate15;
        }
        const float was = st.meter;
        uint32_t dt = st.meterTick && tick > st.meterTick ? tick - st.meterTick : 1;
        if (dt > 16) dt = 16;
        st.meter += rate * (float)dt / 64.0f;
        if (st.meter < 0.0f) st.meter = 0.0f;
        if (was == 0.0f && st.meter > 0.0f && tick - st.meterEvent > 8 * 64) {
            st.meterEvent = tick;
            st.lastEvent = 1; st.lastEventTick = tick; st.eventSeq++;   // "pull over" (radio)
            if (g_cfg.log) Log("PUR13 meter: car %d starts filling (cop %.1f m, %.0f km/h), tick %u", idx,
                               (double)dcop, (double)kmh, tick);
        }
        if (st.meter >= 1.0f) {
            Ticket(st, car, tick, "meter");
            if (st.arrested) return;
        }
    }
    st.meterTick = tick;
    st.pulling = st.meter > 0.0f;
    if (ai && st.pulling && kmh <= 15.0f) {
        Wr<int>(car, 0x42C, 1);
        st.aiHeld = true;
        CopAi_PullOver(car);                            // to the roadside
    }
    if (ai && st.pulling && g_cfg.aiStop > 0.0f) {     // PUR14: it stops for the cop
        float* v = (float*)(uintptr_t)(car + 0x33C);
        v[0] *= 1.0f - g_cfg.aiStop;
        v[2] *= 1.0f - g_cfg.aiStop;
    }
}

void Tick() {
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    if (tick == g_lastTick) return;
    if (tick < g_lastTick && g_lastTick != 0xFFFFFFFF) {   // a new race
        g_copResult = 0; g_copEnded = false;
        for (Said& s : g_said) s = Said();
    }
    g_lastTick = tick;
    CopAi_Tick();
    PursuitFx_Tick();
    const int n = *(const int*)(uintptr_t)kPerpCount;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(kPerps + 4 * i);
        if (car) TickPerp(car, tick);
    }
    // PUR9 phase 2: the player is a cop - every racer out = the cops win, a racer
    // finishing = they lose; the player's race ends 4 s later (B50 2 / 3).
    // HPNET1: another police player is no racer (with two of them nobody could win), and online a racer is where its
    // own PC says (runtime/pu_netrace.c), not where this one puts it.
    if (const int hc = HumanCopCar()) {
        int racing = 0, finished = 0;
        const bool net = NetPursuit_Active();
        for (int i = 0; i < n && i < CARS_MAX; ++i) {
            const int car = *(const int*)(uintptr_t)(kPerps + 4 * i);
            if (!car || car == hc || (Rd<uint32_t>(car, 0x52C) & 0x200)) continue;
            const int idx = Rd<int>(car, 0x520);
            const int kind = net ? pu_netrace_kind(idx) : 0;
            const int b50 = !net ? Rd<int>(car, 0xB50) : kind == NR_RACING ? 0 : kind == NR_FINISHED ? 2 : 3;
            const bool arrested = idx >= 0 && idx < CARS_MAX && g_perps[idx].car == car && g_perps[idx].arrested;
            if (b50 == 0 && !arrested) ++racing;
            else if (b50 == 2 && !arrested) ++finished;
        }
        if (!g_copResult && tick > 0x1C0 + 64) {
            if (finished > 0) g_copResult = 2;
            else if (racing == 0) g_copResult = 1;
            if (g_copResult) {
                g_copResultTick = tick;
                if (g_cfg.log) Log("PUR9 cop team: %s (racing %d, finished %d), tick %u",
                                   g_copResult == 1 ? "every racer is out - the cops win" : "a racer finished - the cops lose",
                                   racing, finished, tick);
            }
        }
        if (g_copResult && !g_copEnded && tick - g_copResultTick >= 4 * 64 && Rd<int>(hc, 0xB50) == 0) {
            g_copEnded = true;
            Wr<int>(hc, 0xB50, g_copResult == 1 ? 2 : 3);
            Wr<int>(hc, 0xB14, g_copResult == 1 ? (int)tick : 0);
            Wr<int>(hc, 0xB24, g_copResult == 1 ? (int)tick - 0x1C0 : 99999);
            if (net) pu_netrace_end(g_copResult == 1 ? NR_COPS_WIN : NR_COPS_LOSE);
        }
    }
    if (*(const int*)(uintptr_t)kLoopMode != 2) {
        const int hc = HumanCopCar();
        g_endCop = hc ? Rd<int>(hc, 0x520) : -1;
        g_endResult = g_copResult;
        g_endArrested = 0;
        for (int i = 0; i < n && i < CARS_MAX; ++i) {
            const int car = *(const int*)(uintptr_t)(kPerps + 4 * i), idx = car ? Rd<int>(car, 0x520) : -1;
            if (idx >= 0 && idx < CARS_MAX && g_perps[idx].car == car && g_perps[idx].arrested) g_endArrested |= 1u << idx;
        }
    }

    // share the cops between the wanted cars: quota = cops / wanted (rounded up)
    if (g_cfg.splitCops) {
        int wanted = 0;
        for (int i = 0; i < n && i < CARS_MAX; ++i) {
            const int car = *(const int*)(uintptr_t)(kPerps + 4 * i);
            const int P = car ? AiOf(car) : 0;
            if (P && Rd<int>(car, 0xB50) == 0 && Rd<int>(P, 0x78) != 0) ++wanted;
        }
        const int cops = *(const int*)(uintptr_t)kCopCount;
        int q = wanted > 0 ? (cops + wanted - 1) / wanted : 4;
        if (q < 1) q = 1;
        if (q > 4) q = 4;
        for (int i = 0; i < 6; ++i)
            if (*(int*)(g_levelRecs[i] + 0x00) != q) *(int*)(g_levelRecs[i] + 0x00) = q;
    }
    if (g_cfg.debugResetS > 0.0f && tick > 0 && tick % (uint32_t)(g_cfg.debugResetS * 64) == 0) {
        const int pi = *(const int*)(uintptr_t)kPlayerPerp;
        const int car = (pi >= 0 && pi < CARS_MAX) ? *(const int*)(uintptr_t)(kPerps + 4 * pi) : 0;
        if (car) {
            *(int*)(uintptr_t)(car + 0x540) = 0;
            GCall(0x0040F540, car, 1, 0);
            if (g_cfg.log) Log("PUR13 debug: player car reset, tick %u", tick);
        }
    }
}

using VoidFn = void(__cdecl*)();

// [pursuit] perf=1: how long the stock AI scheduler (with the cop chase hook) and our
// per-tick rules take, logged every 640 ticks.
LARGE_INTEGER g_pf = {}, g_pfLast = {};
double g_pfSched = 0, g_pfTick = 0, g_pfSchedMax = 0, g_pfTickMax = 0;
unsigned g_pfN = 0;

// HPNET1: another player's car has no speed of its own here (its physics only follows the packets), and the game's own
// +EC0 (speed along the road, 00417800) comes from that: the driver's cops took a joiner for a car that stands still and
// never went after it. For the AI and the rules it has the speed of its last packet.
struct OwnSpeed { int car; float v[3]; };
OwnSpeed g_ownSpeed[CARS_MAX];
int g_ownSpeeds = 0;
void RemoteSpeeds(bool on) {
    if (!on) {
        for (int i = 0; i < g_ownSpeeds; ++i) memcpy((void*)(uintptr_t)(g_ownSpeed[i].car + 0x33C), g_ownSpeed[i].v, 12);
        g_ownSpeeds = 0;
        return;
    }
    g_ownSpeeds = 0;
    if (!NetPursuit_Active()) return;
    const int n = *(const int*)(uintptr_t)CARS_N_CARS;
    for (int i = 0; i < n && i < CARS_MAX; ++i) {
        const int car = *(const int*)(uintptr_t)(CARS_L_CARS + 4 * i);
        if (!car || !Rd<int>(car, 0xDAC) || !Rd<int>(car, 0x3C)) continue;
        float* v = (float*)(uintptr_t)(car + 0x33C);
        const int16_t* said = (const int16_t*)(uintptr_t)(car + 0x4A);
        const float* fwd = (const float*)(uintptr_t)(car + 0x3D0);
        OwnSpeed& o = g_ownSpeed[g_ownSpeeds++];
        o.car = car;
        memcpy(o.v, v, 12);
        for (int k = 0; k < 3; ++k) v[k] = said[k] * 0.01f;
        Wr<float>(car, 0xEC0, v[0] * fwd[0] + v[1] * fwd[1] + v[2] * fwd[2]);
        if (Rd<uint32_t>(car, 0x52C) & 4) Wr<float>(car, 0xEC4, Speed(car));
    }
}
extern "C" void pur_net_chase_flags(void);

void __cdecl H_Scheduler() {
    LARGE_INTEGER a, b, c;
    RemoteSpeeds(true);
    if (g_cfg.perf) { if (!g_pf.QuadPart) QueryPerformanceFrequency(&g_pf); QueryPerformanceCounter(&a); }
    GOrig(kScheduler);
    pur_net_chase_flags();
    if (g_cfg.perf) QueryPerformanceCounter(&b);
    __try { Tick(); }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        if (++g_faults <= 5) Log("PUR3 rules: fault");
    }
    RemoteSpeeds(false);
    if (g_cfg.perf) {
        QueryPerformanceCounter(&c);
        const double s = (b.QuadPart - a.QuadPart) * 1000.0 / g_pf.QuadPart, r = (c.QuadPart - b.QuadPart) * 1000.0 / g_pf.QuadPart;
        g_pfSched += s; g_pfTick += r;
        if (s > g_pfSchedMax) g_pfSchedMax = s;
        if (r > g_pfTickMax) g_pfTickMax = r;
        if (++g_pfN >= 640) {
            Log("PUR perf: per scheduler call: AI scheduler %.3f ms (max %.2f), pursuit tick %.3f ms (max %.2f) over %u calls",
                g_pfSched / g_pfN, g_pfSchedMax, g_pfTick / g_pfN, g_pfTickMax, g_pfN);
            g_pfSched = g_pfTick = g_pfSchedMax = g_pfTickMax = 0; g_pfN = 0;
        }
    }
}


// NFS4 High Stakes speed limits (nfshs.exe FUN_0041d600): switch on the HS
// track index (order at nfshs.exe 0x19744c) and the vroad slice, which the
// track converter keeps 1:1 as the PU slice. m/s.
const char* const kHsTracks[19] = { "hills", "germany", "dolphin", "park", "france", "uk", "snowy",
    "gt1", "gt2", "gt3", "hometown", "redrock", "atlantic", "rockypas", "country", "lostcany",
    "aquatica", "summit", "empire" };

float HsLimit(int track, int s) {
    switch (track) {
    case 0: return (s < 0x2a4 && s > 0x7e) ? 13.889f : 22.2224f;
    case 1:
        if (s < 0x274) {
            if (s > 0x189) return 27.778f;
            if (s < 0x147 && s > 0x1a) return 27.778f;
            return 13.889f;
        }
        return 13.889f;
    case 3: case 5: return 22.2224f;
    case 4: return (s > 0xec || s < 9) ? 22.2224f : 13.889f;
    case 2: return 13.889f;
    case 6: return 18.0557f;
    case 7: case 8: case 9: return 111.7575f;
    case 10: return (s < 0x277 && s > 0x1e8) ? 13.4109f : 22.3515f;
    case 12: return 22.3515f;
    case 11:
        if (s < 0x3e9) {
            if (s > 0x316) return 31.2921f;
            if (s > 0xaa) return 29.05695f;
        }
        return 24.58665f;
    case 13: return (s < 0x56f && s > 0x528) ? 13.889f : 22.2224f;
    case 14: return (s < 0x154 && s > 0x127) ? 8.9406f : 22.3515f;
    case 15: case 16: return 22.3515f;
    case 17: return (s < 0x65f && s > 0x60d) ? 13.889f : 22.2224f;
    case 18: return (s < 0x3e9 && s > 400) ? 15.64605f : 20.11635f;
    default: return 20.11635f;
    }
}

int g_hsTrack = -2;          // -2 unknown, -1 not an HS track
char g_hsTrackName[33] = {};

// the track's index in NFS4's table (it was read by the player's own offence detector only: in a second race on another
// track the AI racers had the first one's limits until that ran)
int HsTrack() {
    const char* name = (const char*)(uintptr_t)kTrackName;
    if (strncmp(name, g_hsTrackName, 32) != 0) {
        memcpy(g_hsTrackName, name, 32);
        g_hsTrack = -1;
        for (int i = 0; i < 19; ++i)
            if (_stricmp(name, kHsTracks[i]) == 0) g_hsTrack = i;
        if (g_cfg.log) Log("PUR3 speed limits: track '%s' -> %s", name, g_hsTrack >= 0 ? "NFS4 table" : "stock 22 m/s");
    }
    return g_hsTrack;
}

// Speed limit for an AI racer's offence: NFS4's table on HS tracks, else 22 m/s.
float AiLimit(int car) {
    if (g_cfg.speedLimits && HsTrack() >= 0) return HsLimit(g_hsTrack, Rd<int16_t>(car, 8));
    return 22.0f;
}

// Distance from car to the nearest cop on the road (not waiting in purgatory).
float NearestCop(int car) {
    float d = 1e9f;
    const int nCops = *(const int*)(uintptr_t)kCopCount;
    for (int i = 0; i < nCops && i < CARS_MAX; ++i) {
        const int cop = *(const int*)(uintptr_t)(kCops + 4 * i);
        if (!cop || !Rd<uint8_t>(cop, 0x7F)) continue;
        const int A = AiOf(cop);
        // NET2 client: the cop AI does not run here (its state stays in the purgatory);
        // a cop on the road (+7F) is the host's and counts
        if (!NetPursuit_Client() && (!A || Rd<int>(A, 0x0C) <= 1)) continue;
        const float x = Dist(cop, car);
        if (x < d) d = x;
    }
    int hcs[8];
    for (int h = 0, nh = HumanCops(hcs, 8); h < nh; ++h)
        if (hcs[h] != car) { const float x = Dist(hcs[h], car); if (x < d) d = x; }
    return d;
}

// "Seen" rule: speeding / oncoming lane count only within ai_wanted_m of a cop.
using DetectorFn = void(__thiscall*)(int P);
unsigned g_unseen = 0;

void __fastcall H_Detector(int P, int) {
    const int before = Rd<int>(P, 0x78);
    GOrigThis(kDetector, (uint32_t)P);
    __try {
        const int after = Rd<int>(P, 0x78);
        const int car0 = Rd<int>(P, 4);
        if (car0 && (Rd<uint32_t>(car0, 0x52C) & 0x200)) { if (after != before) Wr<int>(P, 0x78, before); return; }
        if (before == 0 && car0 && ((after == 2 && !g_cfg.oncomingOffence) || (after == 3 && !g_cfg.touchOffence))) {
            Wr<int>(P, 0x78, 0);
            if (g_cfg.log && ++g_unseen <= 20) Log("PUR13 offence %d (%s) ignored", after, after == 2 ? "oncoming lane" : "touched a cop");
            return;
        }
        if (before == 0 && after == 4 && car0) {
            // a hard hit counts only when this car rammed the cop (it was the faster one)
            const int cop = Rd<int>(car0, 0x454);
            const float vc = cop ? Speed(cop) : 0.0f, vp = Speed(car0);
            if (!(vp > 8.0f && vp > vc + 3.0f)) {
                Wr<int>(P, 0x78, 0);
                if (g_cfg.log && ++g_unseen <= 20)
                    Log("PUR13 offence 4 ignored: the cop hit this car (%.0f vs cop %.0f km/h)", (double)(vp * 3.6f), (double)(vc * 3.6f));
                return;
            }
        }
        if (g_cfg.seen && before == 0 && (after == 1 || after == 2)) {
            const int car = Rd<int>(P, 4);
            const float d = car ? NearestCop(car) : 0.0f;
            if (d > g_cfg.aiWantedM) {
                Wr<int>(P, 0x78, 0);
                if (g_cfg.log && ++g_unseen <= 10)
                    Log("PUR13 offence %d not seen (nearest cop %.0f m), ignored", after, (double)d);
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {}
}

float __cdecl H_SpeedLimit() {
    const float stock = GOrigF(kLimitFn);
    __try {
        // speeding is an offence only when a cop sees it (the stock detector checks
        // the human anywhere on the track as soon as any cop is out)
        if (g_cfg.seen) {
            const int pi = *(const int*)(uintptr_t)kPlayerPerp;
            const int car = (pi >= 0 && pi < CARS_MAX) ? *(const int*)(uintptr_t)(kPerps + 4 * pi) : 0;
            if (car && NearestCop(car) > g_cfg.aiWantedM) return 1e6f;
        }
        if (!g_cfg.speedLimits) return stock;
        if (HsTrack() < 0) return stock;
        const int pi = *(const int*)(uintptr_t)kPlayerPerp;
        const int car = (pi >= 0 && pi < CARS_MAX) ? *(const int*)(uintptr_t)(kPerps + 4 * pi) : 0;
        if (!car) return stock;
        return HsLimit(g_hsTrack, Rd<int16_t>(car, 8));
    }
    __except (EXCEPTION_EXECUTE_HANDLER) {
        return stock;
    }
}

} // namespace

void PursuitRules_Configure(const PursuitRulesConfig& cfg) { g_cfg = cfg; }
bool PursuitRules_Wanted() { return g_cfg.enabled; }

int PursuitRules_HumanCop() { return g_installed ? HumanCopCar() : 0; }
int PursuitRules_CopResult() { return g_copResult; }

bool PursuitRules_Held(int carIndex) {
    if (!g_installed || carIndex < 0 || carIndex >= CARS_MAX || !g_perps[carIndex].car) return false;
    const Perp& st = g_perps[carIndex];
    // a car just let go with a ticket stays put at the stop (often boxed in by the cops)
    // for the ticket grace: no AI5 respawn out of it
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    const bool ticketed = st.lastEvent == 2 && tick - st.lastEventTick < (uint32_t)(g_cfg.graceTicketS * 64);
    return st.aiHeld || st.pulling || st.arrested || ticketed;
}

bool PursuitRules_Get(int carIndex, PursuitState* out) {
    if (!out || carIndex < 0 || carIndex >= CARS_MAX || !g_perps[carIndex].car) return false;
    const Perp& st = g_perps[carIndex];
    const uint32_t tick = *(const uint32_t*)(uintptr_t)kSimTick;
    const int P = *(const int*)(uintptr_t)(kAiObjects + 4 * carIndex);
    out->wanted = P && Rd<int>(P, 0x78) != 0;
    out->inPursuit = st.inPursuit;
    out->pullingOver = st.pulling;
    out->arrested = st.arrested;
    out->level = st.level;
    out->tickets = st.tickets;
    out->ticketLimit = TicketLimit();
    out->pullOverLeftS = 0.0f;
    out->meter = st.meter;
    const float ev = st.inPursuit ? (tick - st.lastCopNear) / (g_cfg.evadeS * 64.0f) : 0.0f;
    out->evadeProgress = ev > 1 ? 1 : ev;
    out->lastEvent = st.lastEvent;
    out->lastEventAgoS = st.lastEvent ? (tick - st.lastEventTick) / 64.0f : 1e9f;
    out->eventSeq = st.eventSeq;
    out->pursuitS = st.pursuitTicks / 64.0f;
    return true;
}

bool g_hookLimit = false, g_hookDetector = false;
// web: the hooks are overrides in runtime/pu_pur.c (00406720 from 004150A9, 0040AF60 from 004039A4, 00403990 in the
// perp vtables), which ask the flags below
bool PursuitRules_Install() {
    if (g_installed || !g_cfg.enabled) return g_installed;
    for (int i = 0; i < 6; ++i) {
        memcpy(g_levelRecs[i], (const void*)(uintptr_t)kStockLevel0, 0x34);
        *(int*)(g_levelRecs[i] + 0x00) = g_cfg.levelCops[i];
        *(int*)(g_levelRecs[i] + 0x04) = 0;
    }
    g_hookLimit = g_cfg.speedLimits || g_cfg.seen;
    g_hookDetector = g_cfg.seen;
    g_installed = true;
    Log("PUR3 rules: scheduler call %08X wrapped; ticket meter within %.0f m (%.2f / %.2f / %.2f per s up to "
        "5 / 10 / 15 km/h, drain %.2f), arrest after %d tickets (0 = laps + 1 with lag_back, else ceil(laps / 2)), evade %.0f m / %.0f s, %s, engage %.0f m%s; "
        "speed limits %d, seen %d",
        kSchedCall, (double)g_cfg.meterDist, (double)g_cfg.meterRate5, (double)g_cfg.meterRate10,
        (double)g_cfg.meterRate15, (double)g_cfg.meterDrain,
        g_cfg.arrestTickets, (double)g_cfg.evadeDist, (double)g_cfg.evadeS,
        g_cfg.levels ? "levels escalate" : "one level (max)", (double)g_cfg.engageM,
        g_cfg.wantedFromStart ? ", everyone wanted from the start" : "", (int)g_cfg.speedLimits, (int)g_cfg.seen);
    return true;
}

// ---- web entry points (runtime/pu_pur.c) ----
extern "C" int pur_rules_on(void) { return g_installed; }
extern "C" void pur_rules_scheduler(void) { H_Scheduler(); }
extern "C" int pur_rules_limit_on(void) { return g_installed && g_hookLimit; }
extern "C" float pur_rules_limit(void) { return H_SpeedLimit(); }
extern "C" int pur_rules_detector_on(uint32_t vtable) {
    if (!g_installed || !g_hookDetector) return 0;
    for (uint32_t slot : kDetectorSlots) if (vtable + 8 == slot) return 1;
    return 0;
}
extern "C" void pur_rules_detector(uint32_t P) { H_Detector((int)P, 0); }
// HPNET1 the state packet of runtime/pu_netrace.c: [2] 1 wanted, 2 in pursuit, 4 pulled over, 8 arrested, 10h sent by the
// game that runs the police [3] tickets [4] meter [5] level [6] how far it got away [7] ticket limit [16] last event
// [17] roadblocks so far [18..19] how many events
extern "C" void pur_rules_state_get(int idx, uint8_t* p) {
    PursuitState s;
    if (!g_installed || !NetPursuit_Active() || !PursuitRules_Get(idx, &s)) return;
    p[2] = (uint8_t)((s.wanted ? 1 : 0) | (s.inPursuit ? 2 : 0) | (s.pullingOver ? 4 : 0) | (s.arrested ? 8 : 0) |
                     (pu_net_driving() ? 0x10 : 0));
    p[3] = (uint8_t)(s.tickets > 255 ? 255 : s.tickets);
    p[4] = (uint8_t)(s.meter * 255.0f);
    p[5] = (uint8_t)s.level;
    p[6] = (uint8_t)(s.evadeProgress * 255.0f);
    p[7] = (uint8_t)s.ticketLimit;
    p[16] = (uint8_t)s.lastEvent;
    p[17] = (uint8_t)CopAi_Roadblocks();
    p[18] = (uint8_t)s.eventSeq; p[19] = (uint8_t)(s.eventSeq >> 8);
}
extern "C" void pur_rules_state_set(int idx, const uint8_t* p) {
    if (!g_installed || !NetPursuit_Active() || idx < 0 || idx >= CARS_MAX) return;
    Said& s = g_said[idx];
    s.any = true;
    s.at = *(const uint32_t*)(uintptr_t)kSimTick;
    memcpy(s.p, p, sizeof s.p);
    if (p[2] & 0x10) CopAi_NetRoadblocks(p[1], p[17]);
}
extern "C" int pur_rules_arrested(int idx) {
    return g_installed && idx >= 0 && idx < CARS_MAX && g_perps[idx].car && g_perps[idx].arrested;
}
// how the race before the replay ended for a car (pu_ext.c, the Race Summary): 0 nothing to say, 1 arrested, 2 the police
// player won, 3 lost
extern "C" int pur_rules_end(int idx) {
    if (!g_installed || idx < 0 || idx >= CARS_MAX) return 0;
    if (idx == g_endCop) return g_endResult == 1 ? 2 : g_endResult == 2 ? 3 : 0;
    return (int)(g_endArrested >> idx & 1u);
}
// HP2 the test dump (runtime/pu_probe.c): a car's pursuit state on this PC
extern "C" int pur_rules_probe(int idx, int* wanted, int* tickets, int* limit, float* meter, int* arrested, int* result) {
    PursuitState s;
    if (!g_installed || !PursuitRules_Get(idx, &s)) return 0;
    *wanted = s.wanted; *tickets = s.tickets; *limit = s.ticketLimit; *meter = s.meter; *arrested = s.arrested;
    *result = g_copResult;
    return 1;
}
