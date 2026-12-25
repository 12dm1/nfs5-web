/* HP2: a state dump for tests (?env=HPDUMP=<ticks>): what every car is on this PC, so that two PCs of one race can be compared.
 *   [hp] t=<tick> ...       every HPDUMP sim ticks, one line per racer / cop on the road
 *   [hp] B50 car ...        a car's race status changed (0 racing, 1 / 3 out, 2 finished)
 *   [hp] summary ...        the Race Summary's rows when they change (pu_ext.c sub_0042c110)
 *   [hp] build ...          the cars of the race at its first tick: model, name, class, colours
 *   [hp] ci ...             HPDUMP_CI=1: every setup block there, its numbers that are not 0 (offset=value)
 * Off (and free) without the variable.
 * RAMTEST=<tick>:<slice>:<gap>:<km/h in front>:<km/h behind>[:<ticks, 256>]: car 0 is put on the road at that slice, car 1 <gap> slices before it, a
 *   second later once more with these speeds, held on one straight line until they touch: car 0 runs into car 1.  Each PC puts there
 *   the cars it drives; both cars every 2 ticks for 4 s ([ram] lines), to compare a hit between two PCs with one on a single PC.
 *   With 0 km/h they just stand there, one before the other. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "pu_cars.h"

#define SIMTICK 0x00606AC4u

int pur_rules_probe(int idx, int *wanted, int *tickets, int *limit, float *meter, int *arrested, int *result);

static int g_every = -1;
static uint32_t g_last = ~0u;
static int g_b50[CARS_MAX];

static float rf(uint32_t a){ float f; memcpy(&f, g_mem + a, 4); return f; }
static int car_ok(uint32_t car){ return car >= 0x10000u && car < GUEST_END - 0x2000u; }

int pu_probe_on(void){
    if (g_every < 0){ const char *e = getenv("HPDUMP"); g_every = e ? atoi(e) : 0; if (g_every < 0) g_every = 0; }
    return g_every;
}

static void build_dump(void){
    const int n = (int)MR32(CARS_N_CARS);
    fprintf(stderr, "[hp] build: %d cars, own %u, players %u, opponents %u, racers %u, mode %u type %u net %u MODE %u laps %u track '%.20s'\n", n,
            MR32(0x0065741Cu), MR32(0x00658084u), MR32(0x00658088u), MR32(CARS_N_RACERS), MR32(0x006573E8u), MR32(0x006573ECu),
            MR32(0x00657404u), MR32(0x00657408u), MR32(0x006573F0u), (const char *)g_mem + 0x00657444u);
    for (int i = 0; i < n && i < CARS_MAX; i++){
        const uint32_t car = MR32(CARS_L_CARS + 4u * (uint32_t)i);
        if (!car_ok(car)) continue;
        const uint32_t ci = MR32(car + 0x558u);
        fprintf(stderr, "[hp] build car %d: class %02X flags %03X '%.16s' name '%.20s' player '%.16s' id %d colour %08X ext %08X stripe %08X trim %08X extra %08X\n",
                i, MR32(ci + 8u), MR32(car + 0x52Cu), (const char *)g_mem + ci + 0x228u, (const char *)g_mem + ci + 0x534u,
                (const char *)g_mem + ci + 0x17Cu, (int)MR32(ci + 0x574u), MR32(ci + 0x10u), MR32(ci + 0x218u), MR32(ci + 0x21Cu),
                MR32(ci + 0x220u), MR32(ci + 0x224u));
        fprintf(stderr, "[hp] build car %d parts:", i);
        for (uint32_t k = 0; k < 20u; k++) fprintf(stderr, " %d", (int)MR32(ci + 0x28u + 4u * k));
        fprintf(stderr, "\n");
        if (getenv("HPDUMP_CI")){
            char t[6000]; int m = 0;
            for (uint32_t o = 0; o < 0x580u && m < (int)sizeof t - 24; o += 4u) if (MR32(ci + o)) m += snprintf(t + m, sizeof t - (size_t)m, " %X=%X", o, MR32(ci + o));
            fprintf(stderr, "[hp] ci %d:%s\n", i, t);
        }
    }
}

uint32_t gheap_alloc(int heap, uint32_t n, int zero);
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
static void ram_test(CPU *c, uint32_t tick){
    static int on = -1, at, slice, gap, len = 256, held[2]; static float kmh[2], from[2][3], turn[9]; static uint32_t zero;
    if (on < 0){ const char *e = getenv("RAMTEST"); on = e && sscanf(e, "%d:%d:%d:%f:%f:%d", &at, &slice, &gap, &kmh[1], &kmh[0], &len) >= 5; }
    if (!on || (int)tick < at || (int)tick > at + 64 + len) return;
    uint32_t car[2];
    for (int i = 0; i < 2; i++){ car[i] = MR32(CARS_L_CARS + 4u * (uint32_t)i); if (!car_ok(car[i])) return; }
    if ((int)tick == at || (int)tick == at + 64) for (int i = 0; i < 2; i++){
        if (MR32(0x00657404u) && MR32(car[i] + 0xDACu)) continue;
        if (!zero) zero = gheap_alloc(1, 16, 1);
        const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip, a[4] = { car[i], (uint32_t)(slice + (i ? gap : 0)), zero, 1 };
        pu_guest_call(c, 0x0049B090u, 0, a, 4);
        c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
        for (uint32_t k = 0; k < 3u; k++){
            const float v = (int)tick == at ? 0.0f : rf(car[i] + 0x37Cu + 4u * k) * kmh[i] / 3.6f;
            memcpy(g_mem + car[i] + 0x33Cu + 4u * k, &v, 4);
        }
        held[i] = (int)tick != at;
        if (held[i]){                                   /* the line: the direction of the slice behind, for both */
            memcpy(from[i], g_mem + car[i] + 0x330u, 12);
            const uint32_t sl = MR32(MR32(0x00628BC0u) + 12u);
            const float *a0 = (const float *)(g_mem + sl + 0x50u * (uint32_t)slice + 4u), *a1 = (const float *)(g_mem + sl + 0x50u * (uint32_t)(slice + gap) + 4u);
            float f[3] = { a1[0] - a0[0], a1[1] - a0[1], a1[2] - a0[2] };
            const float far = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
            for (int k = 0; k < 3; k++) f[k] /= far;
            const float h = hypotf(f[0], f[2]), r[3] = { f[2] / h, 0.0f, -f[0] / h };
            const float t[9] = { r[0], r[1], r[2], f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0], f[0], f[1], f[2] };
            memcpy(turn, t, sizeof turn);
        }
        fprintf(stderr, "[ram] car %d put at slice %d, tick %u, mass %.0f\n", i, slice + (i ? gap : 0), tick, rf(car[i] + 0x3B0u));
    }
    if ((int)tick > at + 64 && hypotf(rf(car[0] + 0x330u) - rf(car[1] + 0x330u), rf(car[0] + 0x338u) - rf(car[1] + 0x338u)) < 5.2f) held[0] = held[1] = 0;
    for (int i = 0; i < 2; i++) if (held[i]){
        const float s = kmh[i] / 3.6f * (float)((int)tick - at - 64) / 64.0f;
        for (uint32_t k = 0; k < 3u; k++){
            const float q = from[i][k] + turn[6 + k] * s, v = turn[6 + k] * kmh[i] / 3.6f, n = 0.0f;
            if (k != 1u) memcpy(g_mem + car[i] + 0x330u + 4u * k, &q, 4);
            memcpy(g_mem + car[i] + 0x33Cu + 4u * k, &v, 4); memcpy(g_mem + car[i] + 0x348u + 4u * k, &n, 4);
        }
        memcpy(g_mem + car[i] + 0x364u, turn, sizeof turn);
    }
    if ((int)tick < at + 64 || (int)tick > at + 64 + 256 || tick & 1u) return;
    float p[2][3], v[2], w[2];
    for (int i = 0; i < 2; i++){
        memcpy(p[i], g_mem + car[i] + 0x330u, 12);
        v[i] = 3.6f * sqrtf(rf(car[i] + 0x33Cu) * rf(car[i] + 0x33Cu) + rf(car[i] + 0x344u) * rf(car[i] + 0x344u));
        w[i] = 3.6f * 0.01f * hypotf((float)(int16_t)MR16(car[i] + 0x4Au), (float)(int16_t)MR16(car[i] + 0x4Eu));
    }
    fprintf(stderr, "[ram] t %u apart %.2f | car 0 %s v %.1f pkt %.1f at %.1f %.1f | car 1 %s v %.1f pkt %.1f at %.1f %.1f\n", tick, hypotf(p[0][0] - p[1][0], p[0][2] - p[1][2]),
            MR32(car[0] + 0xDACu) ? "remote" : "own", v[0], w[0], p[0][0], p[0][2], MR32(car[1] + 0xDACu) ? "remote" : "own", v[1], w[1], p[1][0], p[1][2]);
}

