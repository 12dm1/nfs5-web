/* ON3 (user 2026-12-27): the online overlay's part inside the game (docs/tasks/ON3-online-overlay.md).  The overlay itself, its rules
 * and its texts are the page's (web/src/online.ts), who is asked is decided by the server (web/online/match.mjs).  Here:
 *  - what the player does (menus, the list of games, a room, a race, the career) goes to the page;
 *  - the page's questions are the game's own yes/no window (00513920, as pu_demo.c has it).  Its text can be changed while it is open
 *    (vfn +30h, which measures it and moves the buttons): the seconds run in it.  The buttons get our own texts and their width;
 *  - "go": from any menu to the main one, through the Internet mode (nettest.c online_auto) into the list of games, then a game of
 *    its own (quick race with bots on a random track) or JOIN on the one with that id.  From a single race: it is left as the race menu's
 *    "quit" does;
 *  - "room ready" / "room start" on the server's control line: back to the room's page, READY / START RACE;
 *  - "Private Lobby" in the settings of a created game (settingsMP.lay, tools/lobby_layouts.py): "private 0|1" to the server; JOIN on a
 *    private game (bit 1 of a game record's +37h) asks the page for its two letters.
 * Lines both ways through a block of memory the page finds as HOST_KIND_ONLINE:
 *   page -> game   win <id>\t<text>\t<yes>\t<no> | text <id>\t<text> | close <id> | msg <text> | go <game> [may] | quit
 *   game -> page   at <where> <screen> | name <profile> | win <id> yes|no|busy | went ok|<why> | private <game> <its name> */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "cpu.h"
#include "decls.h"
#include "pu_cars.h"

uint32_t gheap_alloc(int heap, uint32_t n, int zero);
uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
int online_ctl_send(const char *text);
/* nettest.c: the menus by code */
uint32_t pu_fe_accessor(CPU *c, const char *name, uint32_t rtti);
void pu_fe_command(CPU *c, uint32_t fe, const char *cmd), pu_fe_navigate(CPU *c, uint32_t fe, const char *screen, int layer), pu_fe_string(CPU *c, const char *acc, const char *text);
void pu_race_quit(CPU *c);
int pu_race_mode_row(int mode);                      /* pu_ext.c: the MODE combo's row of a race mode, -1 none */

#define COMMS      0x00628C70u
#define WINDOWS    0x0069A05Cu        /* -> the frontend's windows: a vector */
#define RACE_KIND  0x006573E8u        /* 3 = a network race, 4 = evolution, 5 = its practice run, 6 .. 8 = test drives, 9 = Factory Driver, 10 = evolution's prize car race, 11 = its practice run (004D3420) */
#define NET_MODE   0x00657408u
#define PROFILE    0x00501270u        /* -> the profile's name */
#define CREATEGAME 0x00509A00u
#define VT_MAIN    0x005B9D64u
#define VT_GAMES   0x005B9504u
#define VT_SERVERS 0x005B9424u
#define VT_CREATE  0x005B8DFCu
#define VT_JOIN    0x005B90A0u
#define RTTI_GAMES 0x005D7310u
#define RTTI_LOCAL 0x005D74B8u
#define RTTI_TRACK 0x005DB2A0u
#define CI_READY   (CARS_INFO + 0x578u)   /* a slot's READY, 580h each (the table is moved: pu_cars.h) */
#define ID_TEXT 30140u                /* the window, its buttons, the setting's label and help */
enum { S_TEXT, S_YES, S_NO, S_PRIVATE, S_HELP, S_CREATOR, S_COUNT };
static uint32_t g_str[S_COUNT];

