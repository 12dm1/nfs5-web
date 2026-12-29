/* PARTS1 (user 2026-12-03, browser only): a 3D preview of the car on the parts shop page (parts.lay) and on the car
 * setup page (carsetup.lay), as on the used-car page.  The layouts come from tools/parts_layouts.py (data layer); they
 * add an NFS5.3DCAR (positiontype 3, accessor OwnedCars.Car) right of the lists.
 *
 * The preview "tries on" parts: it shows the car with its installed parts, plus the parts in the shopping list (shop)
 * and the part highlighted in the list (shop: available parts and inventory; setup: the inventory).  A part changes
 * the look only through its (type, class, variant) triples (nfs5.prt +8Ch count, +8Eh triples: override[class + type *
 * 60] = variant, as 0049C4C0 and the widget's own 004BFFD0 do); a tried-on part replaces the installed part of the same
 * name ("Rims", "Spoiler", ...).
 *
 *  - 005192C0 / 005193E0: the parts shop's callback list (ID_BUYPARTSCBL) is made / deleted with the page:
 *    +284h Parts.AllParts accessor, +288h Parts.ShoppingList accessor.
 *  - 004F18D0 / 004F1A00: the car setup page's (ID_CARSETUP): +288h Parts.InstallList accessor.
 *  - 004BFDC0: the 3D car widget builds its car; positiontype 3 puts it at a fixed spot (004D1700(2.4, -1.2, 6.2),
 *    the used-car page's box).  On these two pages the car goes to the middle of our box instead.
 *  - 004BFFD0(live): the widget's tick; after it, the override is rebuilt and, when it differs from the shown one, set
 *    with 004D1840(style, override) (SetStyle + LOD + texture pages, what the widget does when the car changes).
 * PARTS_PREVIEW=0 turns the try-on and the placement off (the layouts still show the car). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "decls.h"

uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);

#define INVENTORY 0x0069A0E8u          /* -> vector of the player's spare parts (as 00518B80 last built it) */
#define PARTS_N   0x00628F80u          /* nfs5.prt in memory: count, -> records of 168h (0049C4C0) */
#define PARTS_P   0x00628F84u
#define NCFG 120

/* The boxes of tools/parts_layouts.py (the NFS5.3DCAR's pos/size): keep the two in step */
typedef struct { float x, y, w, h; } Box;
static const Box SHOP_BOX  = { 367, 120, 229, 310 };
static const Box SETUP_BOX = { 367, 283, 229, 148 };

static uint32_t g_shop, g_setup;     /* the open page's callback list, 0 when it is not open */

