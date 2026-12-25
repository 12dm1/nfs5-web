/* GHOST1 (user 2026-12-18): a car put back on the road is a ghost for 3 s, the player's (R, event 5 in 0040F740) and a bot's
 * (the stock 5 s stuck reset, the HS stuck reset, a cop's) alike. A ghost
 *  - takes part in no car-car collision: the pair solve 004980D0 (pu_ext.c) is skipped when either car is a ghost;
 *  - blinks, 6.8 times a second: the car pass 004430A0 treats it as out of view (the sphere test's answer at 00443124), the way the
 *    game skips a car outside the view (the own car in the cockpit view skips that test, so it does not blink there);
 *  - at the end of its 3 s, while its box still overlaps another car's, stays a ghost 0.5 s more, and again.
 * The respawn is 0040F540(car, flag, x) (cdecl; returns at once while car+540 counts): any call that moves the car starts it.
 * Online: every BE car state this game sends for its own car or a bot (pu_net.c) carries the ghost in bit 7 of byte 2 (the
 * stock code leaves bytes 2..3 of the header unset: byte 2 is set to 0 first, PUR-W's siren bits stay bits 0..1); a received
 * one (0048F61E) with LAMP-NET's mark in its byte 3 sets the remote car's ghost for 1 s, renewed by every packet that says so.
 * The car of a player who left an online race is one too, until it is taken off the road (HPNET1, pu_netrace.c pu_netrace_gone).
 *   ?env=GHOST=0 off   GHOST_S=<seconds> (3)   GHOST_LOG=1 (each pair solve skipped)   GHOST_TEST=<s> (test: the player's car is
 *   respawned at that race time)   GHOST_ALL=1 (test: every car is a ghost all race) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cpu.h"
#include "pu_cars.h"

void sub_0040f540_orig(CPU *);
double lm_race_seconds(void);

#define SIMTICK   0x00606AC4u      /* sim steps of this race, 64 a second */
#define MYCAR     0x0065741Cu
#define COMMS     0x00628C70u
#define NET_ON    0x00657404u
#define MORE      32               /* 0.5 s */
#define BLINK_HZ  6.8              /* shown / hidden cycles a second (user: 4 was too slow, x1.7) */
#define REMOTE_HOLD 64             /* a remote ghost without a packet that says so: 1 s */
#define LAMP_MARK 0x04u            /* LAMP-NET (pu_net.c): byte 3 of the car state of a packet from this build */

static int g_on = -1, g_ticks = 192, g_log, g_all;
static double g_test = -1.0;
typedef struct { uint32_t car; int32_t start, until; } Ghost;
static Ghost g_g[CARS_MAX];
static uint32_t g_rcar[CARS_MAX]; static int32_t g_rseen[CARS_MAX]; static uint8_t g_rghost[CARS_MAX];
static int32_t g_last = -1;
static long g_skipped, g_hidden;

static void config(void){
    if (g_on >= 0) return;
    const char *e = getenv("GHOST");
    g_on = !(e && *e == '0');
    if ((e = getenv("GHOST_S")) && atof(e) > 0.0) g_ticks = (int)(atof(e) * 64.0 + 0.5);
    g_log = getenv("GHOST_LOG") != NULL;
    g_all = (e = getenv("GHOST_ALL")) && *e == '1';
    if ((e = getenv("GHOST_TEST")) && *e) g_test = atof(e);
    fprintf(stderr, "[ghost] GHOST1 %s: a respawned car is a ghost %.1f s (+0.5 s while it overlaps a car)%s%s\n", g_on ? "on" : "off",
            g_ticks / 64.0, g_all ? ", TEST: every car a ghost" : "", g_test >= 0 ? ", TEST: the player respawned" : "");
}
static int32_t now(void){
    const int32_t t = (int32_t)MR32(SIMTICK);
    if (t < g_last){ memset(g_g, 0, sizeof g_g); memset(g_rcar, 0, sizeof g_rcar); g_skipped = g_hidden = 0; }   /* a new race */
    g_last = t;
    return t;
}
static int car_ok(uint32_t car){ return car >= 0x10000u && car < GUEST_END - 0x2000u; }
static int car_index(uint32_t car){
    const int n = (int)MR32(CARS_N_CARS);
    for (int i = 0; i < n && i < CARS_MAX; i++) if (MR32(CARS_L_CARS + 4u * (uint32_t)i) == car) return i;
    return -1;
}
static float rf(uint32_t a){ float f; memcpy(&f, g_mem + a, 4); return f; }

