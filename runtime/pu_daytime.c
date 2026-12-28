/* TOD1 + TOD3 (user 2026-12-26): the time of day of a race, picked in the menus (docs/tasks/TOD1-time-of-day.md), and "(day)" /
 * "(night)" behind the track's name (docs/research/TOD3-track-name-screens.md, the user's answers at its end).
 *
 * A row is a list of strings as the direction and the laps are (004BB680, vt 005B518C: +08 its record number online, +0C
 * send it when it changes, +14 rows, +18 the row, +24 / +28 the rows' string ids).  As the game has "Track1.Direction" ..
 * "Track7.Direction" - the first for the quick race, the online game and a knockout's first race, the others for its next races -
 * and "Knockout.Direction", which stands for the picked line of the knockout's table, there are "Track<n>.TimeOfDay" and
 * "Knockout.TimeOfDay" (boxes: tools/daytime_layouts.py).
 *   day, night   every track; it starts with the track's own light (Monte Carlo: night), and each track remembers its own choice
 *   night        Zone Industrielle: night only
 *   day-night    the "24 hours" mode: the clock runs
 * What a track remembers (a knockout's lines change nothing there) is a row of its own, "TimeOfDay.<folder>" (0 its own light,
 * 1 the other one): the game keeps every row in the player's profile by its name, so a new track changes nothing for the others.
 * Single player: the race setup (004ECF00 asks 004FC0B0 for the track) of a quick race, a hot pursuit, a quick knockout or a knockout
 * keeps the row; the career and the factory driver have the track's own light.
 * Online: the creator's row goes to everybody as the race's record 1Fh (FOG: 00657A28, which nothing in the game reads), as
 * the damage does (pu_lobby.c); the server puts it into the list of games (record +36: 1 day, 2 night; netgather.mjs gameEntry).
 * runtime/pu_lemans.c asks pu_daytime_hour() for the race's hour: the light, the sky, the sun and the lamps are those of the
 * "24 hours" mode, standing still.
 *
 *   PU_TOD=0|1     tests: day | night for every race
 *   PU_TOD_HOUR=h  tests: this hour in place of the row's own
 *   TRACKNAMELOG=1 tests: who asks for a track's name */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "cpu.h"

uint32_t gheap_alloc(int heap, uint32_t n, int zero);
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
int pu_night_day_track(const char *dir);       /* runtime/pu_night.c: a night track with a made day */
int pur_menu_duration_on(void);                /* runtime/ext/pur_hot_pursuit_menu.cpp: the "24 hours" mode is set up */

#define COMM_MODE  0x00657404u
#define RACE_MODE  0x006573E8u
#define NET_RMODE  0x00657408u
#define ACC_MAP    0x0065B3A8u
#define VT_LIST    0x005B518Cu
#define REC_TIME   0x1Fu
#define TRACKS     0x00691D04u        /* the frontend's track list: a vector of records, +4 the name's id, +8 the folder */
#define ALL_TRACKS 0x00691D00u        /* all of them, before the career's locked ones are taken out */
#define KO_RUNS    0x00690410u        /* a knockout runs (byte), +4 = its race, 0 the first */

enum { T_DAY, T_NIGHT, T_ROWS };
enum { K_DAY, K_NIGHT, K_FIXED, K_CLOCK, K_NONE };   /* the kinds of track: see above */
#define ID_ROW     30121u             /* day, night */
#define ID_CLOCK   30123u
#define ID_LABEL   30124u
#define ID_HELP    30125u
#define ID_SHORT   30126u             /* "time": the small box of the lobby */
#define ID_CLOCK2  30127u             /* "24 h", for the small box */
static const char *const k_text[7] = { "day", "night", "day-night", "time of day", "Specify the time of day.", "time", "24 h" };
static const double k_hour[T_ROWS] = { 12.0, 1.0 };

