/* CARS1: more cars per race (runtime/pu_cars.h, docs/findings/CARS1-car-limit.md).
 *
 *   CARLOG=<s>   every <s> simulation seconds: each car's index, kind flags, slice, speed and race place (stderr)
 *   CARCHK=1     with a lift made with CARCHK=1: indexed reads and writes of game tables whose offset is past the
 *                table's extent in the census (tools/car_census.py), and any access to the old place of a moved
 *                table; the report (max offset per instruction) goes to $CARCHK_OUT, default carchk.txt
 */
#include "cpu.h"
#include "pu_cars.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define SIMTICK 0x00606AC4u
void pu_cars_chk_dump(void);

void pu_cars_monitor(void){
    static int every = -1; static uint32_t next;
    if (every < 0){ const char *e = getenv("CARLOG"); every = e && *e ? atoi(e) * 64 : 0; next = 1; }
    if (!every) return;
    const uint32_t tick = MR32(SIMTICK);
    if (!tick || tick < next) return;
    next = tick + (uint32_t)every;
    const int n = (int)MR32(CARS_N_CARS);
    char line[2048]; int o = 0;
    o += snprintf(line + o, sizeof line - o, "[cars] t=%.0f n=%d racers=%d numcars=%d |", tick / 64.0, n,
                  (int)MR32(CARS_N_RACERS), (int)MR32(CARS_NUMCARS));
    for (int i = 0; i < n && i < CARS_MAX && o < (int)sizeof line - 80; i++){
        const uint32_t car = MR32(CARS_L_CARS + 4u * (uint32_t)i);
        if (!car){ o += snprintf(line + o, sizeof line - o, " %d:-", i); continue; }
        const float *v = (const float *)(g_mem + car + 0x33C), *p = (const float *)(g_mem + car + 0x330);
        const double kmh = sqrt((double)v[0] * v[0] + (double)v[1] * v[1] + (double)v[2] * v[2]) * 3.6;
        o += snprintf(line + o, sizeof line - o, " %d:%x/%d/%.0f/p%d", i, MR32(car + 0x52C) & 0xFFFu,
                      (int)(int16_t)MR16(car + 8u), kmh, (int)MR32(car + 0xB48u));
        (void)p;
    }
    fprintf(stderr, "%s\n", line);
    pu_cars_chk_dump();
}

/* ---- CARCHK: bounds census at run time ---- */
#define CHK_SLOTS 65536u
static struct { uint32_t ip, base, gap, maxoff, n; } g_chk[CHK_SLOTS];
static uint32_t g_chk_used;
static const struct { uint32_t lo, hi; } g_old[] = {
#define CARS_OLD(n, o, ol, a, al) { o, o + ol },
    CARS_MOVES(CARS_OLD)
#undef CARS_OLD
};
static void chk_record(uint32_t ip, uint32_t base, uint32_t gap, uint32_t off){
    uint32_t h = (ip * 2654435761u) & (CHK_SLOTS - 1);
    for (uint32_t k = 0; k < CHK_SLOTS; k++, h = (h + 1) & (CHK_SLOTS - 1)){
        if (g_chk[h].ip == ip){ g_chk[h].n++; if (off > g_chk[h].maxoff) g_chk[h].maxoff = off; return; }
        if (!g_chk[h].ip){ g_chk[h].ip = ip; g_chk[h].base = base; g_chk[h].gap = gap; g_chk[h].maxoff = off; g_chk[h].n = 1; g_chk_used++; return; }
    }
}
static uint64_t g_chk_calls;
uint32_t chk_ea(uint32_t ea, uint32_t base, uint32_t gap, uint32_t ip){
    g_chk_calls++;
    const uint32_t off = ea - base;
    if (off >= gap) chk_record(ip, base, gap, off);
    for (unsigned i = 0; i < sizeof g_old / sizeof g_old[0]; i++)
        if (ea >= g_old[i].lo && ea < g_old[i].hi) chk_record(ip | 0x80000000u, g_old[i].lo, 0, ea - g_old[i].lo);
    return ea;
}
void pu_cars_chk_dump(void){
    if (getenv("CARCHKDBG")) fprintf(stderr, "[carchk] calls %llu used %u\n", (unsigned long long)g_chk_calls, g_chk_used);
    if (!g_chk_calls) return;               /* not a CARCHK lift */
    const char *p = getenv("CARCHK_OUT"); if (!p || !*p) p = "carchk.txt";
    FILE *f = fopen(p, "w"); if (!f){ fprintf(stderr, "[carchk] cannot write %s\n", p); return; }
    fprintf(f, "# %llu checks, %u instructions out of extent\n", (unsigned long long)g_chk_calls, g_chk_used);
    for (uint32_t h = 0; h < CHK_SLOTS; h++) if (g_chk[h].ip)
        fprintf(f, "%s %08x base %08x gap %x maxoff %x n %u\n", g_chk[h].ip & 0x80000000u ? "OLD" : "IDX",
                g_chk[h].ip & 0x7FFFFFFFu, g_chk[h].base, g_chk[h].gap, g_chk[h].maxoff, g_chk[h].n);
    fclose(f);
}