/* two cars' boxes on the ground (the car's right +364 and forward +37C rows, 2.1 x 4.8 m and 0.2 m to spare) overlap */
static int boxes_overlap(uint32_t a, uint32_t b){
    const float dx = rf(b + 0x330) - rf(a + 0x330), dy = rf(b + 0x334) - rf(a + 0x334), dz = rf(b + 0x338) - rf(a + 0x338);
    if (fabsf(dy) > 3.0f || dx * dx + dz * dz > 49.0f) return 0;
    float ax[4][2];
    const uint32_t cars[2] = { a, b };
    for (int k = 0; k < 2; k++) for (int r = 0; r < 2; r++){
        const uint32_t row = cars[k] + (r ? 0x37C : 0x364);
        float x = rf(row), z = rf(row + 8), l = sqrtf(x * x + z * z);
        if (!(l > 1e-3f)) return 1;
        ax[k * 2 + r][0] = x / l; ax[k * 2 + r][1] = z / l;
    }
    const float half[2] = { 1.05f + 0.2f, 2.4f + 0.2f };
    for (int i = 0; i < 4; i++){
        const float *L = ax[i];
        float pa = 0, pb = 0;
        for (int r = 0; r < 2; r++){
            pa += half[r] * fabsf(ax[r][0] * L[0] + ax[r][1] * L[1]);
            pb += half[r] * fabsf(ax[2 + r][0] * L[0] + ax[2 + r][1] * L[1]);
        }
        if (fabsf(dx * L[0] + dz * L[1]) > pa + pb) return 0;
    }
    return 1;
}
static int overlaps_any(uint32_t car, int *other){
    const int n = (int)MR32(CARS_N_CARS);
    for (int i = 0; i < n && i < CARS_MAX; i++){
        const uint32_t o = MR32(CARS_L_CARS + 4u * (uint32_t)i);
        if (o == car || !car_ok(o)) continue;
        if (boxes_overlap(car, o)){ *other = i; return 1; }
    }
    return 0;
}

/* the car's local ghost, its end decided here: 0 none, else the slot + 1 */
static int local_ghost(uint32_t car, int32_t t){
    for (int i = 0; i < CARS_MAX; i++){
        Ghost *g = &g_g[i];
        if (g->car != car) continue;
        if (t < g->until) return i + 1;
        int other = -1;
        if (overlaps_any(car, &other)){
            g->until = t + MORE;
            fprintf(stderr, "[ghost] car %d still over car %d at %.2f s: +0.5 s\n", car_index(car), other, t / 64.0);
            return i + 1;
        }
        fprintf(stderr, "[ghost] car %d solid again at %.2f s (a ghost %.2f s)\n", car_index(car), t / 64.0, (t - g->start) / 64.0);
        g->car = 0;
        return 0;
    }
    return 0;
}
static int remote_ghost(uint32_t car, int32_t t){
    for (int i = 0; i < CARS_MAX; i++) if (g_rcar[i] == car) return g_rghost[i] && t - g_rseen[i] < REMOTE_HOLD;
    return 0;
}
int pu_netrace_gone(uint32_t car);
int pu_ghost_on(uint32_t car){
    config();
    if (!g_on || !car_ok(car)) return 0;
    const int32_t t = now();
    return g_all || local_ghost(car, t) || remote_ghost(car, t) || pu_netrace_gone(car);
}
static void ghost_start(uint32_t car, uint32_t from){
    const int32_t t = now();
    int free = -1;
    for (int i = 0; i < CARS_MAX; i++){
        if (g_g[i].car == car){ free = i; break; }
        if (!g_g[i].car && free < 0) free = i;
    }
    if (free < 0) return;
    g_g[free].car = car; g_g[free].start = t; g_g[free].until = t + g_ticks;
    fprintf(stderr, "[ghost] car %d respawned at %.2f s (from %06x): a ghost to %.2f s\n", car_index(car), t / 64.0, from, (t + g_ticks) / 64.0);
}