#define SLOTS 7
/* Track1 .. Track7: the game's track list, our row, and what they show */
static struct { uint32_t track, time; char dir[40]; int kind, row; } g_slot[SLOTS];
static struct { char dir[40]; int kind, other; uint32_t acc; } g_pref[128];      /* each track: its kind and what it remembers */
static int g_prefs;
static int g_single = -1, g_net = -1;          /* the race's row: a single player race, the online game; -1 = the track's own light */
static uint32_t g_type;                        /* the menus' kind of race: "Game.GameType", as pu_daytime_setup's */
static uint32_t g_loop, g_career;              /* the quick knockout's track list, the career's */
static uint32_t g_ko, g_line;                  /* "Knockout.TimeOfDay", "Knockout.TrackNumber" */
static uint32_t g_tab[3];                      /* guest: the rows' ids (all, night, 24 hours) */

static uint32_t guest_text(const char *s){
    const uint32_t n = (uint32_t)strlen(s) + 1u, p = gheap_alloc(1, n, 1);
    memcpy(g_mem + p, s, n);
    return p;
}

/* 004E06D0's override (pu_ext.c): a string of ours, or 0 */
uint32_t pu_daytime_string(uint32_t id){
    static uint32_t copy[7];
    if (id < ID_ROW || id > ID_CLOCK2) return 0;
    const uint32_t k = id - ID_ROW;
    if (!copy[k]) copy[k] = guest_text(k_text[k]);
    return copy[k];
}

/* a track's place in g_pref, by its folder */
static int pref_of(const char *dir){
    static int last;
    if (last < g_prefs && !strcasecmp(g_pref[last].dir, dir)) return last;
    for (int i = 0; i < g_prefs; i++) if (!strcasecmp(g_pref[i].dir, dir)) return last = i;
    if (g_prefs == 128) return 0;
    const int i = g_prefs++;
    snprintf(g_pref[i].dir, sizeof g_pref[i].dir, "%s", dir);
    g_pref[i].kind = !strcasecmp(dir, "industrial") ? K_FIXED : pu_night_day_track(dir) ? K_NIGHT : K_DAY;
    return last = i;
}
static int kind_of(const char *dir){ return g_pref[pref_of(dir)].kind; }
static int own_row(const char *dir){ return kind_of(dir) == K_DAY ? T_DAY : T_NIGHT; }
static int pref_row(const char *dir){ const int i = pref_of(dir); return g_pref[i].kind == K_FIXED ? T_NIGHT : own_row(dir) ^ g_pref[i].other; }

/* TRACKNAMELOG=1: who asks for a track's name (004E06D0's caller), each place once a screen */
void pu_daytime_name_log(CPU *c, uint32_t id){
    static int on = -1; static struct { uint32_t ret, id; } seen[64]; static int n;
    if (on < 0) on = getenv("TRACKNAMELOG") != NULL;
    if (!on) return;
    const uint32_t v = MR32(TRACKS), b = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0;
    for (uint32_t p = b; b && p < e; p += 4u){
        const uint32_t r = MR32(p), base = r ? MR32(r + 4u) : 0;
        for (uint32_t k = 0; base && k < 4u; k++) if (id == base + 20u * k){
            const uint32_t ret = MR32(c->esp);
            for (int i = 0; i < n; i++) if (seen[i].ret == ret && seen[i].id == id) return;
            seen[n % 64].ret = ret; seen[n % 64].id = id; if (n < 64) n++;
            fprintf(stderr, "[trackname] %s +%u from %08x (then %08x %08x %08x %08x)\n", (const char *)g_mem + r + 8u, 20u * k, ret, MR32(c->esp + 4u), MR32(c->esp + 8u),
                    MR32(c->esp + 12u), MR32(c->esp + 16u));
            return;
        }
    }
}

/* is this race of the career's event driven the other way?  At the call from the list of races (004FCD80): [esp+20] = the event's
 * id, edi = the race.  The events (nfs5.trn): 35 of 0xD40 bytes at [00691E58], id (int16) +0, the races +3A0, 0xA4 each, direction +4 */
static int event_reverse(CPU *c){
    const uint32_t id = MR32(c->esp + 0x20u) & 0xFFFFu, race = c->edi, n = MR32(0x00691E64u);
    uint32_t ev = MR32(0x00691E58u);
    if (!ev || n > 256u || race >= 15u) return 0;
    for (uint32_t i = 0; i < n; i++, ev += 0xD40u) if (MR16(ev) == id) return MR32(ev + 0x3A0u + 0xA4u * race + 4u) == 1u;
    return 0;
}