static double now_s(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
#define SAY(...) do { fprintf(stderr, "[overlay] " __VA_ARGS__); fputc('\n', stderr); } while (0)

/* ---- the block ---- */
#define IN_N 8u
#define OUT_N 16u
#define LINE 512u
static struct {
    uint32_t magic, in_n, out_n, line;
    volatile uint32_t beat;           /* the menus or a race run */
    volatile uint32_t in_head, in_tail, out_head, out_tail;
    uint32_t pad[7];
    char in[IN_N][LINE], out[OUT_N][LINE];
} g_box __attribute__((aligned(16)));

static void to_page(const char *text){
    const uint32_t h = g_box.out_head;
    if (h - __atomic_load_n(&g_box.out_tail, __ATOMIC_ACQUIRE) >= OUT_N) return;
    snprintf(g_box.out[h % OUT_N], LINE, "%s", text);
    __atomic_store_n(&g_box.out_head, h + 1u, __ATOMIC_RELEASE);
}
static int from_page(char *line){
    const uint32_t t = g_box.in_tail;
    if (t == __atomic_load_n(&g_box.in_head, __ATOMIC_ACQUIRE)) return 0;
    memcpy(line, g_box.in[t % IN_N], LINE); line[LINE - 1u] = 0;
    __atomic_store_n(&g_box.in_tail, t + 1u, __ATOMIC_RELEASE);
    return 1;
}
#ifdef __wasm__
#include "web/host_abi.h"
static void box_open(void){
    if (g_box.magic) return;
    g_box.magic = 0x334E4F35u; g_box.in_n = IN_N; g_box.out_n = OUT_N; g_box.line = LINE;
    nfsu2_register(HOST_KIND_ONLINE, &g_box, sizeof g_box);
}
#else
static void box_open(void){ g_box.magic = 1u; }
#endif

/* ---- texts ---- */
static void put_text(int k, const char *s){
    if (!g_str[k]) g_str[k] = gheap_alloc(1, LINE, 1);
    snprintf((char *)g_mem + g_str[k], LINE, "%s", s);
}
/* 004E06D0's override (pu_ext.c) */
uint32_t pu_online_string(uint32_t id){
    if (id < ID_TEXT || id >= ID_TEXT + S_COUNT) return 0;
    if (!g_str[S_PRIVATE]){ put_text(S_PRIVATE, "private lobby");
        put_text(S_HELP, "Yes: nobody is asked to join, your friends need the two letters of the chat."); put_text(S_CREATOR, "creator only"); }
    const uint32_t k = id - ID_TEXT;
    if (!g_str[k]) put_text((int)k, "");
    return g_str[k];
}

/* ---- the window ---- */
static uint32_t vcall(CPU *c, uint32_t obj, uint32_t off, const uint32_t *a, int n){ return pu_guest_call(c, MR32(MR32(obj) + off), obj, a, n); }
static uint32_t g_win; static int g_win_id, g_win_open; static double g_win_at;       /* open: an answer is waited for */
/* how many are shown: the list always has the frontend's own ones, +D8 = shown, +DC = its fade (005124E0) */
static int windows(void){
    const uint32_t v = MR32(WINDOWS); int n = 0;
    for (uint32_t p = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0; p && p < e; p += 4u){ const uint32_t w = MR32(p); if (w && (MR8(w + 0xD8u) || MR32(w + 0xDCu))) n++; }
    return n;
}
static void button(uint32_t b, int chars){       /* +D4 its place in the window (320 wide), +E4 its width; the stock 80 holds "yes" */
    if (!b) return;
    float w = 14.0f + 8.0f * (float)chars; if (w < 80.0f) w = 80.0f; if (w > 280.0f) w = 280.0f;
    MR32(b + 0xD4u) = (uint32_t)(160.0f - w / 2.0f); memcpy(g_mem + b + 0xE4u, &w, 4);
}
static void window_open(CPU *c, char *spec){
    char *text = strchr(spec, '\t'), *yes = text ? strchr(text + 1, '\t') : NULL, *no = yes ? strchr(yes + 1, '\t') : NULL;
    if (!no) return;
    *text++ = 0; *yes++ = 0; *no++ = 0;
    const int id = atoi(spec);
    if (g_win || windows() > 0){ char t[32]; snprintf(t, sizeof t, "win %d busy", id); to_page(t); return; }
    put_text(S_TEXT, text); put_text(S_YES, yes); put_text(S_NO, no);
    const uint32_t alloc[2] = { 0x104, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) }, ctor[3] = { ID_TEXT, ID_TEXT + S_YES, ID_TEXT + S_NO };
    g_win = pu_guest_call(c, 0x0059EFC0u, 0, alloc, 2);
    if (!g_win) return;
    pu_guest_call(c, 0x00513920u, g_win, ctor, 3);
    const int chars = (int)(strlen(yes) > strlen(no) ? strlen(yes) : strlen(no));
    button(MR32(g_win + 0xFCu), chars); button(MR32(g_win + 0x100u), chars);
    vcall(c, g_win, 0x34, NULL, 0);
    g_win_id = id; g_win_open = 1; g_win_at = now_s();
    SAY("window %d: %s", id, text);
}
static void window_text(CPU *c, char *spec){
    char *text = strchr(spec, '\t');
    if (!text || !g_win || !g_win_open || atoi(spec) != g_win_id) return;
    put_text(S_TEXT, text + 1);
    vcall(c, g_win, 0x30, &g_str[S_TEXT], 1);
}
static void window_tick(CPU *c){
    if (!g_win) return;
    if (g_win_open && (vcall(c, g_win, 0x48, NULL, 0) & 0xFF)){
        const int yes = (vcall(c, g_win, 0x4C, NULL, 0) & 0xFF) == 1;
        char t[32]; snprintf(t, sizeof t, "win %d %s", g_win_id, yes ? "yes" : "no"); to_page(t);
        SAY("window %d: %s", g_win_id, yes ? "yes" : "no");
        g_win_open = 0;
    } else if (!g_win_open && (vcall(c, g_win, 0x40, NULL, 0) & 0xFF)){
        const uint32_t del = 1; vcall(c, g_win, 0x00, &del, 1); g_win = 0;
    }
}
static void window_close(CPU *c, int id){ if (g_win && g_win_open && (!id || id == g_win_id)){ g_win_open = 0; vcall(c, g_win, 0x38, NULL, 0); } }
static uint32_t g_msg;                               /* guest: a message's text, until no other window is up */
static int g_msg_on;
static void message_tick(CPU *c){
    if (!g_msg_on || g_win || windows() > 0) return;
    g_msg_on = 0;
    const uint32_t alloc[2] = { 0x100, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) }, ctor[2] = { g_msg, 0 }, box = pu_guest_call(c, 0x0059EFC0u, 0, alloc, 2);
    if (!box) return;
    pu_guest_call(c, 0x005135B0u, box, ctor, 2);
    vcall(c, box, 0x34, NULL, 0);
}