/* 0040F540(car, flag, x), cdecl: the game's respawn */
void sub_0040f540(CPU *restrict c){
    config();
    const uint32_t car = MR32(c->esp + 4), from = MR32(c->esp);
    /* online, the stuck check of 0040F740 (the call at 40F831: the car's own speed +35C under a limit) on a car another game
     * drives (+DAC; a joiner's copies of the host's bots, which have no speed of their own here) put every bot back each 5 s,
     * 1 .. 3 m, and the next packets took it back: a twitch of every bot on a joiner's screen. That car's own game puts it
     * back when it is stuck. NET_REMOTE_RESET=1: the stock's */
    static int remote_reset = -1;
    if (remote_reset < 0){ const char *e = getenv("NET_REMOTE_RESET"); remote_reset = e && *e == '1'; }
    if (from == 0x0040F836u && !remote_reset && car_ok(car) && MR32(NET_ON) && MR32(car + 0xDACu)){
        static int said;
        if (!said){ said = 1; fprintf(stderr, "[ghost] remote car %d: its stuck reset is its own game's (not here)\n", car_index(car)); }
        POP32(c->eip);   /* the return address; cdecl: the caller pops the arguments, and reads no result */
        return;
    }
    uint8_t was[12];
    const int ok = g_on && car_ok(car);
    if (ok) memcpy(was, g_mem + car + 0x330, 12);
    sub_0040f540_orig(c);
    if (!ok || !memcmp(was, g_mem + car + 0x330, 12)) return;
    /* online, a car another game drives (+DAC: its packets move it; a joiner's copies of the host's bots) is that game's:
     * the stuck reset here moved the joiner's copy of every bot each 5 s and made them all ghosts there (user 2026-12-19
     * check of the online "24 hours"); its ghost comes with its packets (pu_ghost_net) */
    if (MR32(NET_ON) && MR32(car + 0xDACu)){
        static int said;
        if (said < 8){ said++; float p0[3], p1[3]; memcpy(p0, was, 12); memcpy(p1, g_mem + car + 0x330, 12);
            const float dx = p1[0] - p0[0], dy = p1[1] - p0[1], dz = p1[2] - p0[2];
            fprintf(stderr, "[ghost] remote car %d reset here at %.2f s (from %06x, moved %.1f): not a ghost here\n", car_index(car),
                    now() / 64.0, from, sqrtf(dx * dx + dy * dy + dz * dz)); }
        return;
    }
    ghost_start(car, from);
}

/* 004980D0's override (pu_ext.c): 1 = this pair does not collide */
int pu_ghost_pair(uint32_t a, uint32_t b){
    if (!pu_ghost_on(a) && !pu_ghost_on(b)) return 0;
    g_skipped++;
    if (g_log || (g_skipped & 1023) == 1) fprintf(stderr, "[ghost] pair solve skipped: cars %d and %d (%ld so far)\n", car_index(a), car_index(b), g_skipped);
    return 1;
}

