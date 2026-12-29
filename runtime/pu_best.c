/* BEST1 (user 2026-12-29, browser only): "buy best" / "sell all" on the parts shop page (parts.lay) and "install best" on
 * the car setup page (carsetup.lay).  The buttons come from tools/parts_layouts.py (data layer, state=hidden, so a module
 * without this file never shows them); without them in the layout the pages stay as they were.
 *
 *  - Shop, no part chosen in the upper list (a group's header counts as none): "buy" / "sell" are "buy best" / "sell all".
 *    "sell all" puts every spare part into the shopping list, "buy best" the best part of each kind the car can take, when
 *    it beats what the car has (fitted, among the spare parts, or in the list already); not enough money for all of them,
 *    with the list's total counted in: the game's own message 810 and nothing is added.  Nothing is paid before "accept".
 *  - Setup: "install best" fits the best spare part of each kind, when it beats the fitted one.
 *
 * A kind is (type +26h, name +28h), as the game's own install (00518510) has it: one part of a kind on a car.  Looks are left
 * alone: rims and roofs (type 10), bumpers, spoilers, engine lids (type 6), whatever has style triples (+8Ch).
 * "Best" goes by what a part does in the race (0049CB50), score() below.
 *
 * The pages' own code (all [C]): 00519410 / 004F1AC0 the pages' ticks (they grey and hide the buttons; virtual, so
 * dispatch_patch is enough, no new lift), 0050D760 names a button's callback, 0050D880 / 0050D910 a control on-off /
 * hidden-shown by name (1 = hidden), 005160E0 a part into the shopping list, 00518510 fits a spare part, 005166E0 rebuilds the setup list.
 * PARTS_BEST=0 turns it off, PARTS_LOG=1 logs. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "decls.h"

uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
uint32_t gheap_alloc(int heap, uint32_t n, int zero);
void dispatch_patch(uint32_t a, void (*f)(CPU *));

#define SPARES     0x0069A0ECu     /* -> vector of the player's spare parts, for any car */
#define PARTS_N    0x00628F80u     /* nfs5.prt in memory: count, -> records of 168h */
#define PARTS_P    0x00628F84u
#define CASH       0x00691D90u
#define YEAR       0x005DB764u
#define S_TOTAL    0x005DCE04u     /* "TOTAL" */
#define NO_CASH    810u            /* "Sorry, you do not have enough credits to complete this transaction." */
/* callback addresses: padding between functions */
#define CB_BUY     0x00519548u
#define CB_SELL    0x00519598u
#define CB_INSTALL 0x004F1C88u
#define MAX_KINDS  40
#define MAX_LIST   256