/* ---- where the player is ---- */
static int cint(uint32_t off){ const uint32_t k = MR32(COMMS); return k ? (int)MR32(k + off) : -999; }
static int cbyte(uint32_t off){ const uint32_t k = MR32(COMMS); return k ? MR8(k + off) : 0; }
/* the name of the screen that is up (its .lay): the frontend's layers [fe+D8], each with the names it went through (+8 .. +C) */
static const char *screen(uint32_t fe){
    const uint32_t v = MR32(fe + 0xD8u), b = v ? MR32(v) : 0, e = v ? MR32(v + 4u) : 0;
    const uint32_t node = b && e > b ? MR32(e - 4u) : 0, first = node ? MR32(node + 8u) : 0, last = node ? MR32(node + 0xCu) : 0;
    const uint32_t s = first && last > first ? MR32(last - 0xCu) : 0;
    return s ? (const char *)g_mem + s : "";
}
static int is(const char *name, const char *want){ return !strcasecmp(name, want); }
/* nettest.c, on the way back from online: 1 the main menu, 0 another screen, -1 between two (one GOBACK too many on the main menu
 * leaves the frontend without a screen: "back" was dead from then on, and nobody knew where the player was) */
int pu_online_home(uint32_t fe){ const char *const n = fe ? screen(fe) : ""; return !n[0] ? -1 : is(n, "gamesetup"); }
static void at(const char *where, const char *name){
    static char was[96]; char t[96]; snprintf(t, sizeof t, "at %s %.60s", where, name);
    if (!strcmp(t, was)) return;
    snprintf(was, sizeof was, "%s", t); to_page(t); SAY("%s", t);
}
static int in_room(uint32_t vt){ return vt == VT_CREATE || vt == VT_JOIN || (cint(0xDCu) >= 0 && cbyte(0xBEu) && !cbyte(0xBFu) && vt != VT_GAMES && vt != VT_SERVERS && vt != VT_MAIN); }