/* ---- the race setup block: reset and replay copies (pu_hooks.c) ---- */
_Static_assert(CARS_INFO_OLD + CARS_INFO_OLDN * CARS_INFO_STRIDE == CARS_SETUP + CARS_SETUP_LEN, "carInfo ends the setup block");
_Static_assert(CARS_INFO_X + (CARS_MAX - CARS_INFO_OLDN) * CARS_INFO_STRIDE <= CARS_REGION_END, "shadow fits");
/* CARS2: cars and smackables (signs, cones: NUMSMACKABLES 65807C) share the engine's object ids (0040F160, counter 5E8BD0:
 * cars first, then the smackables; descriptions 628FC0, pointers 5E8C24; 004A1280 reads table[(id & 0x7F) - numcars]).  Stock
 * holds 128; the converter keeps at most 119 on a track (128 - 9 cars), so 16 racers on Empire City or Snowy Ridge overran it.
 * TRAFFIC2 (2026-12-03): the two tables moved to 256 entries and the mask is 0xFF (pu_cars.h, patches/exe_v35.txt), so 32 cars
 * and 119 objects fit.  Hook 00414E1C, right after 004A17F0 counted them and before 004110A0 builds the race's objects: past
 * CARS_OBJECTS the last ones are not created. */
void pu_cars_smack_cap(void){
    const int32_t cars = (int32_t)MR32(CARS_NUMCARS), smack = (int32_t)MR32(CARS_NUMSMACK);
    const int32_t cap = (int32_t)CARS_OBJECTS - (cars > 9 ? cars : 9);
    fprintf(stderr, "[cars] race: %d cars (1 + %d opponents, the rest cops and traffic), %d roadside objects\n",
            cars, (int)MR32(CARS_NUMCARS + 8u), smack);
    if (smack <= cap) return;
    MR32(CARS_NUMSMACK) = (uint32_t)(cap > 0 ? cap : 0);
    fprintf(stderr, "[cars] roadside objects %d -> %d: %d cars share the object ids (%u)\n", smack, cap, cars, CARS_OBJECTS);
}

/* TRAFFIC2: a car sent to purgatory (0040DE10: traffic far from the player, a cop off the chase) waits
 * (rand16 x table[traffic count] >> 16) + 1 ticks, x5 for any car but the buses, counted down from tick 960 (0040E140)
 * before the gate 0040E060 lets it back on the road.  The stock table 5CC4A0 has 12 entries (25 .. 1200, more cars =
 * longer waits); 12 and 13 read 255.0 floats and 15 a 5 of the next table, so 15 traffic cars all came out at once at
 * 15 s, next to the player at the start, and cops came back at once too.  Twice the cars keep the stock wait of half as
 * many (light 5 -> stock 2, medium 10 -> 5, heavy 15 -> 7; career 4/8/16 -> 2/4/8): each car comes and goes as in
 * stock, there are twice as many.  `TRAF_WAIT=stock` keeps the stock entries (by count, 11 and up the last). */
