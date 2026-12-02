/* NP1 in the browser (PC wrapper/src/new_profile.cpp, _mod/docs/findings/NP1-new-profile-features.md): the four add-on cars
 * of nfs5.car (959, 928 GTS, 911 GT2, 911 GT3 Cup; availability word +204h = 2) are sold in career in their real years and
 * may enter club events, where twelve bots drive them.
 *  - Years and the 959's price go into the loaded records before every car list build (004F3E40; runtime/pu_pur.c).
 *  - The new-car dealer (004F426B) and the used market (004F811E) skip +204h = 2: the hooks there show them 1 instead.  The
 *    dealer only for a car whose model is there (006919F0, which this pass has just filled for the same record).
 *  - The tournament table is nfs5.trn for a new profile (00502FF0) and the profile's own copy for a saved one (005029F0);
 *    both get the edits, so a profile from before can enter its 959 too.  Every edit checks what it replaces.
 * The PC version's garage of five tuned cars is not here.  CAREER_CARS=0 turns all of it off.
 *
 * Browser only (user 2026-12-02): the single player car list (game types 0-2) opens with the career shop.  Stock, it holds
 * the records with +204h = 0 or 2 and the profile's garage; every other car needed the "all cars" cheat.  Now a car is also
 * there once the profile's career year has reached its first year of sale (+1F8h), and stays after the last one (+202h).
 * CAREER_UNLOCK=0 off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "decls.h"

#define ALL_CARS   0x006919E8u     /* -> vector of every nfs5.car record */
#define INSTALLED  0x006919F0u     /* -> vector of those whose model file is there */
#define CAREER_YEAR 0x005DB764u
#define TRN_TABLE  0x00691E58u
#define TRN_COUNT  0x00691E64u
#define TRN_SIZE   0xD40u
#define ALLOWED_MAX 85
#define PARTS_MAX  23

enum { C959 = 213, C928 = 214, CGT2 = 215, CGT3 = 216 };
/* the career year takes the steps of 005B8670 only: these sell new in 1988, 1993, 1996-97, 1999-2000 */
static const struct { int id, first, last, price; } RECORDS[] = {
    { C959, 1986, 1988, 420000 }, { C928, 1992, 1995, 0 }, { CGT2, 1995, 1998, 0 }, { CGT3, 1998, 2001, 0 } };
/* club events, by tournament id */
static const struct { int trn, ids[4]; } ALLOW[] = {
    { 48, { C959 } },                           /* Rally of Western Europe */
    { 53, { C959 } },                           /* Hillclimb (Golden) */
    { 54, { C959 } },                           /* Monte Carlo (Golden) */
    { 55, { C959 } },                           /* AWD Challenge */
    { 56, { C959, C928, CGT2, CGT3 } },         /* Hillclimb (Modern) */
    { 57, { C959, C928, CGT2, CGT3 } },         /* Monte Carlo (Modern) */
    { 58, { C959, C928, CGT2, CGT3 } },         /* Rally of Europe */
    { 59, { C959, CGT2 } } };                   /* Turbo Trophy */
/* the bot in a slot keeps its driver and gets another car */
static const struct { int trn, slot, was, now; } BOTS[] = {
    { 48, 4, 105, C959 }, { 53, 3, 119, C959 }, { 54, 4, 138, C959 }, { 55, 4, 144, C959 }, { 56, 0, 161, C928 }, { 56, 1, 141, CGT3 },
    { 57, 4, 168, CGT2 }, { 57, 1, 167, C928 }, { 58, 6, 124, C959 }, { 58, 2, 144, CGT3 }, { 59, 2, 185, C959 }, { 59, 5, 141, CGT2 } };

static int career_on(void){ static int on = -1; if (on < 0){ const char *e = getenv("CAREER_CARS"); on = !(e && *e == '0'); } return on; }

static uint32_t list_find(uint32_t global, int id){
    const uint32_t v = MR32(global), b = v ? MR32(v) : 0, e = v ? MR32(v + 4) : 0;
    for (uint32_t p = b; b && p < e; p += 4){ const uint32_t r = MR32(p); if (r && MR16(r) == id) return r; }
    return 0;
}

/* before 004F3E40 builds the car lists */
void pu_career_records(void){
    if (!career_on()) return;
    for (unsigned i = 0; i < sizeof RECORDS / sizeof *RECORDS; i++){
        const uint32_t r = list_find(ALL_CARS, RECORDS[i].id);
        if (!r) continue;
        MR16(r + 0x1F8) = (uint16_t)RECORDS[i].first;
        MR16(r + 0x202) = (uint16_t)RECORDS[i].last;
        if (RECORDS[i].price) MR32(r + 0x208) = (uint32_t)RECORDS[i].price;
    }
}

/* 004F426B (the dealer, eax = the record) and 004F811E (the used market): cmp cx, 2 ; je skip, cx = the record's +204h */
void pu_career_sale(CPU *c, uint32_t ip){
    if (!career_on() || (c->ecx & 0xFFFFu) != 2u) return;
    if (ip == 0x4F426Bu && !list_find(INSTALLED, MR16(c->eax))) return;
    c->ecx = (c->ecx & 0xFFFF0000u) | 1u;
}

