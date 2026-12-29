/* CARRULE (user 2026-12-29): the creator of an online room says which cars it allows; everybody's list of cars has only those then
 * (docs/tasks/CARRULE-room-cars.md).
 *  - The creator's page has a box "cars" (tools/lobby_layouts.py), a row of the frontend's own kind as "private lobby" is
 *    (pu_online.c).  "Same car" is offered only while his own car has no tuning: nobody else has his tuned one.
 *  - His game tells the server the rule and his car; the server decides which cars that means (web/online/carrules.mjs, the lines are at
 *    its head) and tells every game of the room, his too.
 *  - The list for a race is "zMergedList.Car": the garage, then the cars of [006919EC], which 004F3E40 builds.  The second one is
 *    shortened in place, all of it is kept here; the garage is the profile's own vector (00691DFC), which nobody may shorten: the list
 *    asks a function for it (+2C of "OwnedCars.Car", stock 00501AC0), which is ours and gives a copy with the allowed cars.
 *  - A player whose car is not in the list any more gets the nearest one (pu_lastcar.c, which has his own again when he leaves the
 *    room), is not READY any more, and the server tells him in the chat.
 *  - A joiner reads the rule on his page: Comms.Data(CARRULE), a text of ours in 0050BDD0.
 *  - Garage cars: without tuning (every part is one the car came with, or changes only its look) they count as a car of the list. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "cpu.h"
#include "decls.h"
#include "pu_cars.h"

uint32_t gheap_alloc(int heap, uint32_t n, int zero);
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
uint32_t pu_fe_accessor(CPU *c, const char *name, uint32_t rtti);
void pu_fe_command(CPU *c, uint32_t fe, const char *cmd);
int online_ctl_send(const char *text);
void dispatch_patch(uint32_t, void (*)(CPU *));
float opp_similar_rec_index(const uint8_t *part_table, int part_count, const char *sim_dir, const uint8_t *rec, const uint32_t *parts, int count, int stock);
int pu_wing_part(void);
void pu_lastcar_again(CPU *c);

#define COMMS       0x00628C70u
#define STOCK_LIST  0x006919ECu
#define GARAGE      0x00691DFCu       /* the profile's cars: a vector */
#define GARAGE_FN   0x00501AC0u       /* returns it */
#define OUR_FN      0x00501AC8u       /* padding behind it */
#define PAGE_TEXT   0x0050BDD0u       /* thiscall-less, one argument, ret 4: the text of Comms.Data(<name>) */
#define VT_CREATE   0x005B8DFCu
#define VT_JOIN     0x005B90A0u
#define VT_MAIN     0x005B9D64u
#define VT_GAMES    0x005B9504u
#define VT_SERVERS  0x005B9424u
#define RTTI_MERGED 0x005D9468u
#define RTTI_OWNED  0x005D7D10u
#define CI_READY    (CARS_INFO + 0x578u)
#define LISTED 256
#define SAY(...) do { fprintf(stderr, "[cars] " __VA_ARGS__); fputc('\n', stderr); } while (0)

/* ---- texts: the rows' names (web/online/carrules.mjs has the rules by the same numbers) ---- */
#define ID_ROW 30160u
enum { R_ANY, R_STOCK, R_SAME, R_SIMILAR, R_SIMILAR_STOCK, R_GROUPS, RULES = 11, T_BOX = RULES, T_HELP, T_LINE, TEXTS };
static const char *const k_text[TEXTS] = { "any car", "no tuning", "same car", "similar cars", "similar, no tuning", "356 only", "914 only", "944 only",
    "993 / 996 Turbo", "959, GT2, GT3", "Moby Dick, GT1", "cars", "Choose which cars the players of this game can take.", "cars:" };
static uint32_t text(int k){
    static uint32_t copy[TEXTS];
    if (!copy[k]){ copy[k] = gheap_alloc(1, (uint32_t)strlen(k_text[k]) + 1u, 1); strcpy((char *)g_mem + copy[k], k_text[k]); }
    return copy[k];
}
/* 004E06D0's override (pu_ext.c) */
uint32_t pu_carrule_string(uint32_t id){ return id >= ID_ROW && id < ID_ROW + TEXTS ? text((int)(id - ID_ROW)) : 0; }