void pu_cars_tables_init(void){
    const uint32_t old = CARS_TRAF_WAIT_OLD, n_old = 12u, n = CARS_TRAF_WAIT_LEN / 4u;
    const char *e = getenv("TRAF_WAIT");
    const int stock = e && !strcmp(e, "stock");
    for (uint32_t i = 0; i < n; i++){
        uint32_t k = stock ? i : i / 2u;
        if (k > n_old - 1u) k = n_old - 1u;
        MR32(CARS_TRAF_WAIT + 4u * i) = MR32(old + 4u * k);
    }
}

void pu_cars_setup_hook(uint32_t ip){
    const uint32_t lo = CARS_INFO_OLDN * CARS_INFO_STRIDE, all = CARS_MAX * CARS_INFO_STRIDE;
    uint8_t *info = g_mem + CARS_INFO, *rep = g_mem + CARS_REPLAY + (CARS_INFO_OLD - CARS_SETUP), *x = g_mem + CARS_INFO_X;
    switch (ip){
    case 0x4B4DBBu: case 0x4B6AC3u:                 /* after memset(6573E8, 0, 0x3E24) */
        memset(info, 0, all); break;
    case 0x413E8Bu: case 0x414002u: case 0x414699u: /* after setup -> replay buffer */
        memcpy(rep, info, lo); memcpy(x, info + lo, all - lo); break;
    case 0x413DD1u:                                 /* after replay buffer -> setup */
        memcpy(info, rep, lo); memcpy(info + lo, x, all - lo); break;
    }
}

/* CARS2: 00435460, cdecl(int *gap, uint8_t *fast): at the player's lap line (004277D0 from 00416310) the largest time gap
 * between the player and another racer, for the lap commentary, and whether the player is faster than 13.39.  The game
 * keeps one gap per racer in a 12-slot stack array (ebp-30h; slots 8..11 share its other locals): with 13+ racers slots 12
 * and up overwrote the saved ebp and the arguments, and the result went through a wrong pointer ("memory access out of
 * bounds" as the player crossed the line near the front: Dolphin Cove, 16 racers, 2026-11-24).  The same steps for any
 * number of racers. */
#define RACER_PLAYER 0x0065741Cu
void sub_00435460(CPU *restrict c){
    const uint32_t out_gap = MR32(c->esp + 4), out_fast = MR32(c->esp + 8);
    int n = (int)MR32(CARS_N_RACERS);
    if (n > CARS_MAX) n = CARS_MAX;
    const uint32_t me_i = MR32(RACER_PLAYER), me = MR32(CARS_L_RACER + 4u * me_i);
    float k_half, k_fast;
    memcpy(&k_half, g_mem + 0x005B23F0u, 4); memcpy(&k_fast, g_mem + 0x005B2DF8u, 4);
    const int32_t my_dist = (int32_t)MR32(me + 0xB54);
    float my_speed; memcpy(&my_speed, g_mem + me + 0x35C, 4);
    int32_t best = -10000;
    for (int i = 0; i < n; i++){
        const uint32_t car = MR32(CARS_L_RACER + 4u * (uint32_t)i);
        const int32_t d = (int32_t)MR32(car + 0xB54) - my_dist;
        float speed; memcpy(&speed, g_mem + car + 0x35C, 4);
        /* ahead: the player's speed, at least half the other's; behind: the other's, at least half the player's */
        const double v = d > 0 ? ((double)my_speed > (double)speed * k_half ? (double)my_speed : (double)speed * k_half)
                               : ((double)speed > (double)my_speed * k_half ? (double)speed : (double)my_speed * k_half);
        int32_t g = 0;
        if ((double)my_speed > (double)k_fast && d != 0){
            const float q = (float)((double)(int32_t)((uint32_t)d << 6) / v);
            g = (int32_t)x86_cvt_i32(x87_round(c->fcw, (double)q));
        }
        g /= 64;                                    /* cdq; and edx,3Fh; add; sar 6: toward zero */
        if ((uint32_t)i != me_i && g > best) best = g;
    }
    MR32(out_gap) = (uint32_t)best;
    g_mem[out_fast] = (double)my_speed > (double)k_fast;
    static int logs = -1;
    if (logs < 0) logs = getenv("CARLOG") ? 8 : 0;
    if (logs > 0){ logs--; fprintf(stderr, "[cars] lap line: %d racers, largest gap %d, fast %d\n", n, best, g_mem[out_fast]); }
    POP32(c->eip);
}