/* hook 00443124: al = the sphere test's answer for the car pass's car, esi = its render object, [esi+F4] the car */
void pu_ghost_draw(CPU *c){
    if (!(c->eax & 0xFFu)) return;
    const uint32_t car = MR32(c->esi + 0xF4);
    if (!pu_ghost_on(car)) return;
    const int32_t t = now();
    int32_t start = 0;
    for (int i = 0; i < CARS_MAX; i++) if (g_g[i].car == car) start = g_g[i].start;
    if ((int)((t - start) * (2.0 * BLINK_HZ / 64.0)) & 1){
        c->eax &= ~0xFFu;
        if ((g_hidden++ & 255) == 0) fprintf(stderr, "[ghost] car %d hidden this frame (blink, %ld so far)\n", car_index(car), g_hidden);
    }
}

/* the per-car tick (hook 0041041E, car = [esp]): the ghost's end; the test: the player's car respawned once at GHOST_TEST seconds */
void pu_ghost_tick(CPU *c){
    config();
    if (!g_on) return;
    const uint32_t car = MR32(c->esp), mine = MR32(MYCAR);
    if (car_ok(car)) local_ghost(car, now());       /* the end of a ghost is decided in its own car's step */
    if (g_test < 0.0) return;
    if (mine >= CARS_MAX || car != MR32(CARS_L_RACER + 4u * mine)) return;
    static int32_t done = -1;
    const int32_t t = now();
    if (done >= 0 && t >= done) return;
    if (t < (int32_t)(g_test * 64.0)) { done = -1; return; }
    done = t;
    const uint32_t sp = c->esp;
    MR32(car + 0x540) = 0;
    c->esp -= 4; MR32(c->esp) = 0;
    c->esp -= 4; MR32(c->esp) = 1;
    c->esp -= 4; MR32(c->esp) = car;
    c->esp -= 4; MR32(c->esp) = 0x00FFFFFFu;      /* "from" in the log: the test */
    sub_0040f540(c);
    c->esp = sp;
}

/* ---- online ---- */
/* 0055D4D0 before the send: buf = a BE packet of this game's own car or a bot's */
void pu_ghost_mark(uint32_t buf, uint32_t car){
    config();
    if (!g_on) return;
    MR8(buf + 2) = (uint8_t)((MR8(buf + 2) & 0x7Fu) | (car && pu_ghost_on(car) ? 0x80u : 0u));
}
/* 0048F61E: a received BE packet, msg = [BE][slot][flags][byte 3][car state...] */
void pu_ghost_packet(uint32_t msg){
    config();
    if (!g_on || !msg || MR8(msg) != 0xBE || (MR8(msg + 1) & 0x80u) || !(MR8(msg + 4 + 3) & LAMP_MARK)) return;
    const int slot = MR8(msg + 1);
    const uint32_t comms = MR32(COMMS), head = comms ? MR32(comms + 0x260) : 0;
    int idx = -1, k = 0;
    for (uint32_t p = head ? MR32(head) : 0; p && p != head && k < 16; p = MR32(p), k++){
        const uint32_t pl = MR32(p + 8);
        if (pl && (int)MR32(pl + 0x40) == slot){ idx = (int)MR32(pl + 0x4C); break; }
    }
    if (idx < 0 || idx >= CARS_MAX) return;
    const uint32_t car = MR32(CARS_L_CARS + 4u * (uint32_t)idx);
    if (!car_ok(car)) return;
    const int32_t t = now();
    const uint8_t on = (uint8_t)(MR8(msg + 2) >> 7);
    int i, free = -1;
    for (i = 0; i < CARS_MAX; i++){ if (g_rcar[i] == car) break; if (!g_rcar[i] && free < 0) free = i; }
    if (i == CARS_MAX){ if (free < 0 || !on) return; i = free; g_rcar[i] = car; g_rghost[i] = 0; }
    if (on != g_rghost[i]) fprintf(stderr, "[ghost] remote car %d (slot %d) %s at %.2f s\n", idx, slot, on ? "a ghost" : "solid", t / 64.0);
    g_rghost[i] = on; g_rseen[i] = t;
}