/* a long line of that list ("ZONE INDUSTRIELLE (REVERSE, NIGHT)") would leave the oval: narrower letters.  The text's scale across
 * is on the stack already, [esp+8]; it is the font's (00536CE0) and the last line's counts for the whole list, so every line gets
 * the scale of the event's longest one */
static void evolution_width(CPU *c, uint32_t text){
    static uint32_t event; static size_t longest;
    const uint32_t id = MR32(c->esp + 0x20u);
    const size_t len = strlen((const char *)g_mem + text);
    if (id != event){ event = id; longest = 0; }
    if (len > longest) longest = len;
    float x = 25.0f / (float)longest;
    if (longest > 25u && MR32(c->esp + 8u) == 0x3F800000u) memcpy(g_mem + c->esp + 8u, &x, 4);
}

/* "(day)" / "(night)" behind a track's name, by the place that asks for it (the user's answers: closed boxes, plates, the knockout's
 * table, the career's lists and the online pages; not the rows of an open list, the test drive, the records or "24 hours").
 * 0 = the plain name */
uint32_t pu_daytime_track_name(CPU *c, uint32_t id){
    static struct { uint32_t id, text; int row, rev; } made[512]; static int n;
    const uint32_t ret = MR32(c->esp);
    uint32_t list = 0;
    switch (ret){
    case 0x004FA58Cu: if (MR32(c->esp + 16u) != 0x004BC4E9u) return 0;           /* the list's row that is picked, long; the open list asks for all */
        /* fall through */
    case 0x004FA84Eu: case 0x004FA60Fu: list = c->esi; break;                    /* (SHORT); the knockout's table, upper case */
    case 0x005069B6u: case 0x004FCFC3u:                                          /* the career's race info and its event's races */
    case 0x0050C00Du: case 0x004BA23Fu: break;                                   /* the joiner's page, the list of games */
    default: return 0;
    }
    int slot = -1;
    if (list && list != g_career){
        if (list == g_loop) slot = 0;
        for (int i = 0; i < SLOTS && slot < 0; i++) if (list == g_slot[i].track) slot = i;
        if (slot < 0) return 0;
    }
    const uint32_t v = MR32(TRACKS), b = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0;
    for (uint32_t p = b; b && p < e; p += 4u){
        const uint32_t r = MR32(p), base = r ? MR32(r + 4u) : 0;
        if (!base || id < base || id > base + 60u || (id - base) % 20u) continue;
        const char *const dir = (const char *)g_mem + r + 8u;
        const int fixed = kind_of(dir) == K_FIXED;
        int row = own_row(dir);
        if (slot >= 0){
            if (g_slot[slot].kind == K_CLOCK) return 0;
            if (!fixed) row = !strcasecmp(g_slot[slot].dir, dir) ? g_slot[slot].row : pref_row(dir);
        } else if (ret == 0x0050C00Du){
            if (MR32(NET_RMODE) == 4u || (!fixed && g_net < 0)) return 0;
            if (!fixed) row = g_net;
        } else if (ret == 0x004BA23Fu){
            const uint32_t rec = c->ebp;                                         /* the game's record (netgather.mjs gameEntry) */
            if (MR8(rec + 0x35u) == 4u || (!fixed && (MR8(rec + 0x36u) < 1u || MR8(rec + 0x36u) > 2u))) return 0;
            if (!fixed) row = MR8(rec + 0x36u) - 1;
        }
        const int rev = ret == 0x004FCFC3u && event_reverse(c);
        for (int i = 0; i < n; i++) if (made[i].id == id && made[i].row == row && made[i].rev == rev){
            if (ret == 0x004FCFC3u) evolution_width(c, made[i].text);
            return made[i].text;
        }
        /* the career's list has the long names; "MONTE CARLO CIRCUIT 2 (NIGHT)" ran over the edge there: the short one */
        const uint32_t from = ret == 0x004FCFC3u ? base + 60u : id;
        const uint32_t plain = pu_guest_call(c, 0x004E06D0u, 0, &from, 1);       /* its caller is none of the above: the plain name */
        const int upper = id == base + 60u || id == base + 20u;
        char s[96]; snprintf(s, sizeof s, "%s (%s%s)", (const char *)g_mem + plain, rev ? "REVERSE, " : "", upper ? row ? "NIGHT" : "DAY" : k_text[row]);
        const uint32_t t = guest_text(s);
        if (n < 512){ made[n].id = id; made[n].row = row; made[n].rev = rev; made[n].text = t; n++; }
        if (ret == 0x004FCFC3u) evolution_width(c, t);
        return t;
    }
    return 0;
}