static int on(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_PREVIEW"); v = !(e && *e == '0'); } return v; }
static int dbg(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_LOG"); v = e && *e == '1'; } return v; }

static uint32_t vcall(CPU *c, uint32_t obj, uint32_t off){ return pu_guest_call(c, MR32(MR32(obj) + off), obj, NULL, 0); }
static uint32_t fbits(float f){ uint32_t u; memcpy(&u, &f, 4); return u; }

/* ---- the pages ---- */
void sub_005192c0_orig(CPU *); void sub_005193e0_orig(CPU *); void sub_004f18d0_orig(CPU *); void sub_004f1a00_orig(CPU *);
void pu_wing_garage(void);      /* pu_wing.c: the GT3 lid in the garage's 996s' part lists */
void pu_best_page(CPU *c, uint32_t page, int shop);      /* pu_best.c: "buy best", "sell all", "install best" */
void sub_005192c0(CPU *restrict c){ const uint32_t self = c->ecx; pu_wing_garage(); sub_005192c0_orig(c); g_shop = self; pu_best_page(c, self, 1);
    if (dbg()) fprintf(stderr, "[parts] shop page %08x\n", self); }
void sub_005193e0(CPU *restrict c){ if (c->ecx == g_shop){ g_shop = 0; if (dbg()) fprintf(stderr, "[parts] shop page closed\n"); } sub_005193e0_orig(c); }
void sub_004f18d0(CPU *restrict c){ const uint32_t self = c->ecx; sub_004f18d0_orig(c); g_setup = self; pu_best_page(c, self, 0);
    if (dbg()) fprintf(stderr, "[parts] setup page %08x\n", self); }
void sub_004f1a00(CPU *restrict c){ if (c->ecx == g_setup){ g_setup = 0; if (dbg()) fprintf(stderr, "[parts] setup page closed\n"); } sub_004f1a00_orig(c); }

static int ours(uint32_t w){ return on() && (g_shop || g_setup) && MR32(w + 0x1A4) == 3; }

/* ---- the car's place in the box ----
 * 004D1700(x, y, z): the car at (x, y + its own height offset, z) in front of the camera.  Measured on the used-car
 * page: (2.4, -1.2, 6.2) puts the car's middle at about (461, 272) of the 640x480 menu, ~200 px long.  Focal length
 * F and the car's middle above its origin H follow from that. */
#define F_PX  364.0f
#define H_MID 0.65f
static void place(CPU *c, uint32_t w){
    const uint32_t obj = MR32(w + 0x198);
    if (!obj) return;
    const Box b = g_shop ? SHOP_BOX : SETUP_BOX;
    const float s = (b.w / 268.0f < b.h / 169.0f ? b.w / 268.0f : b.h / 169.0f) * 0.92f;   /* a little smaller than the used-car one: the car turns */
    const float z = 6.2f / s, cx = b.x + b.w / 2, cy = b.y + b.h / 2;
    const float x = (cx - 320.0f) * z / F_PX, y = -(cy - 240.0f) * z / F_PX - H_MID;
    const uint32_t a[3] = { fbits(x), fbits(y), fbits(z) };
    pu_guest_call(c, 0x004D1700u, obj, a, 3);
    if (dbg()) fprintf(stderr, "[parts] car at %.2f %.2f %.2f\n", x, y, z);
}
void sub_004bfdc0_orig(CPU *);
void sub_004bfdc0(CPU *restrict c){
    const uint32_t w = c->ecx;
    sub_004bfdc0_orig(c);
    if (!ours(w)) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    place(c, w);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* ---- trying parts on ---- */
static void apply(int32_t *o, uint32_t part){
    if (!part) return;
    const int n = (int16_t)MR16(part + 0x8C);
    for (int i = 0; i < n && i < 20; i++){
        const int t = (int16_t)MR16(part + 0x8E + 6 * i), cls = (int16_t)MR16(part + 0x90 + 6 * i), v = (int16_t)MR16(part + 0x92 + 6 * i);
        const int k = cls + t * 60;
        if (k >= 0 && k < NCFG) o[k] = v;
    }
}
/* The table record of a list row's part: the row holds the record itself (available parts) or a copy of it (owned parts:
 * same id and name); 0 for a category header. */
static uint32_t rec_of(uint32_t part){
    const uint32_t base = MR32(PARTS_P), n = MR32(PARTS_N);
    if (part < 0x10000u || !base) return 0;
    if (part >= base && part < base + n * 0x168u) return (part - base) % 0x168u ? 0 : part;
    for (uint32_t i = 0; i < n; i++){
        const uint32_t r = base + i * 0x168u;
        if (MR16(r) == MR16(part) && !strncmp((const char *)g_mem + r + 0x28, (const char *)g_mem + part + 0x28, 32)) return r;
    }
    return 0;
}
/* a part that changes the look */
static int visual(uint32_t part){ const uint32_t r = rec_of(part); return r && (int16_t)MR16(r + 0x8C) > 0; }
static int same_name(uint32_t a, uint32_t b){ return strncmp((const char *)g_mem + a + 0x28, (const char *)g_mem + b + 0x28, 32) == 0; }
static int list_index(uint32_t acc){ return MR8(acc + 0x1D) ? -1 : (int32_t)MR32(acc + 0x18); }
static uint32_t vec_at(uint32_t v, int i){
    if (!v || i < 0) return 0;
    const uint32_t b = MR32(v), e = MR32(v + 4);
    return (uint32_t)i < (e - b) / 4 ? MR32(b + 4 * i) : 0;
}
static int vec_size(uint32_t v){ return v ? (int)((MR32(v + 4) - MR32(v)) / 4) : 0; }

/* The part on the highlighted row of the shop's list (005152E0 / 00515580): row 0 = "available" header, then the
 * available parts when that group is open (+2Ch), a header, the spare parts when open (+2Dh). */
static uint32_t shop_highlight(void){
    const uint32_t acc = MR32(g_shop + 0x284);
    if (!acc) return 0;
    const int idx = list_index(acc);
    if (idx <= 0) return 0;
    int first = 1;
    if (MR8(acc + 0x2C)){
        const uint32_t av = MR32(acc + 0x38);
        first = vec_size(av) + 1;
        if (idx < first) return vec_at(av, idx - 1);
    }
    if (idx != first && MR8(acc + 0x2D)) return vec_at(MR32(INVENTORY), idx - first - 1);
    return 0;
}

/* PARTS_LOG=1: the highlighted row's part, for web/tools/parts_test.mjs */
static void log_row(uint32_t part){
    static uint32_t last = 1;
    if (!dbg() || part == last) return;
    last = part;
    const uint32_t r = rec_of(part);
    if (r) fprintf(stderr, "[parts] row %u '%.32s'\n", MR16(r), (const char *)g_mem + r + 0x28);
    else fprintf(stderr, "[parts] row none\n");
}

static void tryon(CPU *c, uint32_t w){
    const uint32_t acc = MR32(w + 0x1A0), obj = MR32(w + 0x198);
    if (!acc || !obj || !MR8(w + 0x1AC)) return;
    const uint32_t inst = vcall(c, acc, 0x8C);          /* the owned car (0: a car from the list, no parts of its own) */
    if (!inst) return;
    uint32_t extra[32]; int ne = 0;
    if (g_shop){
        const uint32_t basket = MR32(g_shop + 0x288), v = basket ? MR32(basket + 0x24) : 0;
        for (int i = 0; i < vec_size(v) && ne < 31; i++){
            const uint32_t item = vec_at(v, i);
            if (item && MR8(item + 4) && visual(MR32(item))) extra[ne++] = MR32(item);    /* +4: 1 buy, 0 sell (00516500) */
        }
        const uint32_t h = shop_highlight();
        log_row(h);
        if (visual(h)) extra[ne++] = h;
    } else if (g_setup){
        const uint32_t list = MR32(g_setup + 0x288);
        const uint32_t item = list ? vec_at(MR32(list + 0x28), list_index(list)) : 0;   /* {part, installed} */
        log_row(item ? MR32(item) : 0);
        if (item && !MR8(item + 4) && visual(MR32(item))) extra[ne++] = MR32(item);
    }
    int32_t o[NCFG];
    for (int i = 0; i < NCFG; i++) o[i] = -1;
    const uint32_t inv = MR32(inst + 0x758);
    for (int i = 0; i < vec_size(inv); i++){
        const uint32_t p = vec_at(inv, i);
        int replaced = 0;
        for (int j = 0; j < ne && !replaced; j++) replaced = same_name(p, extra[j]);
        if (!replaced) apply(o, p);
    }
    for (int j = 0; j < ne; j++) apply(o, extra[j]);

    static uint32_t last_w, last_obj, last_car, last_style;
    static int32_t shown[NCFG];
    const uint32_t car = MR32(w + 0x398), style = MR32(w + 0x178);
    const int fresh = w != last_w || obj != last_obj || car != last_car || style != last_style;
    if (!fresh && !memcmp(o, shown, sizeof o)) return;
    last_w = w; last_obj = obj; last_car = car; last_style = style;
    memcpy(shown, o, sizeof o);
    for (int i = 0; i < NCFG; i++) MR32(w + 0x1B8 + 4 * i) = (uint32_t)o[i];
    const uint32_t a[2] = { style, w + 0x1B8 };
    pu_guest_call(c, 0x004D1840u, obj, a, 2);
    if (dbg()){
        fprintf(stderr, "[parts] preview: %d tried on", ne);
        for (int j = 0; j < ne; j++) fprintf(stderr, " %u '%.32s'", MR16(extra[j]), (const char *)g_mem + extra[j] + 0x28);
        fprintf(stderr, "\n");
    }
}
void sub_004bffd0_orig(CPU *);
void sub_004bffd0(CPU *restrict c){
    const uint32_t w = c->ecx, live = MR8(c->esp + 4);
    sub_004bffd0_orig(c);
    if (!live || !ours(w)) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    tryon(c, w);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