/* ---- what the server allows ---- */
static struct { int rule, police, all, n, ids[LISTED], own; float from, to; int np, plus[8]; float least[8]; } g_r;   /* own: 0 no tuned car, 1 all, 2 from .. to */
static int g_apply, g_serial = 1;
int pu_carrule_control(const char *line){
    if (strncmp(line, "cars ", 5)) return 0;
    const char *p;
    memset(&g_r, 0, sizeof g_r);
    if ((p = strstr(line, "rule="))) g_r.rule = atoi(p + 5);
    if (g_r.rule < 0 || g_r.rule >= RULES) g_r.rule = 0;
    if ((p = strstr(line, "police="))) g_r.police = atoi(p + 7);
    if ((p = strstr(line, "ids="))){
        p += 4; g_r.all = *p == '*';
        while (*p >= '0' && *p <= '9' && g_r.n < LISTED){ char *e; g_r.ids[g_r.n++] = (int)strtol(p, &e, 10); p = *e == ',' ? e + 1 : e; }
    }
    if ((p = strstr(line, "own="))){ p += 4; g_r.own = *p == '*' ? 1 : sscanf(p, "%f-%f", &g_r.from, &g_r.to) == 2 ? 2 : 0; }
    if ((p = strstr(line, "plus="))){
        p += 5;
        while (*p >= '0' && *p <= '9' && g_r.np < 8){ char *e; g_r.plus[g_r.np] = (int)strtol(p, &e, 10); if (*e != ':') break;
                                                      g_r.least[g_r.np++] = strtof(e + 1, &e); p = *e == ',' ? e + 1 : e; }
    }
    g_apply = 1; g_serial++;
    return 1;
}
static int listed(int id){ for (int i = 0; i < g_r.n; i++) if (g_r.ids[i] == id) return 1; return 0; }
static int allows(uint32_t rec){                    /* a car of the list */
    const int kind = (int16_t)MR16(rec + 0x1F4u);
    return kind == 2 ? g_r.police : g_r.all || listed(MR16(rec));
}
/* a garage car: +4 its record, +758 -> the vector of its parts (each -> a part's record: +0 id, +26 its type) */
static int parts_of(uint32_t car, uint32_t *out, int max){
    const uint32_t v = MR32(car + 0x758u); int n = 0;
    for (uint32_t p = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0; p && p < e && n < max; p += 4u) if (MR32(p)) out[n++] = MR32(p);
    return n;
}
static int tuned(uint32_t car){
    uint32_t part[64]; const int n = parts_of(car, part, 64);
    const uint32_t rec = car + 4u; int came = (int16_t)MR16(rec + 0x3BCu);
    if (came > 20) came = 20;
    for (int i = 0; i < n; i++){
        const int id = MR16(part[i]), type = (int16_t)MR16(part[i] + 0x26u); int k = 0;
        if (type == 0 || type == 10 || id == pu_wing_part()) continue;                 /* rims, roofs, the GT3 lid: looks */
        while (k < came && MR16(rec + 0x3BEu + 2u * (uint32_t)k) != id) k++;
        if (k == came || came < 0) return 1;
    }
    return 0;
}
static float strength(uint32_t rec, const uint32_t *part, int n, int stock){
    return opp_similar_rec_index(g_mem + MR32(0x00628F84u), (int)MR32(0x00628F80u), (const char *)(g_mem + MR32(0x0065B2ACu)), g_mem + rec, part, n, stock);
}
static float own_strength(uint32_t car){ uint32_t part[64]; const int n = parts_of(car, part, 64); return strength(car + 4u, part, n, 0); }
static int allows_own(uint32_t car){
    if (g_r.own == 1) return 1;
    if (!tuned(car)) return allows(car + 4u);
    if (!g_r.own && !g_r.np) return 0;
    const float ix = own_strength(car);
    if (g_r.own == 2 && ix >= g_r.from && ix <= g_r.to) return 1;
    for (int i = 0; i < g_r.np; i++) if (MR16(car + 4u) == g_r.plus[i] && ix >= g_r.least[i]) return 1;
    return 0;
}