/* the knockout's table draws the lines between its columns 113, 164 and 204 from its left edge (004FA190; hooks after each sum,
 * ebx = the table's width as a float).  tools/daytime_layouts.py makes it wider to the left: the lines stay with their columns */
uint32_t pu_daytime_table(uint32_t width){ float w; memcpy(&w, &width, 4); return w > 217.0f && w < 640.0f ? (uint32_t)w - 217u : 0u; }

/* ---- the row in the menus ---- */
static uint32_t vcall(CPU *c, uint32_t obj, uint32_t off, const uint32_t *a, int n){ return pu_guest_call(c, MR32(MR32(obj) + off), obj, a, n); }
static uint32_t find(CPU *c, uint32_t name){ return pu_guest_call(c, 0x004B7AB0u, 0, &name, 1); }

static uint32_t new_row(CPU *c, uint32_t name){
    const uint32_t mem[2] = { 0x2C, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) }, acc = pu_guest_call(c, 0x0059EFC0u, 0, mem, 2);
    const uint32_t a[7] = { name, 0, g_tab[0], 0, 0, 0, 0 };
    return acc ? pu_guest_call(c, 0x004BB680u, acc, a, 7) : 0;
}
static void rows(uint32_t acc, int kind){
    MR32(acc + 0x24u) = MR32(acc + 0x28u) = g_tab[kind == K_CLOCK ? 2 : kind == K_FIXED ? 1 : 0];
    if (kind == K_CLOCK) MR32(acc + 0x28u) += 8u;                      /* (SHORT), the small box: "24 h" */
    MR32(acc + 0x14u) = kind <= K_NIGHT ? (uint32_t)T_ROWS : 1u;
}
static void remember(int pref, int other){
    g_pref[pref].other = other;
    if (g_pref[pref].acc) MR32(g_pref[pref].acc + 0x18u) = (uint32_t)other;
}

/* our rows go with the frontend's own; made again they have what they had.  0 = the frontend has no track settings now */
static int make(CPU *c){
    static uint32_t name[SLOTS], ko_name, pref_name[128];
    if (!MR32(ACC_MAP) || !find(c, 0x005DB0E0u)) return 0;             /* "Track1.Track" */
    if (!name[0]){
        for (int i = 0; i < SLOTS; i++){ char s[24]; snprintf(s, sizeof s, "Track%d.TimeOfDay", i + 1); name[i] = guest_text(s); }
        ko_name = guest_text("Knockout.TimeOfDay");
        const uint32_t t = gheap_alloc(1, 4u * 7u, 1);          /* day, night, 0, day-night, 0, 24 h, 0 */
        MR32(t) = ID_ROW; MR32(t + 4u) = ID_ROW + 1u; MR32(t + 12u) = ID_CLOCK; MR32(t + 20u) = ID_CLOCK2;
        g_tab[0] = t; g_tab[1] = t + 4u; g_tab[2] = t + 12u;
    }
    if (find(c, name[0])) return 1;
    for (int i = 0; i < SLOTS; i++){
        g_slot[i].track = find(c, 0x005DB0E0u - 0x10u * (uint32_t)i);  /* "Track1.Track" .. "Track7.Track" */
        g_slot[i].time = new_row(c, name[i]);
        if (!g_slot[i].track || !g_slot[i].time) return 0;
        g_slot[i].kind = K_NONE;
    }
    g_loop = find(c, 0x005DB008u); g_career = find(c, 0x005DB01Cu); g_line = find(c, 0x005D99DCu);
    const uint32_t mem[2] = { 0x28, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) }, a[2] = { ko_name, g_slot[0].time };
    g_ko = pu_guest_call(c, 0x0059EFC0u, 0, mem, 2);
    if (g_ko) g_ko = pu_guest_call(c, 0x004B8580u, g_ko, a, 2);
    const uint32_t v = MR32(ALL_TRACKS), b = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0;
    for (uint32_t p = b; b && p < e; p += 4u) if (MR32(p)) pref_of((const char *)g_mem + MR32(p) + 8u);
    for (int i = 0; i < g_prefs; i++){
        if (g_pref[i].kind == K_FIXED) continue;
        if (!pref_name[i]){ char s[40]; snprintf(s, sizeof s, "TimeOfDay.%.28s", g_pref[i].dir); pref_name[i] = guest_text(s); }
        g_pref[i].acc = find(c, pref_name[i]);
        if (!g_pref[i].acc) g_pref[i].acc = new_row(c, pref_name[i]);
        remember(i, g_pref[i].other);
    }
    fprintf(stderr, "[tod] rows made: %d tracks\n", g_prefs);
    return 1;
}