/* ERR6: "Cop 356B German" killed the game while a race loaded, for everyone in the room (docs/findings/ERR6-damaged-game-memory.md).
 * Its list of texture pages, the stock cop356_german.tpg, gives pages 8 and 9 (the driver's suit and head) as 32x32 and 64x64,
 * the pages 8 and 9 of the cars with 11 pages; the pictures drawn into them are 128x128, and the game does not look: the heap
 * behind the page was overwritten.  The five other police cars, 9 pages too, have 128x128 in 1555 there: the same here.
 * Two readers: 00442790 (the car is loaded) at 00442A7F and 00442D50 (its pages are drawn again) at 00442F83, both after width,
 * height and bpp are in their locals; edi = the page, from 1. */
void pu_cop_pages(CPU *c, int again){
    const uint32_t pages = c->ebp - (again ? 0x14u : 0x18u), w = c->ebp - (again ? 0x0Cu : 0x20u), h = c->ebp - (again ? 0x18u : 0x2Cu), bpp = c->ebp - (again ? 0x08u : 0x14u);
    if (MR32(pages) != 9 || (c->edi != 8 && c->edi != 9) || MR32(w) >= 128) return;
    static int said; if (!said++) fprintf(stderr, "[cars] texture page %u of a police car: %ux%u -> 128x128\n", c->edi, MR32(w), MR32(h));
    MR32(w) = 128; MR32(h) = 128; MR32(bpp) = 1555;
}

/* ERR6, for the crash reports: which cars a race loads, told before the first of them is read.  The page keeps the line (web/src/gamestate.ts):
 * kind = 006573E8 (0 a quick race, 3 online, 4 the Evolution, 9 Factory Driver; all of them: pu_online.c), mode = 00657408 (the MODE combo), own = this player's car:
 * its model file and its number in the car list; then the other cars' model files */
#define RACE_KIND 0x006573E8u
#define RACE_MODE 0x00657408u
#define RACE_OWN  0x0065741Cu
#define INFO_FILE 0x228u
void sub_00411130_orig(CPU *);
void sub_00411130(CPU *restrict c){              /* makes the race's car objects and loads their models */
    const uint32_t n = MR32(CARS_NUMCARS), own = MR32(RACE_OWN);
    char line[400]; int o = snprintf(line, sizeof line, "[race] kind %u mode %u cars %u own ", MR32(RACE_KIND), MR32(RACE_MODE), n);
    if (own < CARS_MAX) o += snprintf(line + o, sizeof line - o, "%.15s no %u with", (const char *)g_mem + CARS_INFO + own * CARS_INFO_STRIDE + INFO_FILE, MR32(CARS_INFO + own * CARS_INFO_STRIDE));
    for (uint32_t i = 0; i < n && i < CARS_MAX && o < (int)sizeof line - 20; i++)
        if (i != own) o += snprintf(line + o, sizeof line - o, " %.15s", (const char *)g_mem + CARS_INFO + i * CARS_INFO_STRIDE + INFO_FILE);
    fprintf(stderr, "%s\n", line);
    sub_00411130_orig(c);
}

