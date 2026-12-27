/* DEMO1 (user 2026-12-02, browser only): a new profile is asked once whether to open everything.  Yes = the career is over
 * (year 2000, every evolution trophy won, Factory Driver done), 2,000,000 on the account, and the garage holds the best car of
 * each group, fully tuned, in its first factory colour that is not white with trim package 1 (one stripe, colour slot "trim 1")
 * in white.  Tracks and the single player
 * car list follow the career year by themselves.
 *  - CREATEPLAYERDONE (005107A0) leaves the name screen through 004D23F0(-1) once the new profile is loaded; that call waits
 *    for the answer.  The question is the game's own yes/no window (00513920), polled on the frontend's tick (004D2B80).
 *  - DEMO_MODE=0 turns it off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "decls.h"
uint32_t gheap_alloc(int heap, uint32_t n, int zero);

uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
int pu_wing_part(void);
int opp_similar_full_build(const uint8_t *part_table, int part_count, const char *sim_dir, const uint8_t *rec, int16_t *ids, int cap);

#define SCREENS     0x0065B928u
#define TEXT_ID     30190u   /* not 30101..30111 (PUR-W + LM2 strings, runtime/pu_pur.c) */
#define ALL_CARS    0x006919E8u
#define GARAGE      0x00691DF8u
#define TRN_TABLE   0x00691E58u
#define TRN_COUNT   0x00691E64u
#define TRN_SIZE    0xD40u
#define CASH        0x00691D90u
#define WHITE       0xFFFFFFFFu

/* nfs5.car ids, the order of the garage list */
static const uint16_t CARS[] = {
    80, 105, 112, 121, 168,                             /* Classic: 356 1500, 356 A Speedster, 356 B Super 90, 911 S '67, 550 A */
    128, 124, 126, 141, 209, 213, 169,                  /* Golden: 914 2.0, 911 S 2.4, Carrera RS, 944 Turbo S, 930, 959, 935/78 */
    167, 177, 152, 162, 157, 166, 214, 215, 216, 170 }; /* Modern: Boxster S, 964 C2, 964 T, 996 C, 993 T, 996 T, 928, GT2, GT3, GT1 */

static const char TEXT[] = "Demo mode is available. Do you want to open all cars and tracks for this profile? "
                           "Evolution and Factory Driver will be marked as completed.";
static int g_creating, g_waiting;
static uint32_t g_window;

static int on(void){ static int v = -1; if (v < 0){ const char *e = getenv("DEMO_MODE"); v = !(e && *e == '0'); } return v; }

uint32_t pu_demo_string(uint32_t id){
    static uint32_t t;
    if (id != TEXT_ID) return 0;
    if (!t){ t = gheap_alloc(1, sizeof TEXT, 1); memcpy(g_mem + t, TEXT, sizeof TEXT); }
    return t;
}

static uint32_t vcall(CPU *c, uint32_t obj, uint32_t off, const uint32_t *args, int n){ return pu_guest_call(c, MR32(MR32(obj) + off), obj, args, n); }

static void open_window(CPU *c){
    const uint32_t tag = pu_guest_call(c, 0x004E07B0u, 0, NULL, 0);
    const uint32_t alloc[2] = { 0x104, tag };
    g_window = pu_guest_call(c, 0x0059EFC0u, 0, alloc, 2);
    if (!g_window) return;
    const uint32_t ctor[3] = { TEXT_ID, 0x2BC, 0x2BD };     /* yes, no */
    pu_guest_call(c, 0x00513920u, g_window, ctor, 3);
    vcall(c, g_window, 0x34, NULL, 0);
}

static uint32_t record(int id){
    const uint32_t v = MR32(ALL_CARS), b = v ? MR32(v) : 0, e = v ? MR32(v + 4) : 0;
    for (uint32_t p = b; b && p < e; p += 4){ const uint32_t r = MR32(p); if (r && MR16(r) == id) return r; }
    return 0;
}

static void career_done(void){
    const uint32_t t = MR32(TRN_TABLE), n = MR32(TRN_COUNT);
    int last = -1, won = 0, missions = 0;
    for (uint32_t i = 0; t && n <= 200u && i < n; i++){
        const uint32_t r = t + i * TRN_SIZE, group = MR32(r + 4);
        if (group < 521u || group > 523u) continue;
        const int races = (int16_t)MR16(r + 0x39C);
        for (int k = 0; k < races && k < 14; k++) g_mem[r + 0x3D0 + 0xA4u * (uint32_t)k] = 1;
        if (!MR16(r + 0xD3C)) MR16(r + 0xD3C) = 1;
        if (group == 523u && MR16(r + 0xE4) != 2) last = (int)i;
        won++;
    }
    MR32(CASH) = 2000000;
    MR32(0x005DB764u) = 2000;
    MR32(0x00691B58u) = 2000;
    MR32(0x00691E50u) = 523;
    MR32(0x00691E54u) = 1;
    MR8(0x00691E81u) = 0;
    if (last >= 0) MR32(0x00691E6Cu) = (uint32_t)last;
    const uint32_t m = MR32(0x0069C8CCu), mn = MR32(0x0069C8D0u);
    for (uint32_t i = 0; m && mn <= 64u && i < mn; i++){
        MR16(m + i * 0xF0 + 0xE8) = 1;
        MR32(m + i * 0xF0 + 0x0C) = 0xFFFFFFFFu;       /* the prize car of the era is not given again */
        missions++;
    }
    fprintf(stderr, "[demo] %d trophies, %d missions done\n", won, missions);
}