static const char *slot_dir(CPU *c, int i){
    const uint32_t t = !i && g_type == 1u ? g_loop : g_slot[i].track, rec = t ? pu_guest_call(c, 0x004FA690u, t, NULL, 0) : 0;
    return rec ? (const char *)g_mem + rec + 8u : NULL;
}
/* the row follows its track, the track remembers its row; loaded = the profile's row, -1 = none */
static void sync_slot(CPU *c, int i, int fresh, int loaded){
    const uint32_t acc = g_slot[i].time;
    const char *const dir = slot_dir(c, i);
    if (!dir) return;
    const int kind = !i && pur_menu_duration_on() ? K_CLOCK : kind_of(dir), row = (int)MR32(acc + 0x18u);
    if (!fresh && kind == g_slot[i].kind && !strcasecmp(dir, g_slot[i].dir)){
        if (kind > K_NIGHT || row == g_slot[i].row || row < 0 || row >= T_ROWS) return;
        g_slot[i].row = row;
        if (g_type != 2u) remember(pref_of(dir), row != own_row(dir));             /* a knockout's line is its own */
        fprintf(stderr, "[tod] picked: Track%d %s %s\n", i + 1, dir, k_text[row]);
        return;
    }
    /* the same track after the frontend came back: its row stays (a knockout may have a track twice, by day and by night) */
    const int same = g_slot[i].kind == K_NONE && !strcasecmp(dir, g_slot[i].dir) && kind <= K_NIGHT;
    const uint32_t to = kind > K_NIGHT ? 0u : (uint32_t)(loaded >= 0 && loaded < T_ROWS ? loaded : same ? g_slot[i].row : pref_row(dir));
    snprintf(g_slot[i].dir, sizeof g_slot[i].dir, "%s", dir);
    g_slot[i].kind = kind; g_slot[i].row = kind <= K_NIGHT ? (int)to : T_NIGHT;
    rows(acc, kind);
    vcall(c, acc, 0x2Cu, &to, 1);
    fprintf(stderr, "[tod] Track%d %s: %s\n", i + 1, dir, k_text[kind == K_CLOCK ? 2 : g_slot[i].row]);
}

/* every frame of the frontend (nettest.c): page = 1 the creator's page of an online game, 2 a joiner's, -1 a screen out of
 * the room, 0 any other */
