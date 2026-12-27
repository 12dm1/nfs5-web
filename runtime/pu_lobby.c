/* HPNET1 (user 2026-12-25): the online lobby's list of games shows which one races, and joining it says to wait.
 *  - The server puts 1 at +37h of a game's record while its race runs (2: a private lobby, runtime/pu_online.c) (web/online/netgather.mjs gameEntry; the byte is unused
 *    in the stock record).
 *  - The list's last column (004BA030) is the game's state instead of its version, which is the same for everybody here:
 *    open, racing, full. The heading (string 16315 of udpip.lay) is "STATUS".
 *  - JOIN and a double click (0050AA80, 0050B6A0) ask 004B9DA0 whether the selected game is full and show string 286, "Sorry,
 *    that game is full.". A racing game is refused there too, with a text of its own: the server's refusal came as an error
 *    code that dropped the connection to it.
 *  - "notice <text>" on the server's control line (a join refused at the last moment, the creator gone) opens the game's own
 *    message window once the lobby is on the screen.
 *  - The list of cars for a race (zMergedList.Car: the garage, then the stock cars) steps over the garage cars this version
 *    does not have: a PC profile with cars added there keeps their whole records ('96 911 GT1, '69 917, '87 Slantnose), the
 *    models are not here. The game refuses a race with one by a window (004D5730, READY 0050A390) - online for everybody, while
 *    one player had such a car nobody got ready. They stay in the garage and in the saved profile.
 *  - A joiner's page of a "24 hours" game (user 2026-12-25) shows the race time, not a number of laps: the laps row of that
 *    mode is the time (runtime/nettest.c duration_tick), its row comes with the creator's settings (record 0F, 00699FB4).
 *  - The damage setting is on the room's own page (user 2026-12-25; tools/lobby_layouts.py) and is the creator's for everybody:
 *    Game.Damage was the one setting of the race that was not sent while the room is open. The creator's gets the record's
 *    number (+08 = 20h) and "send it when it changes" (+0C = 1) as Comms.Positional has them; the joiner's page shows what came
 *    (Comms.Data's unused TRACKTRAFFIC: a text that is asked for all the time, Game.Damage's own is not). When traffic comes
 *    to the online game (user: much later) and needs that text itself, the damage line needs another one. */
#include <stdio.h>
#include <string.h>
#include "cpu.h"
#include "decls.h"

uint32_t gheap_alloc(int heap, uint32_t n, int zero);
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);

#define COMMS      0x00628C70u
#define STR_FULL   286u
#define STR_VER    16315u
#define GAME_FULL  8u                 /* 004B9E39 */
#define STR_DAMAGE 30195u             /* the joiner's page: tools/lobby_layouts.py */
#define STR_TIME   30196u
#define REC_DAMAGE 0x20u              /* the race's settings (005D1E48..): 00657A2C */

enum { T_STATUS, T_WAIT, T_OPEN, T_RACING, T_FULL, T_DAMAGE, T_TIME, T_MODE, T_PRIVATE, T_COUNT };
static const char *const k_text[T_COUNT] = { "STATUS", "Race in progress. Please wait a moment and join!", "Open", "Racing", "Full",
                                              "damage:", "race time:", "Choose the kind of race", "Private" };
static uint32_t g_text[T_COUNT];
static int g_racing;                  /* the last refusal was for a race that runs */
static uint32_t g_notice;             /* guest: the text waiting for the lobby screen */
static int g_notice_on;

static uint32_t text(int k){
    if (!g_text[k]){ g_text[k] = gheap_alloc(1, (uint32_t)strlen(k_text[k]) + 1, 1); strcpy((char *)g_mem + g_text[k], k_text[k]); }
    return g_text[k];
}

/* 004E06D0's override (pu_ext.c): a string of ours, or 0 */
uint32_t pu_lobby_string(uint32_t id){
    if (id == STR_VER) return text(T_STATUS);
    if (id == STR_DAMAGE) return text(T_DAMAGE);
    if (id == STR_TIME) return text(T_TIME);
    if (id == 1094u) return text(T_MODE);             /* the MODE box's help was about data exchange */
    if (id == STR_FULL && g_racing) return text(T_WAIT);
    return 0;
}

/* 004E06D0's override (pu_ext.c): another string's id for this one, before the texts are looked up.  The joiner's page asks for
 * the laps in 0050BC20 (Comms.Data TRACKLAPS: the row's number, or 299 "N/A" on a point to point track) with edi behind the
 * name it has just compared; its label is string 13119 */