/* are these cars (ids, by row) the demo mode's garage: most of it, some may have been sold (pu_lastcar.c) */
int pu_demo_garage(const uint32_t *ids, int n){
    int k = 0;
    for (unsigned i = 0; i < sizeof CARS / sizeof *CARS; i++) for (int j = 0; j < n; j++) if (ids[j] == CARS[i]){ k++; break; }
    return k >= 15;
}
static void garage(CPU *c){
    static uint32_t buf;
    if (!buf) buf = gheap_alloc(1, 128, 1);
    for (unsigned i = 0; i < sizeof CARS / sizeof *CARS; i++){
        const uint32_t r = record(CARS[i]);
        if (!r){ fprintf(stderr, "[demo] no car %d\n", CARS[i]); continue; }
        const int colours = (int16_t)MR16(r + 0x3E6), interiors = (int16_t)MR16(r + 0x528);
        uint32_t ext = colours > 0 ? __builtin_bswap32(MR32(r + 0x3EC)) : 0xFFFF0000u;
        for (int k = 1; k < colours && k < 19 && ext == WHITE; k++) ext = __builtin_bswap32(MR32(r + 0x3EC + 16u * (uint32_t)k));
        const uint32_t in = interiors > 0 ? __builtin_bswap32(MR32(r + 0x530)) : 0xFF000000u;
        const uint32_t add[7] = { CARS[i], ext, in, WHITE, WHITE, 1, 0xFFFFFFFFu };
        pu_guest_call(c, 0x00502270u, 0, add, 7);
        const uint32_t v = MR32(GARAGE), end = v ? MR32(v + 4) : 0, obj = end ? MR32(end - 4) : 0;
        int16_t ids[32];
        int n = opp_similar_full_build(g_mem + MR32(0x00628F84u), (int)MR32(0x00628F80u), (const char *)(g_mem + MR32(0x0065B2ACu)), g_mem + r, ids, 31);
        if (CARS[i] == 166 && n > 0 && pu_wing_part() && !getenv("DEMO_NO_LID")){                       /* the 996 Turbo is the first car of a demo profile: with the GT3 lid (user 2026-12-27) */
            int lid = 0;
            for (int k = 0; k < n; k++) lid |= ids[k] == pu_wing_part();
            if (!lid) ids[n++] = (int16_t)pu_wing_part();
            fprintf(stderr, "[demo] the GT3 lid %s\n", lid ? "is one of the parts" : "added");
        }
        if (obj && n > 0){
            memcpy(g_mem + buf, ids, 2 * (size_t)n);
            const uint32_t put[3] = { obj, (uint32_t)n, buf };
            pu_guest_call(c, 0x004ED880u, 0, put, 3);
        }
        fprintf(stderr, "[demo] car %d '%s' colour %08x interior %08x parts %d, in the garage %u\n", CARS[i], (const char *)g_mem + r + 2, ext, in, n,
                v ? (MR32(v + 4) - MR32(v)) / 4 : 0);
    }
}

/* the frontend's tick */
void pu_demo_tick(CPU *c){
    if (!g_window) return;
    const uint32_t ecx = c->ecx, eax = c->eax, edx = c->edx, eip = c->eip;
    if (g_waiting){
        if (vcall(c, g_window, 0x48, NULL, 0) & 0xFF){
            const int yes = (vcall(c, g_window, 0x4C, NULL, 0) & 0xFF) == 1;
            fprintf(stderr, "[demo] answer %s\n", yes ? "yes" : "no");
            g_waiting = 0;
            if (yes){
                career_done();
                garage(c);
                pu_guest_call(c, 0x004F3E40u, 0, NULL, 0);      /* the car lists, with the track lists (004FBC10) */
                pu_guest_call(c, 0x00505570u, 0, NULL, 0);      /* the tournament lists */
                pu_guest_call(c, 0x00510AF0u, 0, NULL, 0);      /* save */
            }
            const uint32_t next = 0xFFFFFFFFu;
            pu_guest_call(c, 0x004D23F0u, MR32(SCREENS), &next, 1);
        }
    } else if (vcall(c, g_window, 0x40, NULL, 0) & 0xFF){
        const uint32_t del = 1;
        vcall(c, g_window, 0x00, &del, 1);
        g_window = 0;
    }
    c->ecx = ecx; c->eax = eax; c->edx = edx; c->eip = eip;
}

void sub_005107a0_orig(CPU *);
void sub_004d23f0_orig(CPU *);
void pu_lastcar_forget(void);
void sub_005107a0(CPU *restrict c){
    char was[40];
    snprintf(was, sizeof was, "%.39s", (const char *)g_mem + 0x00691DC8u);
    g_creating = on() && !g_window; sub_005107a0_orig(c); g_creating = 0;
    if (strncmp(was, (const char *)g_mem + 0x00691DC8u, sizeof was - 1)) pu_lastcar_forget();      /* a new profile under a name of before */
}
void sub_004d23f0(CPU *restrict c){      /* thiscall(screen) */
    if (!g_creating || MR32(c->esp + 4) != 0xFFFFFFFFu){ sub_004d23f0_orig(c); return; }
    g_creating = 0;
    open_window(c);
    if (!g_window){ sub_004d23f0_orig(c); return; }
    g_waiting = 1;
    POP32(c->eip); c->esp += 4;
}