/* ---- "go" ---- */
enum { G_NONE, G_HOME, G_LOBBY, G_LIST, G_MADE, G_JOINED, G_SET };
static int g_go, g_go_n; static uint32_t g_go_game, g_may; static double g_go_t, g_go_t0;
static void step(int s){ g_go = s; g_go_n = 0; g_go_t = now_s(); if (s) SAY("go: step %d", s); }
static void went(const char *how){ char t[64]; snprintf(t, sizeof t, "went %s", how); to_page(t); SAY("%s", t); step(G_NONE); }
/* the row of a game in the list: its record's +B0 is the id (004B9CF0) */
static int game_row(uint32_t id, uint32_t *record){
    const uint32_t k = MR32(COMMS), head = k && MR32(k + 8u) && !MR8(k + 0xBFu) ? MR32(k + 0x25Cu) : 0;
    int i = 0;
    for (uint32_t p = head ? MR32(head) : 0; p && p != head && i < 256; p = MR32(p), i++) if (MR32(MR32(p + 8u) + 0xB0u) == id){ if (record) *record = MR32(p + 8u); return i; }
    return -1;
}
static uint32_t rows(CPU *c, uint32_t acc){ return vcall(c, acc, 0x24, NULL, 0); }
static void pick(CPU *c, uint32_t acc, uint32_t row){ vcall(c, acc, 0x2C, &row, 1); }
/* a room of the server's: quick race with bots.  The create screen puts the player's own MODE in 2 s after it opened, so again later */
static void quick(CPU *c, int track){
    const uint32_t mode = pu_fe_accessor(c, "Comms.Positional", RTTI_LOCAL); const int row = pu_race_mode_row(1);
    if (mode && row >= 0 && MR32(NET_MODE) != 1u) pick(c, mode, (uint32_t)row);
    const uint32_t t = track ? pu_fe_accessor(c, "Track1.Track", RTTI_TRACK) : 0, n = t ? rows(c, t) : 0;
    if (n > 1u && n < 256u){ struct timespec s; clock_gettime(CLOCK_REALTIME, &s); const uint32_t r = (uint32_t)(s.tv_nsec / 1000 ^ s.tv_sec * 2654435761u) % n; pick(c, t, r); SAY("track %u of %u", r, n); }
}
static void go_tick(CPU *c, uint32_t fe, uint32_t vt, const char *name){
    const double in = now_s() - g_go_t;
    if (!g_go) return;
    if (now_s() - g_go_t0 > 60.0){ went("late"); return; }
    if (g_win || windows() > 0){ if (in > 0.6 && g_win) window_close(c, 0); g_go_t = now_s(); return; }
    switch (g_go){
    case G_HOME:
        if (vt == VT_GAMES && cbyte(0xBEu)){ step(G_LIST); break; }
        if (in_room(vt)){ went("room"); break; }                                   /* he found one himself meanwhile */
        if (in < 0.35) break;
        if (is(name, "gamesetup")){                                               /* the main menu: never "back" from here */
            if (vt != VT_MAIN){ if (in > 8.0) went("menus"); break; }
            pu_fe_command(c, fe, "SETTYPEMULTIPLAYER"); pu_fe_navigate(c, fe, "protocol", 1); step(G_LOBBY); break; }
        if (!name[0]) break;                                                        /* between two screens */
        if (g_go_n++ > 14){ went("menus"); break; }
        pu_fe_command(c, fe, "GOBACK"); g_go_t = now_s(); break;
    case G_LOBBY:
        if (vt == VT_GAMES && cbyte(0xBEu)) step(G_LIST);
        else if (in > 40.0) went("lobby");
        break;
    case G_LIST:
        if (in < 0.5) break;
        if (!g_go_game){
            const uint32_t zero = 0;
            pu_fe_string(c, "Comms.GameName", "Quick race");
            pu_guest_call(c, CREATEGAME, 0, &zero, 1);
            pu_fe_navigate(c, fe, "creategame", 0); step(G_MADE); break;
        }
        { const int row = game_row(g_go_game, NULL);
          const uint32_t list = row >= 0 ? pu_fe_accessor(c, "Comms.GamesList", RTTI_GAMES) : 0;
          if (!list){ if (in > 8.0) went("gone"); break; }
          pick(c, list, (uint32_t)row); pu_fe_command(c, fe, "JOIN"); step(G_JOINED); }
        break;
    case G_JOINED:
        if (vt == VT_JOIN && cint(0xDCu) >= 0) went("ok");
        else if (in > 12.0) went("refused");
        break;
    case G_MADE:
        if (vt == VT_CREATE && cint(0xDCu) == 0){ if (in < 0.6) break; quick(c, 1); step(G_SET); to_page("went ok"); }
        else if (in > 15.0) went("create");
        break;
    case G_SET:
        if (vt != VT_CREATE){ step(G_NONE); break; }
        if (in > 2.5) quick(c, 0);
        if (in > 5.0) step(G_NONE);
        break;
    }
}