static uint32_t g_laps_label; static int g_laps_time;   /* its "laps:" label (REAL.LABEL), and whether that says the race time */
uint32_t pu_lobby_string_id(CPU *c, uint32_t id){
    const uint32_t ret = MR32(c->esp);
    if (id == 13119u && ret == 0x004E6705u){ g_laps_label = c->ebx; g_laps_time = MR32(0x00657408u) == 4u; return g_laps_time ? STR_TIME : id; }
    if (ret == 0x0050C00Du && c->edi == 0x005D73D4u + 12u) return MR32(0x00657A2Cu) ? 704u : 705u;       /* TRACKTRAFFIC, no page's: "on", "off" */
    if (MR32(0x00657408u) != 4u) return id;
    const uint32_t row = MR32(0x00699FB4u);
    if (ret == 0x0050C00Du && c->edi == 0x005D73C8u + 9u && row < 4u) return 30107u + row;   /* "3 minutes".. */
    return id;
}

/* the frontend's tick: the creator's page (1), the joiner's page (2), a screen out of the room (-1), another one (0);
 * damage = the Game.Damage accessor */
void pu_lobby_room(CPU *c, int page, uint32_t damage){
    if (damage && page == 1 && MR32(damage + 8u) != REC_DAMAGE){
        MR32(damage + 8u) = REC_DAMAGE; MR32(damage + 0xCu) = 1u;
        const uint32_t now = pu_guest_call(c, MR32(MR32(damage) + 0x28u), damage, NULL, 0);
        pu_guest_call(c, MR32(MR32(damage) + 0x2Cu), damage, &now, 1);                    /* the same row again: sends it */
    } else if (damage && (page == 2 || page < 0) && MR32(damage + 8u) == REC_DAMAGE) MR32(damage + 8u) = MR32(damage + 0xCu) = 0;
    if (page != 2){ if (page < 0) g_laps_label = 0; return; }
    if (g_laps_label && g_laps_time != (MR32(0x00657408u) == 4u)){
        const uint32_t l = g_laps_label;
        pu_guest_call(c, 0x004E66E0u, l, NULL, 0);                    /* its text again (string id +208), measured: width +98 */
        MR32(l + 0x58u) = MR32(l + 0x1B4u) = 0u - MR32(l + 0x98u); MR32(l + 0x1BCu) = 0;      /* align=2: ends at its place */
    }
}

/* the record of the list's row, 0 = none (as 004B9DA0 walks it) */
static uint32_t game_row(int row){
    const uint32_t k = MR32(COMMS), head = k && MR32(k + 8) && !MR8(k + 0xBF) ? MR32(k + 0x25C) : 0;
    int i = 0;
    for (uint32_t p = head ? MR32(head) : 0; p && p != head && i < 256; p = MR32(p), i++) if (i == row) return MR32(p + 8);
    return 0;
}

/* 004B9DA0, thiscall(the list's accessor): al = 1 the selected game cannot be joined (full, or gone) */
void sub_004b9da0_orig(CPU *);
void sub_004b9da0(CPU *restrict c){
    const uint32_t acc = c->ecx;
    sub_004b9da0_orig(c);
    g_racing = 0;
    if (c->eax & 0xFFu) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx;
    const uint32_t rec = game_row((int)pu_guest_call(c, MR32(MR32(acc) + 0x28u), acc, NULL, 0));
    c->eax = eax; c->ecx = ecx; c->edx = edx;
    if (!rec || !(MR8(rec + 0x37) & 1u)) return;
    g_racing = 1;
    c->eax |= 1u;
    fprintf(stderr, "[lobby] join refused here: \"%.31s\" is racing\n", (const char *)g_mem + rec + 0x4C);
}

/* ---- the cars for a race: 004F49F0(row) picks one, 004F4DB0 counts them again; thiscall, +18 the row picked, +28 the garage's
 * list (+2C returns its vector of cars, each +4 the car's record), +2C the stock cars'; 004F4450(id): is it here ---- */