void pu_daytime_tick(CPU *c, int page){
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    if (make(c)){
        const uint32_t type = find(c, 0x005CD698u), acc = g_slot[0].time;             /* "Game.GameType" */
        g_type = type ? vcall(c, type, 0x28u, NULL, 0) : 0;
        for (int i = 0; i < (g_type == 2u ? SLOTS : 1); i++) sync_slot(c, i, 0, -1);
        if (g_type == 2u && g_ko && g_line){                                          /* the picked line of the knockout's table */
            const uint32_t line = vcall(c, g_line, 0x28u, NULL, 0);
            if (line < SLOTS) MR32(g_ko + 0x24u) = g_slot[line].time;
        }
        if (page == 1 && MR32(acc + 8u) != REC_TIME){
            MR32(acc + 8u) = REC_TIME; MR32(acc + 0xCu) = 1u;
            const uint32_t r = MR32(acc + 0x18u);
            vcall(c, acc, 0x2Cu, &r, 1);                               /* the same row again: sends it */
        } else if ((page == 2 || page < 0) && MR32(acc + 8u) == REC_TIME) MR32(acc + 8u) = MR32(acc + 0xCu) = 0;
        /* out of the room: the next room's record comes while the list of games is still up, so only once */
        static int in_room;
        if (page > 0) in_room = 1;
        else if (page < 0 && in_room){ in_room = 0; g_net = -1; }
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* 004B7FD0: the rows of a profile, by their names.  Ours have to be there, with both rows, and a profile without them (an older
 * version's) leaves the tracks their own light */
void sub_004b7fd0_orig(CPU *);
void sub_004b7fd0(CPU *restrict c){
    uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const int on = make(c);
    if (on){
        for (int i = 0; i < SLOTS; i++){ rows(g_slot[i].time, K_DAY); MR32(g_slot[i].time + 0x18u) = ~0u; }
        for (int i = 0; i < g_prefs; i++) if (g_pref[i].acc) remember(i, 0);
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
    sub_004b7fd0_orig(c);
    if (!on || !make(c)) return;
    eax = c->eax; ecx = c->ecx; edx = c->edx; eip = c->eip;
    int n = 0;
    for (int i = 0; i < g_prefs; i++) if (g_pref[i].acc){ remember(i, MR32(g_pref[i].acc + 0x18u) == 1u); n += g_pref[i].other; }
    const uint32_t type = find(c, 0x005CD698u);
    g_type = type ? vcall(c, type, 0x28u, NULL, 0) : 0;
    for (int i = 0; i < SLOTS; i++) sync_slot(c, i, 1, (int)MR32(g_slot[i].time + 0x18u));
    fprintf(stderr, "[tod] profile read: %d tracks not in their own light\n", n);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* 0050D570, the knockout's "make random list": the time of day too */
void sub_0050d570_orig(CPU *);
void sub_0050d570(CPU *restrict c){
    sub_0050d570_orig(c);
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    if (make(c)) for (int i = 0; i < SLOTS; i++) sync_slot(c, i, 1, (int)(pu_guest_call(c, 0x005A17C9u, 0, NULL, 0) >> 4 & 1u));
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* a record of the online game's settings came (pu_net.c 004B4B80) */
void pu_daytime_record(uint32_t row){
    if (g_net != (int)row) fprintf(stderr, "[tod] online: row %d\n", (int)row);
    g_net = row < T_ROWS ? (int)row : -1;
}

/* the race setup (pu_pur.c 004FC0B0): 0 a quick race, a hot pursuit or 24 hours, 1 a quick knockout, 2 a knockout, 3 an online
 * game, 4 / 5 the career */
void pu_daytime_setup(uint32_t ret, int type){
    if (ret != 0x004ED2BAu && ret != 0x004ED1DEu) return;       /* 004ECF00 builds the race; the other callers read the track for the menus */
    const uint32_t i = type == 2 && MR8(KO_RUNS) ? MR32(KO_RUNS + 4u) : 0u;
    const int row = type >= 0 && type <= 2 && i < SLOTS && g_slot[i].kind <= K_NIGHT ? g_slot[i].row : -1;
    fprintf(stderr, "[tod] race setup of type %d, race %u: %s\n", type, i + 1u,
            type == 3 ? g_net < 0 ? "no row from the creator" : k_text[g_net] : row < 0 ? "own light" : k_text[row]);
    g_single = row;
}

/* the hour a race on this track (its folder) stands still at; -1 = the track's own light */
double pu_daytime_hour(const char *dir){
    static int env = -2; static double env_h = -1.0;
    if (env == -2){ const char *e = getenv("PU_TOD"); env = e && *e >= '0' && *e <= '1' ? *e - '0' : -1;
                    e = getenv("PU_TOD_HOUR"); if (e && *e) env_h = atof(e); }
    const int net = MR32(COMM_MODE) != 0u && MR32(RACE_MODE) == 3u, row = env >= 0 ? env : net ? g_net : g_single, kind = kind_of(dir);
    if (row < 0 || kind == K_FIXED || row == (kind == K_NIGHT ? T_NIGHT : T_DAY)) return -1.0;
    return env_h >= 0.0 ? env_h : k_hour[row];
}