/* ---- in a room: what the server wants (1 back to the page and READY, 2 START RACE) ---- */
static int g_want; static double g_want_t, g_back_t;
int pu_online_control(const char *line){
    if (!strcmp(line, "room ready")) g_want = 1;
    else if (!strcmp(line, "room start")) g_want = 2;
    else return 0;
    g_want_t = now_s();
    return 1;
}
static void room_tick(CPU *c, uint32_t fe, uint32_t vt){
    if (!g_want) return;
    if (!in_room(vt) || now_s() - g_want_t > 7.0){ g_want = 0; return; }
    window_close(c, 0);
    if (vt != VT_CREATE && vt != VT_JOIN){                                          /* the car, the track, the settings */
        if (now_s() - g_back_t > 0.35){ g_back_t = now_s(); pu_fe_command(c, fe, "GOBACK"); }
        return;
    }
    if (now_s() - g_back_t < 0.4) return;
    const int slot = cint(0xDCu), want = g_want;
    g_want = 0;
    if (want == 1){ if (vt == VT_JOIN && slot > 0 && slot < 8 && !MR32(CI_READY + (uint32_t)slot * 0x580u)) pu_fe_command(c, fe, "READY"); return; }
    if (vt != VT_CREATE || slot) return;
    SAY("START RACE");
    pu_fe_command(c, fe, "PLAYGAME");                                             /* the frontend loads the race after this frame */
}