#define CARS_HERE 0x006919F0u
void sub_004f49f0_orig(CPU *);
void sub_004f4db0_orig(CPU *);
static int garage(CPU *c, uint32_t list, uint32_t *first){
    const uint32_t own = MR32(list + 0x28u), v = own ? pu_guest_call(c, MR32(own + 0x2Cu), 0, NULL, 0) : 0;
    *first = v ? MR32(v) : 0;
    return *first ? (int)(MR32(v + 4u) - *first) / 4 : 0;
}
static int car_here(CPU *c, uint32_t first, int n, int row){
    if (row < 0 || row >= n || !MR32(CARS_HERE)) return 1;
    const uint32_t car = MR32(first + 4u * (uint32_t)row), id = car ? MR16(car + 4u) : 0;
    return !car || (pu_guest_call(c, 0x004F4450u, 0, &id, 1) & 0xFFu) != 0;
}
/* the row to pick for `want`: itself, or the next one that way (the first stock car at the latest) */
static int car_row(CPU *c, uint32_t list, int want){
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    uint32_t first;
    const int n = garage(c, list, &first), step = want < (int)MR32(list + 0x18u) ? -1 : 1;
    int row = want;
    while (!car_here(c, first, n, row)) row += step;
    if (row < 0) for (row = want + 1; !car_here(c, first, n, row); ) row++;
    if (row != want){
        static int said;
        if (said < 8){ said++; fprintf(stderr, "[lobby] garage car %d '%.40s' is not in this version: row %d instead\n", want,
                                       (const char *)g_mem + MR32(first + 4u * (uint32_t)want) + 6u, row); }
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
    return row;
}
void sub_004f49f0(CPU *restrict c){
    void pu_lastcar_set(CPU *c, uint32_t from, uint32_t row);
    const uint32_t from = MR32(c->esp), row = MR32(c->esp + 4u);
    MR32(c->esp + 4u) = (uint32_t)car_row(c, c->ecx, (int)MR32(c->esp + 4u));
    sub_004f49f0_orig(c);
    pu_lastcar_set(c, from, row);                         /* the menus' own "first row" (runtime/pu_lastcar.c) */
}
void sub_004f4db0(CPU *restrict c){                      /* the row that was picked may be one of them: a profile just loaded */
    const uint32_t list = c->ecx;
    static int nested;
    sub_004f4db0_orig(c);
    if (nested) return;
    const int was = (int)MR32(list + 0x18u), row = car_row(c, list, was);
    if (row == was) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip, a = (uint32_t)row;
    nested = 1;
    pu_guest_call(c, 0x004F49F0u, list, &a, 1);
    nested = 0;
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* hook 004BA2B4: ebp = the row's version text (record +8C); the row's colour stays (black: the picked row's bar is red) */
void pu_lobby_row(CPU *c){
    const uint32_t rec = c->ebp - 0x8Cu;
    const int k = MR8(rec + 0x37) & 1u ? T_RACING : MR32(rec + 0x48) >= GAME_FULL ? T_FULL : MR8(rec + 0x37) & 2u ? T_PRIVATE : T_OPEN;    /* 2: ON3, pu_online.c */
    c->ebp = text(k);
    static int said[T_COUNT];
    if (!said[k]){ said[k] = 1; fprintf(stderr, "[lobby] a game in the list is shown as %s\n", k_text[k]); }
}

/* a control line of the server: 1 = it was ours (nettest.c career_tick) */
int pu_lobby_control(const char *line){
    if (strncmp(line, "notice ", 7)) return 0;
    if (!g_notice) g_notice = gheap_alloc(1, 256, 1);
    snprintf((char *)g_mem + g_notice, 256, "%s", line + 7);
    g_notice_on = 1;
    return 1;
}
/* the frontend's tick: in_lobby = seconds the lobby screen has been up, < 0 another screen */
void pu_lobby_tick(CPU *c, double in_lobby){
    if (!g_notice_on || in_lobby < 0.4) return;
    g_notice_on = 0;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const uint32_t alloc[2] = { 0x100, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) };
    const uint32_t box = pu_guest_call(c, 0x0059EFC0u, 0, alloc, 2);
    if (box){
        const uint32_t ctor[2] = { g_notice, 0 };             /* 005135B0(text, 0): the window of 0050A300's "you need this car" */
        pu_guest_call(c, 0x005135B0u, box, ctor, 2);
        pu_guest_call(c, MR32(MR32(box) + 0x34u), box, NULL, 0);
        fprintf(stderr, "[lobby] notice: %s\n", (const char *)g_mem + g_notice);
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
