/* LASTCAR (user 2026-12-27): the car for a race outside career is the one the player had last, not the list's first row ('50 356)
 * after every start of the menus.  One car for quick race, knockouts, hot pursuit, 24 hours and online; kept per profile in
 * SaveData\lastcar.txt (it travels with a cloud save), one line each: profile, car id, which one of the garage (-1: a car of the
 * list), colour.
 *  - The choice is a row of "zMergedList.Car" (the garage, then the stock cars) in memory of the frontend, which is made anew after
 *    every race; 004F3E40 builds the lists again at every change of the race type, the menu command "quick race" (00510C98) and the
 *    page of a new room (0050935D) pick row 0, a loaded profile brings a row of its own (004BC49B).  After all of them the row is
 *    put back; a row that comes from anywhere else (the list, its arrows) is the player's choice.
 *  - The lists differ (single player: what the career shop has had; online: everything).  A car that is not there gives way to the
 *    nearest one by the index of "similar opponents" (stock cars, runtime/ext/opp_similar.cpp), and stays the last car until the
 *    player picks another: a GT1 of the online game is the GT1 again there.
 *  - Nothing kept yet: a profile of the demo mode (runtime/pu_demo.c) has its tuned 996 Turbo with the GT3 lid, anybody else a stock
 *    993 Turbo.
 *  - Career's garage has a row of its own under the same list (OwnedCars.Car): what is put there here is taken back for career.
 *  - In career a car just bought becomes the car of that row (user 2026-12-28): the game left the old one there, and the next
 *    tournament answered "Your car does not meet the restrictions" although the right one stood in the garage.
 * LAST_CAR=0 turns it off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "cpu.h"
#include "decls.h"

uint32_t gheap_alloc(int heap, uint32_t n, int zero);
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
uint32_t pu_fe_accessor(CPU *c, const char *name, uint32_t rtti);
int fileio_resolve_save_w(const char *win, char *out, size_t outsz);
float opp_similar_rec_index(const uint8_t *part_table, int part_count, const char *sim_dir, const uint8_t *rec, const uint32_t *parts, int count, int stock);
int pu_demo_garage(const uint32_t *ids, int n);
int pu_wing_part(void);

#define PLAYER_NAME 0x00691DC8u
#define ALL_CARS    0x006919E8u     /* -> vector of every nfs5.car record */
#define STOCK_LIST  0x006919ECu     /* -> vector of the records in the list, behind the garage */
#define RTTI_MERGED 0x005D9468u
#define RTTI_COLOUR 0x005D7240u
#define CUSTOM      0x00691D98u     /* the profile's 8 own colours, 0 = none */
#define ID_996T 166
#define ID_993T 157
#define PROFILES 64

typedef struct { char name[40]; int id, own; uint32_t argb; } Car;       /* id 0: nothing kept */
static Car g_all[PROFILES]; static int g_n, g_read;
static char g_name[40]; static Car *g_last;      /* the profile in use */
static int g_restore = 1, g_sub;                 /* the row is to be put back; it is a stand-in, not the player's choice */
static int g_row, g_count, g_colour_due;
static uint32_t g_colour_want;
static int g_again;                              /* the list has other cars: the same row is another one */
static int g_busy;                               /* the row is being put back */
static int g_save;                               /* the profile has a new part: it is to be saved */
static int g_dirty; static double g_dirty_t;
static int g_own_put = -1, g_own_was;            /* OwnedCars.Car: the row put there, the one before it */