/* ERR6 B: a player's game died four times in a row when a car's damage was drawn (docs/findings/ERR6-damaged-game-memory.md).
 * 00448010 (this = the list {count, entries of 12 bytes: page, ...}, pages, damage levels; ret 8) takes each page's picture (page +18h -> +8 ->
 * +14h), lays a window over it (005345A0) and draws the damage there.  005345A0 does not look whether the window was made: with the picture gone or its
 * size spoilt the next step reads at -0Eh.  Here each page is looked at first; one that would break is left as it is (the car keeps the damage it
 * showed), the others are drawn, and the page (web/src/errtrace.ts) sends what was wrong with it. */
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
int pu_guest_readable(uint32_t a);
#define guest_call pu_guest_call
#define guest_readable pu_guest_readable
static const char *page_broken(CPU *c, uint32_t list, uint32_t pages, uint32_t page, uint32_t *tex, uint32_t *pic){
    *tex = *pic = 0;
    const uint32_t car = list - 0x98u;           /* the list lies in the car's texture object: +78h, +7Ch = its pages' begin and end */
    if (page > 255u || (MR32(car + 0x78u) == pages && page >= (MR32(car + 0x7Cu) - pages) / 0x34u)) return "no such page";
    const uint32_t pg = pages + page * 0x34u, holder = MR32(pg + 0x18u), clean = MR32(pg + 0x10u);
    if (!holder || !guest_readable(holder)) return "no texture object";
    *tex = MR32(holder + 8u);
    if (!*tex || !guest_readable(*tex)) return "no texture";
    *pic = MR32(*tex + 0x14u);
    if (!*pic || !guest_readable(*pic)) return "no picture";
    const uint32_t w = MR16(*pic + 4u), h = MR16(*pic + 6u);
    if (!w || !h || w > 2048u || h > 2048u || !guest_readable(*pic + 0x10u + w * h)) return "a wrong size";
    if (clean && (!guest_readable(clean) || !MR32(clean + 0x28u) || !guest_readable(MR32(clean + 0x28u)))) return "no clean copy";
    const uint32_t a[4] = { w, h, MR8(0x005DE890u + (MR32(*pic) & 0x7Fu)), 0x10u };      /* as 005345A0 asks for its window */
    const uint32_t win = guest_call(c, 0x00535950u, 0, a, 4);
    if (!win) return "no memory for the window";
    guest_call(c, 0x00533F80u, 0, &win, 1);
    return NULL;
}
void sub_00448010_orig(CPU *);
void sub_00448010(CPU *restrict c){
    const uint32_t list = c->ecx, pages = MR32(c->esp + 4u), levels = MR32(c->esp + 8u), n = MR32(list), ent = MR32(list + 4u);
    uint32_t bad = 0;
    for (uint32_t i = 0; i < n && i < 32u; i++){
        uint32_t tex, pic; const char *why = page_broken(c, list, pages, MR32(ent + 12u * i), &tex, &pic);
        if (!why) continue;
        bad |= 1u << i;
        static int said; if (said++ >= 4) continue;
        const uint32_t car = MR32(list - 0x98u + 0xF4u), info = car && guest_readable(car) ? MR32(car + 0x558u) : 0u;
        char line[420]; int o = snprintf(line, sizeof line, "[guard] damage not drawn: %s, page %u of %u, car %.15s, texture %08x", why, MR32(ent + 12u * i),
            (MR32(list - 0x98u + 0x7Cu) - pages) / 0x34u, info && guest_readable(info) ? (const char *)g_mem + info + INFO_FILE : "?", tex);
        if (tex && guest_readable(tex)) for (uint32_t k = 0; k < 0x30u; k += 4u) o += snprintf(line + o, sizeof line - o, " %x", MR32(tex + k));
        o += snprintf(line + o, sizeof line - o, ", picture %08x", pic);
        if (pic && guest_readable(pic)) for (uint32_t k = 0; k < 0x10u; k += 4u) o += snprintf(line + o, sizeof line - o, " %x", MR32(pic + k));
        fprintf(stderr, "%s\n", line);
    }
    c->ecx = list;
    if (!bad){ sub_00448010_orig(c); return; }
    for (uint32_t i = 0; i < n && i < 32u; i++) if (!(bad >> i & 1u)){       /* the good ones one by one, through here again */
        const uint32_t a[2] = { pages, levels };
        MR32(list) = 1u; MR32(list + 4u) = ent + 12u * i;
        guest_call(c, 0x00448010u, list, a, 2);
    }
    MR32(list) = n; MR32(list + 4u) = ent;
    POP32(c->eip); c->esp += 8u;
}