/* ---- "Private Lobby": a row of the frontend's own kind (004BB680, as pu_daytime.c makes them) ---- */
static uint32_t find(CPU *c, uint32_t name){ return pu_guest_call(c, 0x004B7AB0u, 0, &name, 1); }
static void private_tick(CPU *c, uint32_t vt){
    static uint32_t name, tab; static int sent, was_in;
    if (!MR32(0x0065B3A8u) || !find(c, 0x005DB0E0u)) return;                        /* "Track1.Track": the frontend has its settings */
    if (!name){
        name = gheap_alloc(1, 24, 1); strcpy((char *)g_mem + name, "Comms.PrivateLobby");
        tab = gheap_alloc(1, 20, 1); MR32(tab) = 701u; MR32(tab + 4u) = 700u;       /* no, yes */
        MR32(tab + 12u) = ID_TEXT + S_CREATOR;                                      /* a joiner has the same page of settings */
    }
    uint32_t acc = find(c, name);
    if (!acc){
        const uint32_t mem[2] = { 0x2C, pu_guest_call(c, 0x004E07B0u, 0, NULL, 0) }, a[7] = { name, 0, tab, 0, 0, 0, 0 };
        acc = pu_guest_call(c, 0x0059EFC0u, 0, mem, 2);
        if (acc) acc = pu_guest_call(c, 0x004BB680u, acc, a, 7);
        if (!acc) return;
    }
    const int mine = vt == VT_CREATE && cint(0xDCu) == 0, in = mine || (was_in && in_room(vt));
    const uint32_t t = in ? tab : tab + 12u;
    if (MR32(acc + 0x24u) != t){ MR32(acc + 0x24u) = MR32(acc + 0x28u) = t; MR32(acc + 0x14u) = in ? 2u : 1u; MR32(acc + 0x18u) = 0; }
    if (!in){ was_in = 0; return; }
    if (!was_in){ was_in = 1; sent = 0; pick(c, acc, 0); return; }                  /* every new room is open */
    const int row = (int)MR32(acc + 0x18u) == 1;
    if (row == sent) return;
    sent = row; online_ctl_send(row ? "private 1" : "private 0");
}
/* JOIN and a double click in the list of games: a private one asks for its code first */
void sub_0050aa80_orig(CPU *); void sub_0050b6a0_orig(CPU *);
static int asks_code(CPU *c){
    const uint32_t acc = MR32(c->ecx + 0x290u), eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const uint32_t k = MR32(COMMS), head = k && MR32(k + 8u) && !MR8(k + 0xBFu) ? MR32(k + 0x25Cu) : 0;
    const int row = acc ? (int)vcall(c, acc, 0x28, NULL, 0) : -1;
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
    int i = 0; uint32_t rec = 0;
    for (uint32_t p = head ? MR32(head) : 0; p && p != head && i < 256; p = MR32(p), i++) if (i == row) rec = MR32(p + 8u);
    if (!rec || (MR8(rec + 0x37u) & 3u) != 2u || MR32(rec + 0x48u) >= 8u) return 0;
    if (MR32(rec + 0xB0u) == g_may) return 0;
    char t[96]; snprintf(t, sizeof t, "private %u %.40s", MR32(rec + 0xB0u), (const char *)g_mem + rec + 0x4Cu);
    char *const cut = strchr(t, '~'); if (cut) *cut = 0;
    to_page(t); SAY("%s", t);
    return 1;
}
void sub_0050aa80(CPU *restrict c){ if (asks_code(c)){ POP32(c->eip); return; } sub_0050aa80_orig(c); }
void sub_0050b6a0(CPU *restrict c){ if (asks_code(c)){ POP32(c->eip); return; } sub_0050b6a0_orig(c); }