/* ---- the garage as the list sees it ---- */
static uint32_t g_vec, g_was[LISTED]; static int g_was_n = -1, g_was_serial;
static uint32_t garage(void){
    const uint32_t v = MR32(GARAGE);
    if (!g_r.rule || !v) return v;
    const uint32_t first = MR32(v); const int n = first ? (int)(MR32(v + 4u) - first) / 4 : 0;
    if (n <= 0 || n > LISTED) return v;
    if (!g_vec) g_vec = gheap_alloc(1, 16u + 4u * LISTED, 1);
    if (g_was_serial == g_serial && g_was_n == n && !memcmp(g_was, g_mem + first, 4u * (size_t)n)) return g_vec;
    memcpy(g_was, g_mem + first, 4u * (size_t)n); g_was_n = n; g_was_serial = g_serial;
    uint32_t out = g_vec + 16u;
    for (int i = 0; i < n; i++) if (g_was[i] && allows_own(g_was[i])){ MR32(out) = g_was[i]; out += 4u; }
    MR32(g_vec) = g_vec + 16u; MR32(g_vec + 4u) = MR32(g_vec + 8u) = out;
    return g_vec;
}
static void garage_fn(CPU *restrict c){ c->eax = garage(); POP32(c->eip); }
static uint32_t patch_garage(CPU *c){
    static int made;
    const uint32_t own = pu_fe_accessor(c, "OwnedCars.Car", RTTI_OWNED);
    if (!own) return 0;
    if (!made){ made = 1; dispatch_patch(OUR_FN, garage_fn); }
    if (MR32(own + 0x2Cu) == GARAGE_FN) MR32(own + 0x2Cu) = OUR_FN;
    return own;
}

/* ---- the cars behind the garage ---- */
static uint32_t g_full[LISTED]; static int g_full_n; static uint32_t g_full_at;     /* all of them, as 004F3E40 made the list */
static void shorten(void){
    const uint32_t v = MR32(STOCK_LIST), first = v ? MR32(v) : 0;
    if (!first || first != g_full_at || !g_full_n) return;
    int n = 0;
    for (int i = 0; i < g_full_n; i++) if (!g_r.rule || allows(g_full[i])) MR32(first + 4u * (uint32_t)n++) = g_full[i];
    if (!n){ SAY("rule %d leaves no car: all of them", g_r.rule); g_r.rule = 0; g_serial++; memcpy(g_mem + first, g_full, 4u * (size_t)g_full_n); n = g_full_n; }
    MR32(v + 4u) = first + 4u * (uint32_t)n;
}
/* ---- the row "Comms.CarRule" ---- */
static int g_pick, g_with_same;                     /* the creator's rule; the rows have "same car" */
static uint32_t g_tab[2];
static uint32_t vcall(CPU *c, uint32_t obj, uint32_t off, const uint32_t *a, int n){ return pu_guest_call(c, MR32(MR32(obj) + off), obj, a, n); }
/* it goes with the frontend's own at a race.  After one the creator's page opens at once and looks for it: made with the lists, then */
static uint32_t box_row(CPU *c){
    static uint32_t name;
    const uint32_t track = 0x005DB0E0u;                                              /* "Track1.Track": the frontend has its settings */
    if (!MR32(0x0065B3A8u) || !pu_guest_call(c, 0x004B7AB0u, 0, &track, 1)) return 0;
    if (!name){
        name = gheap_alloc(1, 16, 1); strcpy((char *)g_mem + name, "Comms.CarRule");
        for (int t = 0; t < 2; t++){ g_tab[t] = gheap_alloc(1, 4u * (RULES + 1u), 1); int n = 0;
                                     for (int r = 0; r < RULES; r++) if (t || r != R_SAME) MR32(g_tab[t] + 4u * (uint32_t)n++) = ID_ROW + (uint32_t)r; }
    }
    uint32_t acc = pu_guest_call(c, 0x004B7AB0u, 0, &name, 1);
    if (acc) return acc;
    const uint32_t mem[2] = { 0x2C, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) }, a[7] = { name, 0, g_tab[1], 0, 0, 0, 0 }, row = (uint32_t)g_pick;
    acc = pu_guest_call(c, 0x0059EFC0u, 0, mem, 2);
    if (acc) acc = pu_guest_call(c, 0x004BB680u, acc, a, 7);
    if (acc){ g_with_same = 1; vcall(c, acc, 0x2C, &row, 1); }
    return acc;
}