static double now_s(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static int on(void){ static int v = -1; if (v < 0){ const char *e = getenv("LAST_CAR"); v = !(e && *e == '0'); } return v; }
static uint32_t vcall(CPU *c, uint32_t obj, uint32_t off, const uint32_t *a, int n){ return pu_guest_call(c, MR32(MR32(obj) + off), obj, a, n); }

/* ---- the file ---- */
static int file_path(char *out, size_t n){
    char win[300];
    const uint32_t dir = MR32(0x0065B360u);
    if (!dir) return 0;
    snprintf(win, sizeof win, "%.200slastcar.txt", (const char *)g_mem + dir);
    out[0] = 0; fileio_resolve_save_w(win, out, n);
    return out[0] != 0;
}
static void file_read(void){
    char path[1024], line[160];
    if (g_read || !file_path(path, sizeof path)) return;
    g_read = 1;
    FILE *f = fopen(path, "rb");
    if (!f) return;
    while (g_n < PROFILES && fgets(line, sizeof line, f)){
        Car e = { 0 };
        char *tab = strchr(line, '\t');
        if (!tab || tab == line || tab - line >= (long)sizeof e.name) continue;
        memcpy(e.name, line, (size_t)(tab - line));
        if (sscanf(tab + 1, "%d\t%d\t%x", &e.id, &e.own, &e.argb) == 3 && e.id > 0 && e.id < 65536) g_all[g_n++] = e;
    }
    fclose(f);
}
static void file_write(void){
    char path[1024];
    g_dirty = 0;
    if (!file_path(path, sizeof path)) return;
    FILE *f = fopen(path, "wb");
    if (!f){ fprintf(stderr, "[lastcar] cannot write %s\n", path); return; }
    for (int i = 0; i < g_n; i++) if (g_all[i].id) fprintf(f, "%s\t%d\t%d\t%08x\n", g_all[i].name, g_all[i].id, g_all[i].own, g_all[i].argb);
    fclose(f);
}
static Car *entry(const char *name){
    for (int i = 0; i < g_n; i++) if (!strcmp(g_all[i].name, name)) return &g_all[i];
    if (g_n == PROFILES){ memmove(g_all, g_all + 1, sizeof g_all - sizeof g_all[0]); g_n--; }
    Car *e = &g_all[g_n++];
    memset(e, 0, sizeof *e); snprintf(e->name, sizeof e->name, "%s", name);
    return e;
}
/* the race starts, the menus are gone after it */
void pu_lastcar_flush(void){ if (g_dirty) file_write(); }
/* a new profile under a name that was used before (pu_demo.c 005107A0) */
void pu_lastcar_forget(void){
    char name[40];
    if (!on()) return;
    file_read();
    snprintf(name, sizeof name, "%.39s", (const char *)g_mem + PLAYER_NAME);
    for (int i = 0; i < g_n; i++) if (g_all[i].id && !strcmp(g_all[i].name, name)){ g_all[i].id = 0; g_dirty = 1; g_dirty_t = now_s(); }
    g_restore = 1;
}

/* ---- the list ---- */
typedef struct { uint32_t acc, own, own_first, gen_first; int n_own, n_gen; } List;
static int list_get(CPU *c, List *l, int count){
    l->acc = pu_fe_accessor(c, "zMergedList.Car", RTTI_MERGED);
    if (!l->acc || !MR32(STOCK_LIST)) return 0;
    l->own = MR32(l->acc + 0x28u);
    if (count) vcall(c, l->acc, 0x08, NULL, 0);                               /* counts both lists again */
    const uint32_t v = l->own ? pu_guest_call(c, MR32(l->own + 0x2Cu), 0, NULL, 0) : 0, g = MR32(STOCK_LIST);
    l->own_first = v ? MR32(v) : 0; l->n_own = l->own_first ? (int)(MR32(v + 4u) - l->own_first) / 4 : 0;
    l->gen_first = MR32(g); l->n_gen = l->gen_first ? (int)(MR32(g + 4u) - l->gen_first) / 4 : 0;
    return l->n_own >= 0 && l->n_gen >= 0 && l->n_own + l->n_gen > 0;
}
/* the car's record of a row (a garage car has its own copy at +4) */
static uint32_t row_rec(const List *l, int row){
    if (row < 0 || row >= l->n_own + l->n_gen) return 0;
    if (row >= l->n_own) return MR32(l->gen_first + 4u * (uint32_t)(row - l->n_own));
    const uint32_t o = MR32(l->own_first + 4u * (uint32_t)row);
    return o ? o + 4u : 0;
}
static int row_id(const List *l, int row){ const uint32_t r = row_rec(l, row); return r ? MR16(r) : 0; }
static int here(CPU *c, int id){ const uint32_t a = (uint32_t)id; return (pu_guest_call(c, 0x004F4450u, 0, &a, 1) & 0xFFu) != 0; }
/* which one of the garage's cars of its kind a row is, -1: a car of the list.  Counted in the whole garage: an online room's rule
 * (pu_carrule.c) may leave a part of it in the list */
static int row_own(const List *l, int row){
    if (row < 0 || row >= l->n_own) return -1;
    const uint32_t car = MR32(l->own_first + 4u * (uint32_t)row), v = MR32(0x00691DFCu);
    int k = 0;
    for (uint32_t p = v ? MR32(v) : 0; p && p < MR32(v + 4u) && MR32(p) != car; p += 4u) k += MR32(p) && MR16(MR32(p) + 4u) == row_id(l, row);
    return k;
}
static uint32_t record(int id){
    const uint32_t v = MR32(ALL_CARS), b = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0;
    for (uint32_t p = b; b && p < e; p += 4u){ const uint32_t r = MR32(p); if (r && MR16(r) == id) return r; }
    return 0;
}
static float strength(uint32_t rec){
    return opp_similar_rec_index(g_mem + MR32(0x00628F84u), (int)MR32(0x00628F80u), (const char *)(g_mem + MR32(0x0065B2ACu)), g_mem + rec, NULL, 0, 1);
}
/* the row of a car: itself, else the nearest there is */
static int row_for(CPU *c, const List *l, int id, int own, const char **how){
    const int n = l->n_own + l->n_gen;
    int mine = -1;
    *how = "";
    for (int i = 0; i < l->n_own; i++) if (row_id(l, i) == id && (mine < 0 || row_own(l, i) == own)) mine = i;
    if (own >= 0 && mine >= 0 && here(c, id)) return mine;
    for (int i = l->n_own; i < n; i++) if (row_id(l, i) == id && here(c, id)) return i;
    if (mine >= 0 && here(c, id)) return mine;
    const uint32_t want = record(id);
    if (!want) return -1;
    const float ix = strength(want);
    const int kind = (int16_t)MR16(want + 0x1F4u);
    int best = -1; float off = 1e9f;
    for (int i = l->n_own; i < n; i++){
        const uint32_t r = row_rec(l, i);
        if (!r || ((int16_t)MR16(r + 0x1F4u) != 0 && (int16_t)MR16(r + 0x1F4u) != kind) || !here(c, MR16(r))) continue;
        const float d = fabsf(strength(r) - ix);
        if (d < off){ off = d; best = i; }
    }
    *how = ", the nearest to it";
    return best;
}

/* ---- the colour box (GenericCar.Colour): the factory colours, one mixed colour, the profile's own ones; +2C the colour ---- */
static uint32_t colour_box(CPU *c){ return pu_fe_accessor(c, "GenericCar.Colour", RTTI_COLOUR); }
static void colour_set(CPU *c, uint32_t rec, uint32_t argb){
    const uint32_t box = colour_box(c);
    if (!box || !rec || !argb || MR32(box + 0x2Cu) == argb) return;
    const int nf = (int16_t)MR16(rec + 0x3E6u);
    int row = -1, k = 0;
    for (int i = 0; i < nf && i < 19 && row < 0; i++) if (__builtin_bswap32(MR32(rec + 0x3ECu + 16u * (uint32_t)i)) == argb) row = i;
    for (uint32_t i = 0; i < 8u && row < 0; i++) if (MR32(CUSTOM + 4u * i)){ if (MR32(CUSTOM + 4u * i) == argb) row = nf + 1 + k; k++; }
    if (row >= 0){ const uint32_t a = (uint32_t)row; vcall(c, box, 0x2C, &a, 1); }
    if (MR32(box + 0x2Cu) != argb){ const uint32_t a = (uint32_t)nf; MR32(box + 0x2Cu) = argb; pu_guest_call(c, 0x004BC240u, box, &a, 1); }
}

/* ---- a demo profile that was made before this: its 996 Turbo gets the lid once ---- */
static void demo_lid(CPU *c, const List *l, int row){
    static uint32_t buf;
    const uint32_t car = row >= 0 && row < l->n_own ? MR32(l->own_first + 4u * (uint32_t)row) : 0, v = car ? MR32(car + 0x758u) : 0;
    if (!v || !pu_wing_part()) return;
    for (uint32_t p = MR32(v); p < MR32(v + 4u); p += 4u) if (MR16(MR32(p)) == pu_wing_part()) return;
    if (!buf) buf = gheap_alloc(1, 8, 1);
    MR16(buf) = (uint16_t)pu_wing_part();
    const uint32_t a[3] = { car, 1, buf };
    pu_guest_call(c, 0x004ED880u, 0, a, 3);
    g_save = 1;                                                               /* on the tick: this can be in the middle of a load */
    fprintf(stderr, "[lastcar] the 996 Turbo of the demo garage has the GT3 lid now\n");
}

static int race_type(CPU *c){                 /* 0 quick, 1 quick knockout, 2 knockout, 3 network, 4.. career, Factory Driver */
    const uint32_t name = 0x005CD698u, a = MR32(0x0065B3A8u) ? pu_guest_call(c, 0x004B7AB0u, 0, &name, 1) : 0;
    return a ? (int)MR32(a + 0x18u) : -1;
}
static int put_back(CPU *c){
    List l;
    if (!g_last || !list_get(c, &l, 1)) return 0;
    const int kept = g_last->id != 0;
    int id = g_last->id, own = g_last->own, demo = 0;
    if (!kept){
        uint32_t ids[128]; int n = 0;
        for (int i = 0; i < l.n_own && n < 128; i++) ids[n++] = (uint32_t)row_id(&l, i);
        demo = pu_demo_garage(ids, n);
        id = demo ? ID_996T : ID_993T; own = demo ? 0 : -1;
    }
    const char *how;
    const int row = row_for(c, &l, id, own, &how), was = (int)MR32(l.acc + 0x18u);
    if (row < 0){ fprintf(stderr, "[lastcar] car %d is not in this version\n", id); return 0; }
    if (demo) demo_lid(c, &l, row);
    if (row != was || g_again){
        const uint32_t a = (uint32_t)row;
        if (row < l.n_own && l.own){ if (g_own_put < 0) g_own_was = (int)MR32(l.own + 0x18u); g_own_put = row; }
        g_busy = 1; vcall(c, l.acc, 0x2C, &a, 1); g_busy = 0;
    }
    const uint32_t rec = row_rec(&l, row);
    g_row = (int)MR32(l.acc + 0x18u); g_count = l.n_own + l.n_gen; g_restore = 0;
    g_sub = !kept || row_id(&l, row) != g_last->id || row_own(&l, row) != g_last->own;
    g_colour_want = !g_sub && row >= l.n_own ? g_last->argb : 0; g_colour_due = 3;
    if (g_colour_want) colour_set(c, rec, g_colour_want);
    fprintf(stderr, "[lastcar] '%s' type %d: row %d of %d '%.40s'%s (%s car %d%s)\n", g_name, race_type(c), g_row, g_count, (const char *)g_mem + rec + 2u,
            row < l.n_own ? " of the garage" : "", kept ? "last" : demo ? "demo's" : "first", id, how);
    return 1;
}

/* ---- career: the car just bought ---- */
#define CASH 0x00691D90u
static void bought(CPU *c, int type){
    static uint32_t had[128]; static int n_had = -1; static int32_t cash; static char who[40];
    uint32_t now[128];
    const uint32_t own = type == 4 ? pu_fe_accessor(c, "OwnedCars.Car", 0x005D7D10u) : 0, v = own ? pu_guest_call(c, MR32(own + 0x2Cu), 0, NULL, 0) : 0;
    const int n = v && MR32(v) ? (int)(MR32(v + 4u) - MR32(v)) / 4 : 0;
    if (n <= 0 || n > 128){ n_had = -1; return; }
    for (int i = 0; i < n; i++) now[i] = MR32(MR32(v) + 4u * (uint32_t)i);
    if (n == n_had && !memcmp(now, had, 4u * (size_t)n)){ cash = (int32_t)MR32(CASH); return; }
    int fresh = -1, same = 0;                                                 /* one more, all the others are still there, and it was paid for */
    for (int i = 0; i < n; i++){ int k = 0; while (k < n_had && had[k] != now[i]) k++; if (k < n_had) same++; else fresh = i; }
    if (n == n_had + 1 && n_had > 0 && same == n_had && (int32_t)MR32(CASH) < cash && !strcmp(who, g_name)){
        const uint32_t a = (uint32_t)fresh;
        vcall(c, own, 0x08, NULL, 0);                                         /* counts the garage again */
        vcall(c, own, 0x2C, &a, 1); g_own_put = -1;
        fprintf(stderr, "[lastcar] career: bought '%.40s', row %d of %d is the car now\n", (const char *)g_mem + now[fresh] + 6u, (int)MR32(own + 0x18u), n);
    }
    memcpy(had, now, 4u * (size_t)n); n_had = n; cash = (int32_t)MR32(CASH); snprintf(who, sizeof who, "%s", g_name);
}

static int same_profile(void){ return g_name[0] && !strncmp(g_name, (const char *)g_mem + PLAYER_NAME, sizeof g_name - 1); }
/* 004F49F0 has picked a row (runtime/pu_lobby.c), called from there */
void pu_lastcar_set(CPU *c, uint32_t from, uint32_t row){
    const int loaded = from == 0x004BC49Bu;
    if (getenv("NETTEST_QUITNET") && !g_busy) fprintf(stderr, "[lastcar] row %d set from %08x\n", (int)row, from);
    if (!on() || g_busy || !(loaded || (row == 0 && from >= 0x00500000u && from < 0x00520000u))) return;
    g_restore = 1;
    if (loaded || !same_profile()) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const int type = race_type(c);
    if (type >= 0 && type <= 3) put_back(c);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* after 004F3E40 has built the lists (runtime/pu_pur.c) */
void pu_lastcar_lists(CPU *c){
    if (!on()) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const int type = race_type(c);
    g_restore = 1;
    if (type >= 0 && type <= 3 && same_profile()) put_back(c);
    else if (type >= 4 && g_own_put >= 0){
        const uint32_t own = pu_fe_accessor(c, "OwnedCars.Car", 0x005D7D10u), a = (uint32_t)g_own_was;
        if (own && (int)MR32(own + 0x18u) == g_own_put && g_own_was < (int)MR32(own + 0x14u)){ vcall(c, own, 0x2C, &a, 1); fprintf(stderr, "[lastcar] career: the garage is at row %d again\n", g_own_was); }
        g_own_put = -1;
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* a room's rule has changed the list (pu_carrule.c): the player's car, or the nearest one there is */
void pu_lastcar_again(CPU *c){
    const int type = race_type(c);
    g_restore = 1;
    g_again = 1;
    if (on() && type >= 0 && type <= 3 && same_profile()) put_back(c);
    g_again = 0;
}

/* the frontend's tick */
void pu_lastcar_tick(CPU *c){
    if (!on() || !MR32(0x0065B3A8u)) return;
    const char *name = (const char *)g_mem + PLAYER_NAME;
    if (!*name) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    file_read();
    if (strncmp(g_name, name, sizeof g_name - 1)){
        snprintf(g_name, sizeof g_name, "%.39s", name);
        g_last = entry(g_name); g_restore = 1; g_own_put = -1;
    }
    if (g_save){ g_save = 0; pu_guest_call(c, 0x00510AF0u, 0, NULL, 0); }       /* the game's own save of the profile */
    const int type = race_type(c);
    List l;
    if (type >= 0 && type <= 3){
        if (g_restore) put_back(c);
        else if (list_get(c, &l, 0)){
            const int row = (int)MR32(l.acc + 0x18u), n = l.n_own + l.n_gen;
            if (n != g_count) g_restore = 1;                                   /* the garage has changed: the row means another car */
            else if (row != g_row){                                            /* the player's choice */
                g_row = row; g_sub = 0; g_colour_due = 3; g_colour_want = 0; g_own_put = -1;
                g_last->id = row_id(&l, row); g_last->own = row_own(&l, row); g_last->argb = 0;
                g_dirty = 1; g_dirty_t = now_s();
            } else if (g_colour_due > 0){                                      /* the colour box follows the car */
                g_colour_due--;
                if (g_colour_want) colour_set(c, row_rec(&l, row), g_colour_want);
            } else if (!g_sub && row >= l.n_own){
                const uint32_t box = colour_box(c), argb = box ? MR32(box + 0x2Cu) : 0;
                if (argb && argb != g_last->argb){ g_last->argb = argb; g_dirty = 1; g_dirty_t = now_s(); }
            }
        }
    } else { g_restore = 1; bought(c, type); }
    if (g_dirty && now_s() - g_dirty_t > 0.7){
        file_write();
        if (g_last && g_last->id) fprintf(stderr, "[lastcar] '%s' has car %d, %s, colour %08x\n", g_name, g_last->id, g_last->own < 0 ? "of the list" : "of the garage", g_last->argb);
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* a test picks a car (web/tools/lastcar_test.mjs): "#<id>", "=<id>" not of the garage, or a part of its name; "paint <argb>": its colour */
void pu_lastcar_pick(CPU *c, const char *want){
    List l;
    if (!list_get(c, &l, 1)) return;
    if (!strncmp(want, "paint ", 6)){ colour_set(c, row_rec(&l, (int)MR32(l.acc + 0x18u)), (uint32_t)strtoul(want + 6, NULL, 16)); return; }
    if (!strcmp(want, "parts")){
        const int row = (int)MR32(l.acc + 0x18u); const uint32_t car = row < l.n_own ? MR32(l.own_first + 4u * (uint32_t)row) : 0, v = car ? MR32(car + 0x758u) : 0;
        char t[400]; int n = 0; t[0] = 0;
        for (uint32_t p = v ? MR32(v) : 0; v && p < MR32(v + 4u) && n < 380; p += 4u) n += snprintf(t + n, sizeof t - (size_t)n, " %d", MR16(MR32(p)));
        fprintf(stderr, "[lastcar] parts:%s\n", t);
        return;
    }
    for (int i = 0; i < l.n_own + l.n_gen; i++){
        const uint32_t r = row_rec(&l, i), a = (uint32_t)i;
        if (!r || (*want == '=' && i < l.n_own) || (*want == '#' || *want == '=' ? MR16(r) != atoi(want + 1) : !strstr((const char *)g_mem + r + 2u, want))) continue;
        vcall(c, l.acc, 0x2C, &a, 1);
        return;
    }
    fprintf(stderr, "[lastcar] no '%s' among %d rows\n", want, l.n_own + l.n_gen);
}