static int on(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_BEST"); v = !(e && *e == '0'); } return v; }
static int dbg(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_LOG"); v = e && *e == '1'; } return v; }

/* ---- texts: 30200.. (tools/parts_layouts.py) ---- */
static const char *const k_text[] = { "buy best", "sell all", "install best",
    "Put the best parts this car can take on the list", "Put all your spare parts on the list for sale", "Install the best parts you have for this car" };
#define TEXT_ID 30200u
static uint32_t guest_text(const char *s){
    const uint32_t n = (uint32_t)strlen(s) + 1, a = gheap_alloc(1, n, 1);
    memcpy(g_mem + a, s, n);
    return a;
}
uint32_t pu_best_string(uint32_t id){
    static uint32_t t[sizeof k_text / sizeof *k_text];
    if (id < TEXT_ID || id >= TEXT_ID + sizeof k_text / sizeof *k_text) return 0;
    uint32_t *p = &t[id - TEXT_ID];
    if (!*p) *p = guest_text(k_text[id - TEXT_ID]);
    return *p;
}

/* ---- guest vectors ---- */
static int vec_n(uint32_t v){ return v ? (int)((MR32(v + 4) - MR32(v)) / 4) : 0; }
static uint32_t vec_at(uint32_t v, int i){ return MR32(MR32(v) + 4u * (uint32_t)i); }

/* ---- parts ---- */
static int cat(uint32_t p){ return (int16_t)MR16(p + 0x26); }
static const char *kind(uint32_t p){ return (const char *)g_mem + p + 0x28; }
static int same_kind(uint32_t a, uint32_t b){ return cat(a) == cat(b) && !strncmp(kind(a), kind(b), 30); }
static int counts(uint32_t p){ const int t = cat(p); return t >= 1 && t <= 9 && t != 6 && (int16_t)MR16(p + 0x8C) <= 0; }
/* the parts the game never lists: the standard "Body" (type 10) */
static int listed(uint32_t p){ return !(cat(p) == 10 && !strcmp(kind(p), "Body")); }
/* How good a part is among those of its kind; what 0049CB50 makes of it. */
static double score(uint32_t p){
    switch (cat(p)){
    case 1: { double s = 0; for (uint32_t o = 0x110; o < 0x164; o += 4) s += MRF32(p + o); return s; }     /* its torque curve, 21 points */
    case 3: return !strcmp(kind(p), "Gear Box") ? (double)(int32_t)MR32(p + 0x5C) : -(double)(int16_t)MR16(p + 0xEC);
            /* gear boxes differ in ratios only (close ratio, low / high speed: one price), so the price: any of them beats the
             * standard one and none another; a shifter shortens the shift */
    case 7: return -(double)MRF32(p + 0x54);                                         /* panels: the weight saved */
    case 9: { static const double asphalt[3] = { 1.0, 0.9, 1.1 };                   /* standard, rain, slicks: 005D0D50 */
              const uint32_t t = MR32(p + 0xC8);
              return asphalt[t < 3 ? t : 0] * (MRF32(p + 0xC0) + MRF32(p + 0xC4) + 10.0); }
    default: return MRF32(p + 0xC0);                                                /* brakes, springs, shocks, sway bars */
    }
}
static double wear(uint32_t p){ return MRF32(p + 0x164); }                         /* per cent, 0 new */

typedef struct { uint32_t have, best; double have_s, best_s; } Kind;
typedef struct { Kind k[MAX_KINDS]; int n; } Kinds;
static Kind *kind_of(Kinds *ks, uint32_t p){
    for (int i = 0; i < ks->n; i++) if (same_kind(ks->k[i].have ? ks->k[i].have : ks->k[i].best, p)) return &ks->k[i];
    if (ks->n == MAX_KINDS) return NULL;
    memset(&ks->k[ks->n], 0, sizeof(Kind));
    return &ks->k[ks->n++];
}
static void add_have(Kinds *ks, uint32_t p){
    if (!p || !counts(p)) return;
    Kind *k = kind_of(ks, p); const double s = score(p);
    if (k && (!k->have || s > k->have_s)){ k->have = p; k->have_s = s; }
}
static void add_best(Kinds *ks, uint32_t p, int by_wear){
    if (!counts(p)) return;
    Kind *k = kind_of(ks, p); const double s = score(p);
    if (k && (!k->best || s > k->best_s || (by_wear && s == k->best_s && wear(p) < wear(k->best)))){ k->best = p; k->best_s = s; }
}
/* the ids the car can take (its record's list: count +332h, ids +334h) */
typedef struct { uint8_t bit[8192]; } Ids;
static void offered(uint32_t car, Ids *o){
    memset(o, 0, sizeof *o);
    const int n = (int16_t)MR16(car + 0x332);
    for (int i = 0; i < n && i < 70; i++){ const uint32_t id = MR16(car + 0x334 + 2u * (uint32_t)i); o->bit[id >> 3] |= (uint8_t)(1u << (id & 7)); }
}
static int fits(const Ids *o, uint32_t p){ const uint32_t id = MR16(p); return o->bit[id >> 3] >> (id & 7) & 1; }

/* ---- the shop ---- */
static uint32_t shop_car(CPU *c, uint32_t page){
    const uint32_t cars = MR32(MR32(page + 0x284) + 0x24);
    return pu_guest_call(c, MR32(MR32(cars) + 0x8C), cars, NULL, 0);
}
/* the shopping list's entries: {part, 1 buy / 0 sell} */
static int for_sale(uint32_t list, uint32_t part){
    for (int i = 0; i < vec_n(list); i++){ const uint32_t e = vec_at(list, i); if (MR32(e) == part && !MR8(e + 4)) return 1; }
    return 0;
}
static int plan_sell(uint32_t page, uint32_t *out){
    const uint32_t list = MR32(MR32(page + 0x288) + 0x24), sp = MR32(SPARES);
    int n = 0;
    for (int i = 0; i < vec_n(sp) && n < MAX_LIST; i++){ const uint32_t p = vec_at(sp, i); if (listed(p) && !for_sale(list, p)) out[n++] = p; }
    return n;
}
static int plan_buy(CPU *c, uint32_t page, uint32_t *out){
    static Ids ids; static Kinds ks;
    const uint32_t car = shop_car(c, page), list = MR32(MR32(page + 0x288) + 0x24), sp = MR32(SPARES), base = MR32(PARTS_P), recs = MR32(PARTS_N);
    if (!car || !base) return 0;
    offered(car, &ids); ks.n = 0;
    const uint32_t inst = MR32(car + 0x758);
    for (int i = 0; i < vec_n(inst); i++) add_have(&ks, vec_at(inst, i));
    for (int i = 0; i < vec_n(sp); i++){ const uint32_t p = vec_at(sp, i); if (fits(&ids, p) && !for_sale(list, p)) add_have(&ks, p); }
    for (int i = 0; i < vec_n(list); i++){ const uint32_t e = vec_at(list, i); if (MR8(e + 4)) add_have(&ks, MR32(e)); }
    for (uint32_t i = 0; i < recs; i++){                                            /* as 00517D10: offered and already made */
        const uint32_t r = base + i * 0x168u;
        if (fits(&ids, r) && (int16_t)MR16(r + 0x46) <= (int16_t)MR32(YEAR)) add_best(&ks, r, 0);
    }
    int n = 0;
    for (int i = 0; i < ks.n; i++) if (ks.k[i].best && (!ks.k[i].have || ks.k[i].best_s > ks.k[i].have_s + 1e-3)) out[n++] = ks.k[i].best;
    return n;
}
static void log_plan(const char *what, const uint32_t *p, int n){
    if (!dbg()) return;
    fprintf(stderr, "[best] %s: %d parts", what, n);
    for (int i = 0; i < n; i++) fprintf(stderr, "%s %u %s", i ? "," : ":", MR16(p[i]), *kind(p[i]) ? kind(p[i]) : "Tires");
    fprintf(stderr, "\n");
}
static void to_list(CPU *c, uint32_t page, const uint32_t *p, int n, uint32_t buy){
    for (int i = 0; i < n; i++) pu_guest_call(c, 0x005160E0u, MR32(page + 0x288), (const uint32_t[]){ p[i], buy, 0 }, 3);
}
static void message(CPU *c, uint32_t id){                                           /* as 0051636B */
    const uint32_t size = 0x100, box = pu_guest_call(c, 0x0059EF90u, 0, &size, 1);
    if (!box) return;
    const uint32_t w = pu_guest_call(c, 0x005135B0u, box, (const uint32_t[]){ pu_guest_call(c, 0x004E06D0u, 0, &id, 1), 0 }, 2);
    pu_guest_call(c, MR32(MR32(w) + 0x34), w, NULL, 0);
}
static void on_sell_all(CPU *restrict c){
    uint32_t p[MAX_LIST]; const uint32_t page = c->ecx;
    const int n = plan_sell(page, p);
    log_plan("sell all", p, n);
    to_list(c, page, p, n, 0);
    POP32(c->eip);
}
static void on_buy_best(CPU *restrict c){
    uint32_t p[MAX_KINDS]; const uint32_t page = c->ecx, total = S_TOTAL;
    const int n = plan_buy(c, page, p);
    int64_t cost = 0;
    for (int i = 0; i < n; i++) cost += (int32_t)pu_guest_call(c, 0x005181C0u, 0, (const uint32_t[]){ p[i], MR32(YEAR) }, 2);
    const int64_t money = (int64_t)(int32_t)MR32(CASH) + (int32_t)pu_guest_call(c, 0x00516500u, MR32(page + 0x288), &total, 1);
    log_plan("buy best", p, n);
    if (dbg()) fprintf(stderr, "[best] cost %lld, money %lld\n", (long long)cost, (long long)money);
    if (cost > money) message(c, NO_CASH); else to_list(c, page, p, n, 1);
    POP32(c->eip);
}

/* ---- the setup page ---- */
static int plan_install(uint32_t car, uint32_t *out){
    static Ids ids; static Kinds ks;
    const uint32_t inst = car ? MR32(car + 0x758) : 0, sp = MR32(SPARES);
    if (!inst) return 0;
    offered(car, &ids); ks.n = 0;
    for (int i = 0; i < vec_n(inst); i++) add_have(&ks, vec_at(inst, i));
    for (int i = 0; i < vec_n(sp); i++){ const uint32_t p = vec_at(sp, i); if (fits(&ids, p)) add_best(&ks, p, 1); }
    int n = 0;
    for (int i = 0; i < ks.n; i++){
        const Kind *k = &ks.k[i];
        if (k->best && (!k->have || k->best_s > k->have_s + 1e-3 || (k->best_s == k->have_s && wear(k->best) < wear(k->have) - 0.5))) out[n++] = k->best;
    }
    return n;
}
/* The race applies the parts in the car's order and an "Engine" replaces the torque curve, so what turbo, exhaust ... before it
 * have added is lost (0049CB50): the engine goes first. */
static void engine_first(uint32_t car){
    const uint32_t inst = MR32(car + 0x758), b = MR32(inst);
    for (int i = 1; i < vec_n(inst); i++){
        const uint32_t p = vec_at(inst, i);
        if (cat(p) != 1 || strcmp(kind(p), "Engine")) continue;
        memmove(g_mem + b + 4, g_mem + b, 4u * (size_t)i);
        MR32(b) = p;
        return;
    }
}
static void on_install_best(CPU *restrict c){
    uint32_t p[MAX_KINDS]; const uint32_t page = c->ecx, car = MR32(page + 0x284);
    const int n = plan_install(car, p);
    log_plan("install best", p, n);
    for (int i = 0; i < n; i++) pu_guest_call(c, 0x00518510u, 0, (const uint32_t[]){ p[i], car }, 2);
    if (n){ engine_first(car); pu_guest_call(c, 0x005166E0u, MR32(page + 0x288), NULL, 0); }
    POP32(c->eip);
}

/* ---- the pages' ticks ---- */
enum { N_BUYBEST, N_SELLALL, N_INSTALLBEST, N_BUY, N_SELL, NAMES };
static uint32_t g_name[NAMES], g_ctl, g_byte;      /* guest: the controls' names, their objects as 0050D880 found them, an out byte */
static void ctl(CPU *c, uint32_t page, uint32_t fn, int name, int v){
    pu_guest_call(c, fn, page, (const uint32_t[]){ g_name[name], (uint32_t)v, g_ctl + 4u * (uint32_t)name }, 3);
}
#define ENABLE 0x0050D880u
#define HIDE   0x0050D910u
static void log_state(uint32_t page, const char *what){
    static uint32_t last[NAMES];
    if (!dbg() || !memcmp(last, g_mem + g_ctl, sizeof last)) return;
    memcpy(last, g_mem + g_ctl, sizeof last);
    fprintf(stderr, "[best] %s %08x: controls %08x %08x %08x %08x %08x\n", what, page, last[0], last[1], last[2], last[3], last[4]);
}
void sub_00519410(CPU *); void sub_004f1ac0(CPU *);
static void shop_tick(CPU *restrict c){
    const uint32_t page = c->ecx;
    sub_00519410(c);
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    uint32_t p[MAX_LIST];
    ctl(c, page, ENABLE, N_BUYBEST, plan_buy(c, page, p) > 0);
    ctl(c, page, ENABLE, N_SELLALL, plan_sell(page, p) > 0);
    if (MR32(g_ctl + 4 * N_BUYBEST) && MR32(g_ctl + 4 * N_SELLALL)){                 /* the layout has them */
        const int none = !pu_guest_call(c, 0x00515580u, MR32(page + 0x284), (const uint32_t[]){ g_byte, 0 }, 2);
        ctl(c, page, HIDE, N_BUY, none); ctl(c, page, HIDE, N_SELL, none);
        ctl(c, page, HIDE, N_BUYBEST, !none); ctl(c, page, HIDE, N_SELLALL, !none);
    }
    log_state(page, "shop");
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
static void setup_tick(CPU *restrict c){
    const uint32_t page = c->ecx;
    sub_004f1ac0(c);
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    uint32_t p[MAX_KINDS];
    ctl(c, page, HIDE, N_INSTALLBEST, 0);
    ctl(c, page, ENABLE, N_INSTALLBEST, plan_install(MR32(page + 0x284), p) > 0);
    log_state(page, "setup");
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* a page has just been made (runtime/pu_parts.c): its callbacks by the names in the layout */
void pu_best_page(CPU *c, uint32_t page, int shop){
    static uint32_t cb[3];
    if (!on()) return;
    if (dbg()) fprintf(stderr, "[best] %s page %08x, vtable %08x, tick %08x\n", shop ? "shop" : "setup", page, MR32(page), MR32(MR32(page) + 4));
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    if (!g_ctl){
        static const char *const names[NAMES] = { "ID_BUYBESTBUTTON", "ID_SELLALLBUTTON", "ID_INSTALLBESTBUTTON", "ID_BUYPARTBUTTON", "ID_SELLPARTBUTTON" };
        for (int i = 0; i < NAMES; i++) g_name[i] = guest_text(names[i]);
        cb[0] = guest_text("BUYBESTCALLBACK"); cb[1] = guest_text("SELLALLCALLBACK"); cb[2] = guest_text("INSTALLBESTPARTS");
        g_ctl = gheap_alloc(1, 4 * NAMES, 1); g_byte = gheap_alloc(1, 4, 1);
        dispatch_patch(CB_BUY, on_buy_best); dispatch_patch(CB_SELL, on_sell_all); dispatch_patch(CB_INSTALL, on_install_best);
        dispatch_patch(0x00519410u, shop_tick); dispatch_patch(0x004F1AC0u, setup_tick);
    }
    memset(g_mem + g_ctl, 0, 4 * NAMES);
    if (shop){
        pu_guest_call(c, 0x0050D760u, page, (const uint32_t[]){ cb[0], CB_BUY }, 2);
        pu_guest_call(c, 0x0050D760u, page, (const uint32_t[]){ cb[1], CB_SELL }, 2);
    } else pu_guest_call(c, 0x0050D760u, page, (const uint32_t[]){ cb[2], CB_INSTALL }, 2);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