/* after every sim step (pu_ext.c sub_00414ff0): the state the frame is drawn from */
void pu_probe_tick(CPU *c){
    if (!pu_probe_on()) return;
    const uint32_t tick = MR32(SIMTICK);
    if (tick == g_last) return;
    ram_test(c, tick);
    if (tick < g_last || g_last == ~0u){ for (int i = 0; i < CARS_MAX; i++) g_b50[i] = 0; build_dump(); }
    g_last = tick;
    { static int up; const int now = MR8(0x0060CA70u);          /* 00426A80 / pu_netrace_frame: the Race Summary is on the screen */
      if (now != up) fprintf(stderr, "[hp] summary window %s at tick %u\n", now ? "opened" : "closed", tick);
      up = now; }
    const int n = (int)MR32(CARS_N_CARS);
    for (int i = 0; i < n && i < CARS_MAX; i++){
        const uint32_t car = MR32(CARS_L_CARS + 4u * (uint32_t)i);
        if (!car_ok(car)) continue;
        const int b = (int)MR32(car + 0xB50u);
        if (b != g_b50[i]){
            fprintf(stderr, "[hp] B50 car %d: %d -> %d at tick %u (time B24 %d, finish tick %d, lap %d, progress %.3f)\n", i, g_b50[i], b, tick,
                    (int)MR32(car + 0xB24u), (int)MR32(car + 0xB14u), (int)MR32(car + 0xB20u), rf(car + 0xAF8u));
            g_b50[i] = b;
        }
    }
    if (tick % (uint32_t)g_every) return;
    for (int i = 0; i < n && i < CARS_MAX; i++){
        const uint32_t car = MR32(CARS_L_CARS + 4u * (uint32_t)i);
        if (!car_ok(car)) continue;
        const uint32_t fl = MR32(car + 0x52Cu);
        if (!MR8(car + 0x7Fu) && !(fl & 0x10Du)) continue;
        int wanted = 0, tickets = 0, limit = 0, arrested = 0, result = 0; float meter = 0;
        pur_rules_probe(i, &wanted, &tickets, &limit, &meter, &arrested, &result);
        const float vx = rf(car + 0x33Cu), vy = rf(car + 0x340u), vz = rf(car + 0x344u);
        const float px = (float)(int16_t)MR16(car + 0x4Au) * 0.01f, pz = (float)(int16_t)MR16(car + 0x4Eu) * 0.01f;
        fprintf(stderr, "[hp] t=%u car %d fl %03X dac %u b50 %d pl %d sl %d pos %.1f %.1f | v %.1f pkt %.1f 35C %.1f lat %.2f fwd %.1f | "
                "slip %.2f %.2f %.2f %.2f surf %u | br %u thr %u hb %u gear %d steer %d db8 %d net %02X %02X %02X %02X | w %d t %d/%d m %.2f a %d r %d ecc %X\n",
                tick, i, fl, MR32(car + 0xDACu), (int)MR32(car + 0xB50u), (int)MR32(car + 0xB48u), (int)(int16_t)MR16(car + 8u),
                rf(car + 0x330u), rf(car + 0x338u), sqrtf(vx * vx + vy * vy + vz * vz) * 3.6f, sqrtf(px * px + pz * pz) * 3.6f, rf(car + 0x35Cu) * 3.6f,
                rf(car + 0xD58u), rf(car + 0xD60u) * 3.6f, rf(car + 0x870u), rf(car + 0x934u), rf(car + 0x9F8u), rf(car + 0xABCu),
                MR32(car + 0x844u) & 15u, MR8(car + 0xD80u), MR8(car + 0xD7Fu), MR8(car + 0xD85u), (int)(int8_t)MR8(car + 0xD82u),
                (int)MR32(car + 0xD94u), (int)MR32(car + 0xDB8u), MR8(car + 0x38u), MR8(car + 0x39u), MR8(car + 0x3Au), MR8(car + 0x3Bu),
                wanted, tickets, limit, (double)meter, arrested, result, MR32(car + 0xECCu));
    }
}

/* the Race Summary's table (8 rows of 6 cells of 32 bytes at +4), after its refresh */
void pu_probe_summary(uint32_t table, int highlighted){
    if (!pu_probe_on() || !table) return;
    static char was[8][200];
    for (uint32_t row = 0; row < 8u; row++){
        char t[200]; int n = 0;
        for (uint32_t col = 0; col < 6u; col++) n += snprintf(t + n, sizeof t - (size_t)n, "%s'%.31s'", col ? " " : "", (const char *)g_mem + table + 4u + (row * 6u + col) * 32u);
        if (!strcmp(t, was[row])) continue;
        snprintf(was[row], sizeof was[row], "%s", t);
        fprintf(stderr, "[hp] summary row %u: %s (own place %d, tick %u)\n", row, t, highlighted, MR32(SIMTICK));
    }
}