/* 004F416D, outside career: test cx, cx ; je into the list (cx = the record's +204h, eax = the record, edi = the game type) */
void pu_career_unlock(CPU *c){
    static int on = -1;
    if (on < 0){ const char *e = getenv("CAREER_UNLOCK"); on = !(e && *e == '0'); }
    if (!on || c->edi > 2u || (c->ecx & 0xFFFFu) != 1u || MR16(c->eax + 0x1F4) != 0) return;
    if ((int16_t)MR16(c->eax + 0x1F8) <= (int)MR32(CAREER_YEAR)) c->ecx &= 0xFFFF0000u;
}

static uint32_t tournament(int id){
    const uint32_t t = MR32(TRN_TABLE), n = MR32(TRN_COUNT);
    for (uint32_t i = 0; t && n <= 200u && i < n; i++) if (MR16(t + i * TRN_SIZE) == id) return t + i * TRN_SIZE;
    return 0;
}
static void tournaments(const char *what){
    int added = 0, seated = 0;
    if (!career_on()) return;
    for (unsigned i = 0; i < sizeof ALLOW / sizeof *ALLOW; i++){
        const uint32_t t = tournament(ALLOW[i].trn);
        for (int k = 0; t && k < 4 && ALLOW[i].ids[k]; k++){
            const int id = ALLOW[i].ids[k], n = (int16_t)MR16(t + 0xDA);
            int there = 0;
            if (n < 0 || n >= ALLOWED_MAX) break;
            for (int j = 0; j < n; j++) there |= MR16(t + 0x30 + 2u * (uint32_t)j) == id;
            if (there) continue;
            MR16(t + 0x30 + 2u * (uint32_t)n) = (uint16_t)id;
            MR16(t + 0xDA) = (uint16_t)(n + 1);
            added++;
        }
    }
    for (unsigned i = 0; i < sizeof BOTS / sizeof *BOTS; i++){
        const uint32_t t = tournament(BOTS[i].trn), r = list_find(ALL_CARS, BOTS[i].now);
        if (!t || !r || BOTS[i].slot >= (int16_t)MR16(t + 0x114)) continue;
        const uint32_t o = t + 0x118 + (uint32_t)BOTS[i].slot * 0x58;
        if (MR16(o + 2) != BOTS[i].was) continue;
        MR16(o + 2) = (uint16_t)BOTS[i].now;
        /* these families take no tuning parts (0049CB50): the stock set, as a dealer's car has */
        int n = (int16_t)MR16(r + 0x3BC);
        n = n < 0 ? 0 : n > PARTS_MAX ? PARTS_MAX : n;
        memset(g_mem + o + 6, 0, 2 * PARTS_MAX);
        memcpy(g_mem + o + 6, g_mem + r + 0x3BE, 2 * (size_t)n);
        MR16(o + 4) = (uint16_t)n;
        /* one of its factory colours, the record's 16-byte layout */
        const int colours = (int16_t)MR16(r + 0x3E6);
        if (colours > 0){
            memcpy(g_mem + o + 0x34, g_mem + r + 0x3EC + 16u * (uint32_t)((BOTS[i].trn + 3 * BOTS[i].slot) % colours), 12);
            memset(g_mem + o + 0x40, 0, 4);
        }
        seated++;
    }
    if (added || seated) fprintf(stderr, "[career] %s: %d cars allowed in club events, %d bots re-seated\n", what, added, seated);
}
void sub_00502ff0_orig(CPU *);
void sub_005029f0_orig(CPU *);
void sub_00502ff0(CPU *restrict c){ sub_00502ff0_orig(c); tournaments("nfs5.trn"); }
void sub_005029f0(CPU *restrict c){ sub_005029f0_orig(c); tournaments("the profile's tournaments"); }

/* ECON1 (user 2026-12-02): the used-car money glitch, buy a wrecked car, repair it, sell it, ~18-20 % profit every time.
 *  1. The car's value (004F8E50) took damage off twice: the parts lose exactly the repair price (00518220 vs 00518880),
 *     and a table by condition took -1..-26 % of the base price more.  That table is zeroed in patches/exe_v35.txt.
 *  2. An offer for the player's car (004F7E90, run at once by SELLCAR) could be over the car's value: the asking price
 *     itself when it scored well (rare old cars with low mileage got +15..25 points), or the value +3 %, so selling the
 *     car again and again fished for more.  Offers are capped at the value now.
 * ECON_FIX=0 turns 2 off (1 is in the EXE). */
#define MARKET 0x00691B88u     /* -> vector of the used market's cars, the player's own ones too (+6A0h = 1) */
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
static int econ_on(void){ static int v = -1; if (v < 0){ const char *e = getenv("ECON_FIX"); v = !(e && *e == '0'); } return v; }
void sub_004f7e90_orig(CPU *);
void sub_004f7e90(CPU *restrict c){
    sub_004f7e90_orig(c);
    if (!econ_on()) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const uint32_t v = MR32(MARKET), b = v ? MR32(v) : 0, n = v ? (MR32(v + 4) - b) / 4 : 0;
    for (uint32_t i = 0; i < n && i < 256u; i++){
        const uint32_t car = MR32(b + 4 * i);
        if (!car || !MR8(car + 0x6A0) || !MR8(car + 0x692)) continue;      /* the player's car with an offer */
        const int32_t value = (int32_t)pu_guest_call(c, 0x004F8E50u, 0, &car, 1);
        if (value >= 0 && (int32_t)MR32(car + 0x694) > value) MR32(car + 0x694) = (uint32_t)value;
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