/* ---- the frames ---- */
static int g_quit;
/* race: 0 the menus, 1 a single race, 2 a race that is not left for others (online, evolution) */
static void lines(CPU *c, int race){
    char l[LINE];
    while (from_page(l)){
        if (!strcmp(l, "quit")) g_quit = race == 1 || getenv("NETTEST_QUITNET");   /* the test leaves online races, too */
        else if (!strncmp(l, "car ", 4) && getenv("NETTEST_QUITNET")){ void pu_lastcar_pick(CPU *, const char *); pu_lastcar_pick(c, l + 4); }      /* a test's */
        else if (!strncmp(l, "rule ", 5) && getenv("NETTEST_QUITNET")){ void pu_carrule_pick(CPU *, int); pu_carrule_pick(c, atoi(l + 5)); }              /* too */
        else if (!strncmp(l, "go ", 3)){
            if (race == 2){ to_page("went race"); continue; }
            g_go_game = (uint32_t)strtoul(l + 3, NULL, 10); if (strstr(l, " may")) g_may = g_go_game;
            g_go_t0 = now_s(); step(G_HOME);
        } else if (race) continue;                                                  /* a question that came too late */
        else if (!strncmp(l, "win ", 4)) window_open(c, l + 4);
        else if (!strncmp(l, "text ", 5)) window_text(c, l + 5);
        else if (!strncmp(l, "close ", 6)) window_close(c, atoi(l + 6));
        else if (!strncmp(l, "msg ", 4)){ if (!g_msg) g_msg = gheap_alloc(1, LINE, 1); snprintf((char *)g_mem + g_msg, LINE, "%s", l + 4); g_msg_on = 1; }
    }
}
/* the menus' frame (nettest.c online_auto, the last thing it does) */
void pu_online_tick(CPU *c, uint32_t fe, uint32_t vt){
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    box_open();
    g_box.beat++;
    const char *const name = fe ? screen(fe) : "";
    static double name_t; static char profile[40];
    if (now_s() - name_t > 1.0){ name_t = now_s();
        const uint32_t p = pu_guest_call(c, PROFILE, 0, NULL, 0); const char *const s = p ? (const char *)g_mem + p : "";
        if (strncmp(s, profile, sizeof profile - 1)){ snprintf(profile, sizeof profile, "%s", s); char t[64]; snprintf(t, sizeof t, "name %s", profile); to_page(t); } }
    lines(c, 0);
    window_tick(c); message_tick(c);
    private_tick(c, vt);
    const int other = windows() > (g_win ? 1 : 0);                                  /* a window of the game's own is up */
    at(!fe || !name[0] || !profile[0] || other || g_go ? "other" : vt == VT_CREATE || vt == VT_JOIN ? "room" : vt == VT_GAMES ? "lobby" : vt == VT_SERVERS ? "other" :
       in_room(vt) ? "sub" : "menu", name);
    go_tick(c, fe, vt, name);
    room_tick(c, fe, vt);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
/* 004C24F0 writes a chat line "%s: %s" (004C2545: EAX the sender's name, the text already on the stack).  The server speaks with a
 * member's number, a bot's if there is one: its lines ("[server] ...", netgather.mjs serverLine) get "[server]" for a name */
void pu_online_chat(CPU *c){
    static uint32_t name; const uint32_t text = MR32(c->esp);
    if (!text || strncmp((const char *)g_mem + text, "[server] ", 9)) return;
    if (!name){ name = gheap_alloc(1, 16, 1); strcpy((char *)g_mem + name, "[server]"); }
    c->eax = name; MR32(c->esp) = text + 9u;
}
/* a race's frame (the input hook 00413800), its loading too: that cannot be left and has no line */
void pu_online_race(CPU *c){
    int pu_pad_mode(void);
    static double since;
    if (!g_box.magic) return;
    g_box.beat++;
    if (!pu_pad_mode()){ since = 0; at("other", "loading"); return; }
    if (since == 0) since = now_s();
    if (now_s() - since < 1.0) return;
    /* evolution (user 2026-12-27): only its race is left alone, its menus are menus (a half-done tournament stays in the profile).
     * The race for an era's prize car (10) is offered only once.
     * Factory Driver (9) is a race like the others */
    const uint32_t kind = MR32(RACE_KIND); const int net = kind == 3u, evolution = kind == 4u || kind == 5u || kind == 10u || kind == 11u;
    at(net ? "net" : evolution ? "career" : "race", "");
    g_quit = 0;
    lines(c, net || evolution ? 2 : 1);
    if (g_quit){ SAY("leaves the race"); pu_race_quit(c); }
}