/* 004F3E40 has built the lists, the police cars are in (runtime/pu_pur.c) */
void pu_carrule_lists(CPU *c){
    const uint32_t v = MR32(STOCK_LIST), first = v ? MR32(v) : 0; const int n = first ? (int)(MR32(v + 4u) - first) / 4 : 0;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    box_row(c);
    g_full_n = 0; g_full_at = first;
    if (n > 0 && n <= LISTED){ memcpy(g_full, g_mem + first, 4u * (size_t)n); g_full_n = n; }
    if (g_full_n && g_r.rule){ shorten(); patch_garage(c); }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* ---- the text of the joiner's page ---- */
void sub_0050bdd0(CPU *);
static void page_text(CPU *restrict c){
    const uint32_t name = MR32(c->esp + 4u);
    if (!name || strcmp((const char *)g_mem + name, "CARRULE")){ sub_0050bdd0(c); return; }
    c->eax = text(g_r.rule);
    POP32(c->eip); c->esp += 4u;
}

/* ---- the menus' frame ---- */
static double now_s(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
static int slot(void){ const uint32_t k = MR32(COMMS); return k ? (int)MR32(k + 0xDCu) : -1; }

/* the car of the list's row: its record; a garage car: *own */
static uint32_t row_car(CPU *c, uint32_t acc, uint32_t *own){
    const int row = (int)MR32(acc + 0x18u);
    const uint32_t mine = MR32(acc + 0x28u), v = mine ? pu_guest_call(c, MR32(mine + 0x2Cu), 0, NULL, 0) : 0, s = MR32(STOCK_LIST);
    const int no = v && MR32(v) ? (int)(MR32(v + 4u) - MR32(v)) / 4 : 0, ns = s && MR32(s) ? (int)(MR32(s + 4u) - MR32(s)) / 4 : 0;
    *own = 0;
    if (row < 0 || row >= no + ns) return 0;
    if (row >= no) return MR32(MR32(s) + 4u * (uint32_t)(row - no));
    *own = MR32(MR32(v) + 4u * (uint32_t)row);
    return *own ? *own + 4u : 0;
}

static char g_sent[64];
static void box(CPU *c, int mine, uint32_t merged){
    const uint32_t acc = box_row(c);
    if (!acc) return;
    uint32_t own = 0; const uint32_t rec = mine && merged ? row_car(c, merged, &own) : 0;
    const int is_tuned = own && tuned(own), same = !is_tuned || g_pick == R_SAME;
    /* the rows; the rule stays picked when they change */
    int row = (int)MR32(acc + 0x18u);
    if (same != g_with_same || MR32(acc + 0x24u) != g_tab[same]){
        MR32(acc + 0x24u) = MR32(acc + 0x28u) = g_tab[same]; MR32(acc + 0x14u) = (uint32_t)(RULES - !same); g_with_same = same;
        row = -1;
    } else if (mine && row >= 0 && row < RULES - !same) g_pick = same || row < R_SAME ? row : row + 1;
    const int want = same || g_pick < R_SAME ? g_pick : g_pick - 1;
    if (row != want){ const uint32_t a = (uint32_t)want; vcall(c, acc, 0x2C, &a, 1); }
    if (!mine || !rec) return;
    /* his car and the rule, when one of them is another one */
    static double sent_at; char t[64];
    static uint32_t seen; static float ix; static int seen_id;
    const uint32_t key = own ? own : rec;
    if (key != seen || seen_id != MR16(rec)){ seen = key; seen_id = MR16(rec); ix = own ? own_strength(own) : strength(rec, NULL, 0, 1); }
    if (!g_pick && !g_sent[0]) return;                                               /* any car, and never another rule */
    if (g_pick != g_r.rule && g_pick < R_GROUPS){                                    /* what he may take himself needs no answer: his own car is back before the others are measured by it */
        const int police = g_r.police;
        memset(&g_r, 0, sizeof g_r); g_r.rule = g_pick; g_r.police = police; g_r.all = 1; g_r.own = g_pick != R_STOCK && g_pick != R_SAME;
        g_apply = 1; g_serial++;
        return;
    }
    snprintf(t, sizeof t, "cars rule=%d id=%d ix=%.1f stock=%d", g_pick, MR16(rec), (double)ix, !is_tuned);
    if (!strcmp(t, g_sent) || now_s() - sent_at < 0.25) return;
    snprintf(g_sent, sizeof g_sent, "%s", t); sent_at = now_s();
    online_ctl_send(t); SAY("-> %s", t);
}

/* a test's (web/tools/overlay_test.mjs --case cars) */
void pu_carrule_pick(CPU *c, int rule){
    static uint32_t name; if (!name){ name = gheap_alloc(1, 16, 1); strcpy((char *)g_mem + name, "Comms.CarRule"); }
    const uint32_t acc = pu_guest_call(c, 0x004B7AB0u, 0, &name, 1);
    if (!acc || rule < 0 || rule >= RULES) return;
    const int same = (int)MR32(acc + 0x14u) == RULES;
    if (rule == R_SAME && !same){ SAY("no row \"same car\""); return; }
    const uint32_t a = (uint32_t)(same || rule < R_SAME ? rule : rule - 1);
    vcall(c, acc, 0x2C, &a, 1);
}

static void tick(CPU *c, uint32_t fe, uint32_t vt){
    static int in_room;
    if (!box_row(c)) return;
    static int made;
    if (!made){ made = 1; dispatch_patch(PAGE_TEXT, page_text); }
    const int out = vt == VT_MAIN || vt == VT_GAMES || vt == VT_SERVERS;
    if (vt == VT_CREATE || vt == VT_JOIN) in_room = 1;
    else if (out && in_room){                                                        /* left: the next room starts with any car */
        in_room = 0; g_pick = 0; g_sent[0] = 0;
        if (g_r.rule){ memset(&g_r, 0, sizeof g_r); g_apply = 1; g_serial++; }
    }
    const uint32_t merged = pu_fe_accessor(c, "zMergedList.Car", RTTI_MERGED);
    static uint32_t was, own;                                                        /* the player's car a frame ago */
    if (g_apply && merged){
        g_apply = 0;
        uint32_t own2 = 0;
        shorten(); patch_garage(c);
        vcall(c, merged, 0x08, NULL, 0);
        pu_lastcar_again(c);
        const uint32_t now = row_car(c, merged, &own2);
        const uint32_t v = MR32(STOCK_LIST), g = garage();
        SAY("rule %d: %d cars, %d of the garage; the player's %.40s%s -> %.40s%s", g_r.rule, v ? (int)(MR32(v + 4u) - MR32(v)) / 4 : 0,
            g ? (int)(MR32(g + 4u) - MR32(g)) / 4 : 0, was ? (const char *)g_mem + was + 2u : "?", own ? " (garage)" : "", now ? (const char *)g_mem + now + 2u : "?", own2 ? " (garage)" : "");
        if (g_r.rule && now && (now != was || own != own2) && in_room){
            char t[32]; snprintf(t, sizeof t, "cars moved %d", MR16(now)); online_ctl_send(t);
            const int s = slot();
            if (vt == VT_JOIN && s > 0 && s < 8 && MR32(CI_READY + (uint32_t)s * 0x580u)) pu_fe_command(c, fe, "READY");      /* a toggle: off */
        }
    }
    if (merged) was = row_car(c, merged, &own);
    box(c, in_room && slot() == 0 && !out, merged);
}
void pu_carrule_tick(CPU *c, uint32_t fe, uint32_t vt){
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    tick(c, fe, vt);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
