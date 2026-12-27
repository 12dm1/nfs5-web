/* nfs5-web WEB2n: unattended network test.  NETTEST=host|join takes the instance
 * through the IP-mode frontend (game arguments hostgame=1 / joingame=<ip>.<port>)
 * into a race, the way a button click does: the command dispatcher on the screen's
 * callback object.  Runs from the hook at the frontend frame 0x4D2B80.
 * Addresses: _mod/docs/findings/NET0-mp-frontend-automation.md.
 * Without NETTEST every hook returns at once. */
#include "cpu.h"
#include "pu_cars.h"
#include "pu_netrace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <pthread.h>
#include <time.h>
#include <unistd.h>

uint32_t call_guest(CPU *c, uint32_t fn, int nargs, const uint32_t *args);
uint32_t gheap_alloc(int heap, uint32_t n, int zero);

#define COMMS    0x00628C70u
#define DISPATCH 0x0050D6D0u
#define CANSTART 0x005091B0u
#define CARINFO  CARS_INFO     /* CARS1: moved */
#define VT_CREATE 0x005B8DFCu
#define VT_JOIN   0x005B90A0u
#define SIMTICK  0x00606AC4u
#define CARS     CARS_L_CARS
#define CI_AIDRIVE 0x144u
#define CI_READY   0x578u

static int g_role = -1;              /* 0 off, 1 host, 2 join */
static int g_online_req;            /* ON1: the Online button was pressed (online_auto) */
static int g_humans = -1;           /* ON2: players in the game, from the server's "humans N" line (bots are members too) */
static int g_online;                 /* ON1: through the menus of the Internet mode (NETTEST=online-host|online-join) */
static int g_players = 2;
static volatile int g_inrace;
static int g_busy;

static double now_s(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec * 1e-9; }
#define LOG(...) do { fprintf(stderr, "[nettest %.1f] ", now_s() - g_t0); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } while (0)
static double g_t0;

static uint32_t comms(void){ return MR32(COMMS); }
static int cint(uint32_t off){ uint32_t k = comms(); return k ? (int)MR32(k + off) : -999; }
static int cbyte(uint32_t off){ uint32_t k = comms(); return k ? MR8(k + off) : 0; }
static int members(void){
    uint32_t k = comms(); if (!k) return 0;
    uint32_t head = MR32(k + 0x260); if (!head) return 0;
    int n = 0;
    for (uint32_t p = MR32(head); p && p != head && n < 16; p = MR32(p)) n++;
    return n;
}
static void command(CPU *c, uint32_t fe, const char *cmd){
    static uint32_t buf; if (!buf) buf = gheap_alloc(1, 64, 1);
    uint32_t obj = MR32(fe + 0xE0); if (!obj) return;
    strncpy((char*)g_mem + buf, cmd, 63);
    LOG("command %s", cmd);
    uint32_t ecx = c->ecx; c->ecx = obj;
    uint32_t a = buf; call_guest(c, DISPATCH, 1, &a);
    c->ecx = ecx;
}

/* read-only look at the race from outside the guest threads (and AI-drive for the
 * local car: its flag is read when the race is built) */
static void *monitor(void *u){
    (void)u;
    double last = 0;
    for (;;){
        usleep(20000);
        int menus = cbyte(0xBC);
        int slot = cint(0xDC);
        if (comms() && !menus && g_inrace == 0 && slot >= 0 && slot < 8){
            g_inrace = 1; LOG("race start received: slot %d, %d members", slot, members());
        }
        /* AI drives the own car: its dense race index (0065741C), not the slot - with a gap in the slots (a bot left
         * before the joiner came) slot 3 is car 1 and block 3 another car's (PC NET1 "AIDRIVE at the own car index") */
        if (g_inrace && slot >= 0 && slot < 8 && getenv("NETTEST_AI")){
            const uint32_t own = MR32(0x0065741Cu);
            if (own < 16u) MR32(CARINFO + own * 0x580u + CI_AIDRIVE) = 1;
        }
        if (now_s() - last < 3.0) continue;
        last = now_s();
        char cars[200]; int o = 0; cars[0] = 0;
        for (uint32_t i = 0; i < 8; i++){ uint32_t car = MR32(CARS + 4u * i);
            if (car) o += snprintf(cars + o, sizeof cars - (size_t)o, " %u:%d", i, (int)(int16_t)MR16(car + 8u)); }
        LOG("link %x status %d slot %d logged %d menus %d failed %d members %d | sim tick %u | car slices%s", cint(0x08), cint(0x24), slot, cbyte(0xBE), menus, cbyte(0xBF), members(), MR32(SIMTICK), cars);
    }
    return NULL;
}

static void init_role(void){
    const char *e = getenv("NETTEST");
    g_role = !e ? 0 : !strcmp(e, "host") || !strcmp(e, "online-host") ? 1 : !strcmp(e, "join") || !strcmp(e, "online-join") ? 2
           : !strcmp(e, "quickrace") ? 3 : 0;
    g_online = e && !strncmp(e, "online-", 7);
    if (!g_role) return;
    g_t0 = now_s();
    if (getenv("NETTEST_PLAYERS")) g_players = atoi(getenv("NETTEST_PLAYERS"));
    pthread_t t; if (g_role != 3) pthread_create(&t, NULL, monitor, NULL);
    LOG("role %s", e);
}

/* ---- ON1: the Internet route through the menus (after the PC mod's net_autotest.cpp, NET0 doc section 8) ---- */
#define FIND_ACC   0x004B7AB0u
#define DYNCAST    0x005A134Bu
#define RTTI_ACC   0x005CD6A8u
#define RTTI_STR   0x005D7588u
#define RTTI_USERS 0x005D71E0u
#define RTTI_SERV  0x005D7268u
#define RTTI_GAMES 0x005D7310u
#define RTTI_LOCAL 0x005D74B8u
#define NAVIGATE   0x004D2100u
#define CREATEGAME 0x00509A00u
#define VT_MAIN    0x005B9D64u
#define VT_SERVERS 0x005B9424u
#define VT_GAMES   0x005B9504u
static uint32_t gstr(const char *t){ static uint32_t b[4]; static int k; uint32_t p = b[k & 3]; if (!p) p = b[k & 3] = gheap_alloc(1, 128, 1);
    k++; strncpy((char*)g_mem + p, t, 127); return p; }
static uint32_t thiscall(CPU *c, uint32_t obj, uint32_t fn, int n, const uint32_t *a){
    uint32_t ecx = c->ecx; c->ecx = obj; uint32_t r = call_guest(c, fn, n, a); c->ecx = ecx; return r; }
static uint32_t vfn(uint32_t obj, uint32_t off){ return MR32(MR32(obj) + off); }
static uint32_t accessor(CPU *c, const char *name, uint32_t rtti){
    uint32_t a = gstr(name), acc = call_guest(c, FIND_ACC, 1, &a);
    if (!acc) return 0;
    uint32_t args[5] = { acc, 0, RTTI_ACC, rtti, 0 };
    return call_guest(c, DYNCAST, 5, args);
}
static void set_string(CPU *c, const char *acc, const char *text){
    uint32_t a = accessor(c, acc, RTTI_STR);
    if (!a){ LOG("no %s accessor", acc); return; }
    thiscall(c, a, vfn(a, 0x44), 0, NULL);
    uint32_t t = gstr(text); thiscall(c, a, vfn(a, 0x24), 1, &t);
}
static int has_text(const char *s, const char *want){      /* strstr, any case */
    const size_t n = strlen(want);
    for (; *s; s++){ size_t k = 0; while (k < n && tolower((unsigned char)s[k]) == tolower((unsigned char)want[k])) k++; if (k == n) return 1; }
    return n == 0;
}
static int find_row(CPU *c, uint32_t acc, const char *want, const char *what){
    int n = (int)thiscall(c, acc, vfn(acc, 0x24), 0, NULL);
    for (int pass = 0; pass < 2; pass++) for (int i = 0; i < n && i < 64; i++){      /* pass 1: nothing matched, the rows there are */
        uint32_t ia = (uint32_t)i, sp = thiscall(c, acc, vfn(acc, 0x30), 1, &ia);
        const char *s = sp ? (const char*)g_mem + sp : NULL;
        if (!s) continue;
        if (pass){ LOG("  no '%s': %s row %d/%d is '%.40s'", want, what, i, n, s); continue; }
        if (!want || !*want || has_text(s, want)){ LOG("%s row %d/%d '%.40s'", what, i, n, s); return i; }
    }
    return -1;
}
static void set_index(CPU *c, uint32_t acc, int i){ uint32_t a = (uint32_t)i; thiscall(c, acc, vfn(acc, 0x2C), 1, &a); }
static void navigate(CPU *c, uint32_t fe, const char *name, int off){
    uint32_t a[3] = { gstr(name), (uint32_t)off, 1 }; LOG("navigate %s (%d)", name, off); thiscall(c, fe, NAVIGATE, 3, a); }
/* the menus by code, for ON3 (runtime/pu_online.c) */
uint32_t pu_fe_accessor(CPU *c, const char *name, uint32_t rtti){ return accessor(c, name, rtti); }
void pu_fe_command(CPU *c, uint32_t fe, const char *cmd){ command(c, fe, cmd); }
void pu_fe_navigate(CPU *c, uint32_t fe, const char *screen, int layer){ navigate(c, fe, screen, layer); }
void pu_fe_string(CPU *c, const char *acc, const char *text){ set_string(c, acc, text); }
void pu_online_tick(CPU *c, uint32_t fe, uint32_t vt);
int pu_online_control(const char *line);
/* 0 not started, 1 profile, 2 multiplayer, 3 login, 4 servers, 5 lobby, 6 done */
static int g_on, g_on_step; static double g_on_t;
static void on_go(int s, const char *why){ g_on = s; g_on_step = 0; g_on_t = now_s(); LOG("online step %d (%s), status %d", s, why, cint(0x24)); }
static int online_tick(CPU *c, uint32_t fe, uint32_t vt){
    double in = now_s() - g_on_t;
    const char *acct = getenv("NETTEST_ACCOUNT") ? getenv("NETTEST_ACCOUNT") : (g_role == 1 ? "host" : "joiner");
    const char *game = getenv("NETTEST_GAME") ? getenv("NETTEST_GAME") : "Online test";
    if (!g_on) on_go(1, "start");
    switch (g_on){
    case 1:
        if (vt != VT_MAIN || in < 4) break;
        { uint32_t u = accessor(c, "UserList.UserList", RTTI_USERS);
          int r = u ? find_row(c, u, getenv("NETTEST_PROFILE") ? getenv("NETTEST_PROFILE") : "", "profile") : -1;
          if (r >= 0) set_index(c, u, r); }
        command(c, fe, "SETNAMETHENBACK"); on_go(2, "profile"); break;
    case 2:
        if (vt != VT_MAIN || in < 3) break;
        command(c, fe, "SETTYPEMULTIPLAYER"); navigate(c, fe, "protocol", 1);
        if (getenv("NETTEST_UI")){ g_online_req = 1; on_go(7, "online button"); } else on_go(3, "multiplayer");
        break;
    case 7:   /* NETTEST_UI: online_auto takes it to the lobby */
        if (vt == VT_GAMES && cbyte(0xBE)) on_go(5, "in the lobby");
        else if (in > 60){ LOG("FAIL: the online button did not reach the lobby (status %d, vt %08x)", cint(0x24), vt); on_go(6, "fail"); }
        break;
    case 3:
        if (g_on_step == 0 && in > 2){ g_on_step = 1; command(c, fe, "SETMODENET"); navigate(c, fe, "accountlogin", 0); }
        if (g_on_step == 1 && in > 5){ g_on_step = 2; set_string(c, "COMMS.ACCOUNTID", acct); set_string(c, "COMMS.PASSWORD", "x"); command(c, fe, "SIGNON"); }
        if (g_on_step == 2 && cint(0x24) == 0x0E && vt == VT_SERVERS) on_go(4, "logged in");
        if (in > 60){ LOG("FAIL: no login (status %d, screen vt %08x)", cint(0x24), vt); on_go(6, "fail"); }
        break;
    case 4:
        if (in < 2) break;
        if (!g_on_step){
            uint32_t sv = accessor(c, "Comms.ServerList", RTTI_SERV);
            int r = sv ? find_row(c, sv, "", "server") : -1;
            if (r < 0){ if (in > 30){ LOG("FAIL: no server row"); on_go(6, "fail"); } break; }   /* the row shows once the ping answered */
            set_index(c, sv, r); command(c, fe, "ENTER"); navigate(c, fe, "udpip", 0); g_on_step = 1;
        }
        if (vt == VT_GAMES && cbyte(0xBE)) on_go(5, "in the lobby");
        break;
    case 5:
        if (in < 3) break;
        if (g_role == 1){
            set_string(c, "Comms.GameName", game);
            uint32_t z = 0; call_guest(c, CREATEGAME, 1, &z);
            navigate(c, fe, "creategame", 0); on_go(6, "game created");
        } else {
            uint32_t g = accessor(c, "Comms.GamesList", RTTI_GAMES);
            int r = g ? find_row(c, g, game, "game") : -1;
            if (r < 0 && g && in > 13) r = find_row(c, g, "", "game (any)");
            if (r < 0) break;
            set_index(c, g, r); command(c, fe, "JOIN"); on_go(6, "joining");
        }
        break;
    case 6:   /* refused (the game races, HPNET1): the lobby is still up, try again */
        if (g_role == 2 && vt == VT_GAMES && in > 12) on_go(5, "still in the lobby");
        break;
    }
    return g_on < 6;
}

/* ---- ON1: the Online button.  The main menu's MULTIPLAYER (renamed "online" by the 004E06D0 override) sets
 * g_online_req (00510B10 SETTYPEMULTIPLAYER override below); the frontend frame then goes the Internet route by itself:
 * Internet -> sign on with the profile's account -> our one server -> its lobby (udpip).  Back from the lobby lands on
 * the server list, which goes back to the main menu. ---- */
static int g_auto, g_auto_n; static double g_auto_t;
void sub_00510b10_orig(CPU *);
void sub_00510b10(CPU *restrict c){ sub_00510b10_orig(c); if (g_role <= 0) g_online_req = 1; }
static void auto_go(int s){ g_auto = s; g_auto_n = 0; g_auto_t = now_s(); fprintf(stderr, "[online] step %d, status %d\n", s, cint(0x24)); }
static const char *online_account(void){
    static char a[24];
    if (!a[0]){ const char *e = getenv("NFS5_ACCOUNT");
        if (e && *e) snprintf(a, sizeof a, "%s", e);
        else { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); snprintf(a, sizeof a, "web%06ld", (long)((t.tv_sec * 7919L + t.tv_nsec / 1000) % 1000000L)); } }
    return a;
}

/* ---- ON2: career tournament races (web/online/tournament.mjs).  The server sends the game's creator a line
 * "race k/N laps=L reverse=R track=NAME" over the control channel; on its create screen it sets the track and the laps.
 * After each race it reports the finishing order of every car: "result slot:place:time ..." (005E77A0 + car index * 258h:
 * place, +4 time; car index -> slot from the member list). ---- */
int online_ctl_recv(char *out, int max);
int online_ctl_send(const char *text);
#define RESULTS (CARS_ROSTER + 0x200u)   /* stock 005E77A0, CARS1: the roster moved */
static char g_dir[256]; static int g_dir_new; static uint32_t g_reported_tick;

/* ---- ON2 stage 2: an online tournament race counts in the local career (ON2 section 4.1 route B: the stock pieces of
 * 004EDF00 type 4).  The server sends "career id=<event> race=<r> of=<n> fee=<fee> results p:t p:t ..." with this
 * player as entry 0.  Applied only to an event of a club or of an era the profile has reached, and only when this
 * client had the event from its first race (else the table would never be complete). ---- */
#define TRN_TABLE  0x00691E58u     /* the profile's tournament table, 0xD40 per event */
#define TRN_COUNT  0x00691E64u
#define TRN_CUR    0x00691E6Cu     /* current tournament (index) */
#define TRN_NEXT   0x00691E7Cu     /* next race in it */
#define TRN_ERA    0x00691E50u
#define TRN_RACE   0x005DB768u     /* race / tournament being played */
#define TRN_PLAYED 0x005DB76Cu
#define CASH       0x00691D90u
static int g_car_id = -1, g_car_next = -1;
static uint32_t cg0(CPU *c, uint32_t fn){ return call_guest(c, fn, 0, NULL); }
static uint32_t cg1(CPU *c, uint32_t fn, uint32_t a){ return call_guest(c, fn, 1, &a); }
static void career_apply(CPU *c, const char *m){
    int id = -1, race = -1, of = 0, fee = 0, place[8], tm[8], n = 0;
    if (sscanf(m, "career id=%d race=%d of=%d fee=%d", &id, &race, &of, &fee) != 4) return;
    const char *r = strstr(m, "results ");
    for (char *e; r && n < 8; n++){
        r = n ? r : r + 8;
        place[n] = (int)strtol(r, &e, 10); if (e == r || *e != ':') break;
        tm[n] = (int)strtol(e + 1, &e, 10); r = e;
    }
    const uint32_t table = MR32(TRN_TABLE); const int count = (int)MR32(TRN_COUNT);
    int idx = -1;
    for (int i = 0; table && i < count && i < 64; i++) if ((int)(int16_t)MR16(table + (uint32_t)i * 0xD40u) == id){ idx = i; break; }
    if (idx < 0 || n < 1){ LOG("career: event %d not in this profile (%d events), not applied", id, count); return; }
    const uint32_t ev = table + (uint32_t)idx * 0xD40u;
    const int group = (int)MR32(ev + 4), era = (int)MR32(TRN_ERA);
    if (group >= 0x209 && group <= 0x20B && group > era){ LOG("career: event %d is of era %X, the profile is in %X: not applied", id, group, era); return; }
    if (race == 0){
        if ((int)MR32(CASH) < fee){ LOG("career: entry fee %d DM > cash %d: not applied", fee, (int)MR32(CASH)); g_car_id = -1; return; }
        cg1(c, 0x00503E40u, (uint32_t)id);                         /* this event's old results */
        cg1(c, 0x005012E0u, (uint32_t)-fee);
        g_car_id = id; g_car_next = 0;
    }
    if (g_car_id != id || g_car_next != race){ LOG("career: race %d of event %d without the earlier ones: not applied", race + 1, id); return; }
    const uint32_t cur = MR32(TRN_CUR), next = MR32(TRN_NEXT), cash0 = MR32(CASH);
    MR32(TRN_CUR) = (uint32_t)idx; MR32(TRN_NEXT) = (uint32_t)race;
    MR32(TRN_RACE) = (uint32_t)race; MR32(TRN_PLAYED) = (uint32_t)idx;
    for (int k = 0; k < n; k++){ const uint32_t a[4] = { (uint32_t)k, (uint32_t)tm[k], (uint32_t)place[k], 1 }; call_guest(c, 0x00503960u, 4, a); }
    cg1(c, 0x005012E0u, cg0(c, 0x00505740u));                     /* race prize */
    cg1(c, 0x005012E0u, cg0(c, 0x005057A0u));                     /* bonus */
    const int last = cg0(c, 0x005056D0u) == 0;
    int overall = 0;
    if (last){ overall = (int)cg0(c, 0x00505710u); cg1(c, 0x005012E0u, cg0(c, 0x00505770u) ); }
    cg0(c, 0x00503A50u);
    cg1(c, 0x00503AD0u, (uint32_t)id);                            /* progress: next race, or the event done, year, era */
    const int era_moved = (int)MR32(TRN_ERA) != era || MR8(0x00691E81u);
    if (!era_moved){ MR32(TRN_CUR) = cur; MR32(TRN_NEXT) = next; } /* the offline career stays where it was */
    g_car_next = race + 1;
    LOG("career: event %d race %d/%d place %d -> cash %d -> %d%s%s", id, race + 1, of, place[0], (int)cash0, (int)MR32(CASH),
        last ? ", event done" : "", era_moved ? ", NEW ERA" : "");
    (void)overall;
    const uint32_t name = cg0(c, 0x00501270u);                     /* save the profile (004DEDA0, "Saving for %s") */
    if (name && MR8(name)) cg1(c, 0x004DEDA0u, name);
}
int pu_lobby_control(const char *line);              /* HPNET1, runtime/pu_lobby.c */
void pu_lobby_tick(CPU *c, double in_lobby);
void pu_lobby_room(CPU *c, int page, uint32_t damage);
/* the creator's page of an online game (1), a joiner's (2), a screen out of the room (-1), another one (0) */
static int room_page(uint32_t vt){
    return vt == VT_CREATE && cint(0xDC) == 0 ? 1 : vt == VT_JOIN ? 2 : vt == VT_MAIN || vt == VT_GAMES || vt == VT_SERVERS ? -1 : 0;
}
void pu_daytime_tick(CPU *c, int page);              /* TOD1, runtime/pu_daytime.c */
static void career_tick(CPU *c, uint32_t fe, uint32_t vt){
    char m[512];
    { static uint32_t was; static double at;          /* the online lobby has been up for ... */
      if (vt != was){ was = vt; at = now_s(); }
      pu_lobby_tick(c, vt == VT_GAMES ? now_s() - at : -1.0);
      const int page = room_page(vt);
      static int last; const int same = page == last; last = page;
      pu_lobby_room(c, page, page == 1 || (page && !same) ? accessor(c, "Game.Damage", 0x005D7138u) : 0); }
    while (online_ctl_recv(m, sizeof m)){
        fprintf(stderr, "[online] server: %s\n", m);
        if (!strncmp(m, "race ", 5)){
            snprintf(g_dir, sizeof g_dir, "%s", m); g_dir_new = 1;
            static int chat_sent;                     /* tests: NETTEST_CHAT = a chat command once the tournament is on */
            if (!chat_sent && getenv("NETTEST_CHAT")){ char t[200]; snprintf(t, sizeof t, "chat %s", getenv("NETTEST_CHAT")); online_ctl_send(t); chat_sent = 1; }
        }
        else if (!strcmp(m, "over")) g_dir[0] = 0;
        else if (!strncmp(m, "humans ", 7)) g_humans = atoi(m + 7);
        else if (!strncmp(m, "career ", 7)) career_apply(c, m);
        else if (!pu_online_control(m)) pu_lobby_control(m);
    }
    if (vt != VT_CREATE || cint(0xDC) != 0 || !g_dir[0]) return;          /* the creator, on its create screen */
    const uint32_t tick = MR32(SIMTICK);
    if (tick > 64 && tick != g_reported_tick){                             /* back from a race */
        char r[400]; int n = snprintf(r, sizeof r, "result");
        const uint32_t head = comms() ? MR32(comms() + 0x260) : 0;
        int k = 0;
        for (uint32_t p = head ? MR32(head) : 0; p && p != head && k < 16; p = MR32(p), k++){
            const uint32_t pl = MR32(p + 8);
            if (!pl) continue;
            const int slot = (int)MR32(pl + 0x40), idx = (int)MR32(pl + 0x4C);
            if (idx < 0 || idx > 8 || slot < 0 || slot > 7) continue;
            n += snprintf(r + n, sizeof r - (size_t)n, " %d:%d:%d", slot, (int)MR32(RESULTS + (uint32_t)idx * 0x258u), (int)MR32(RESULTS + (uint32_t)idx * 0x258u + 4));
        }
        fprintf(stderr, "[online] %s (sim tick %u)\n", r, tick);
        online_ctl_send(r);
        g_reported_tick = tick;
        return;
    }
    if (g_dir_new){
        g_dir_new = 0;
        const char *tr = strstr(g_dir, "track="), *lp = strstr(g_dir, "laps=");
        uint32_t t = accessor(c, "Track1.Track", 0x005DB2A0u);
        int row = (t && tr) ? find_row(c, t, tr + 6, "tournament track") : -1;
        if (row >= 0) set_index(c, t, row); else fprintf(stderr, "[online] track '%s' not in the list\n", tr ? tr + 6 : "?");
        const char *rv = strstr(g_dir, "reverse=");                    /* MODES-4: row 1 of the direction list = reverse (setup 0x23) */
        uint32_t d = rv ? accessor(c, "Track1.Direction", RTTI_LOCAL) : 0;
        if (d) set_index(c, d, atoi(rv + 8) ? 1 : 0);
        if (lp){
            char want[8]; snprintf(want, sizeof want, "%d", atoi(lp + 5));
            uint32_t l = accessor(c, "Track1.Laps", RTTI_LOCAL);
            int lr = l ? find_row(c, l, want, "laps") : -1;
            if (l) set_index(c, l, lr >= 0 ? lr : atoi(lp + 5) - 1);
        }
    }
}
/* LM2: the online "24 hours" mode (MODE row 4, 00657408) races only the converted and GT4 tracks: on the creator's create
 * screen the track lists follow the MODE combo (runtime/ext/pur_hot_pursuit_menu.cpp), elsewhere they are whole again */
int pur_menu_online24_want(int on, int net), pur_menu_online24(int on, int net), pur_menu_duration_on(void);
/* LM2: the 24 hours race time in the laps row (user 2026-12-18: 3, 10, 24 or 60 minutes, 10 by default, in place of the
 * laps). Track1.Laps is a list of string ids (vt 005B518C: +14 rows, +18 the row, +24/+28 the rows' string ids, the text
 * through 004E06D0); while the mode is on (single player "24 hours", the creator's online MODE "24 hours") it shows the
 * strings 30107..30110 (runtime/ext/pur_hot_pursuit_menu.cpp) and its row is the race's laps as any laps row (004FC0B0:
 * row + 1), so it goes to the joiners as the laps do; runtime/pu_lemans.c lm_race_on turns laps 1..4 into the minutes.
 * The player's own laps come back when the mode ends; the race time picked stays for the next time. */
#define VT_LAPLIST 0x005B518Cu
static uint32_t g_dur_tab;                 /* guest: the four string ids, 0 */
static int g_dur_row = 1;                  /* 10 minutes */
static uint32_t g_laps_tab, g_laps_tab2, g_laps_n;
static int g_laps_row = -1;                /* the player's laps row while the race time is shown, -1 none */
static void duration_tick(CPU *c){
    const int want = pur_menu_duration_on();
    static int cfg;   /* LM_DURROW=0..3: tests, the race time row picked at first (default 1, 10 minutes) */
    if (!cfg){ cfg = 1; const char *e = getenv("LM_DURROW"); if (e && *e >= '0' && *e <= '3') g_dur_row = *e - '0'; }
    if (!want && g_laps_row < 0) return;
    const uint32_t l = accessor(c, "Track1.Laps", RTTI_LOCAL);
    if (!l || MR32(l) != VT_LAPLIST) return;
    if (!g_dur_tab){ g_dur_tab = gheap_alloc(1, 20, 1); for (uint32_t i = 0; i < 4; i++) MR32(g_dur_tab + 4u * i) = 30107u + i; }
    const int ours = MR32(l + 0x24u) == g_dur_tab;
    const int row = (int)thiscall(c, l, vfn(l, 0x28), 0, NULL);
    if (ours && row >= 0 && row < 4) g_dur_row = row;
    if (want && !ours){
        if (g_laps_row < 0){ g_laps_tab = MR32(l + 0x24u); g_laps_tab2 = MR32(l + 0x28u); g_laps_n = MR32(l + 0x14u);
                             g_laps_row = row >= 0 ? row : 0; }
        MR32(l + 0x24u) = MR32(l + 0x28u) = g_dur_tab;
        MR32(l + 0x14u) = 4u;
        set_index(c, l, g_dur_row);
        fprintf(stderr, "[lm] LM2: the laps row is the race time: row %d (the player's laps row %d kept)\n", g_dur_row, g_laps_row);
    } else if (!want){
        if (ours){ MR32(l + 0x24u) = g_laps_tab; MR32(l + 0x28u) = g_laps_tab2; MR32(l + 0x14u) = g_laps_n; }
        set_index(c, l, g_laps_row);
        fprintf(stderr, "[lm] LM2: the laps row is the laps again: row %d (race time row %d kept)\n", g_laps_row, g_dur_row);
        g_laps_row = -1;
    }
}
static int g_create24;                     /* the creator's MODE "24 hours", kept on its create screen's own screens */
static void endurance_tick(CPU *c, uint32_t vt){
    /* the network menus: COMM_MODE != 0 (LAN / IP), or the create screen itself: the web's online game runs with COMM_MODE 0
     * (NET) on the create screen, so the 24 hours list never came on there (user 2026-12-15: point to point tracks offered) */
    const int net = MR32(0x00657404u) != 0u || vt == VT_CREATE;
    /* the track settings (locationMP.lay: the track again, the laps) and the car screens are screens of their own, opened
     * from the create screen: the 24 hours lists and race time stay on there, until the create screen says otherwise or
     * the player leaves the game (main menu, lobby, servers, a joiner's screen) */
    if (vt == VT_CREATE) g_create24 = cint(0xDC) == 0 && MR32(0x00657408u) == 4u;
    else if (vt == VT_MAIN || vt == VT_GAMES || vt == VT_SERVERS || vt == VT_JOIN) g_create24 = 0;
    const int on = g_create24;
    if (getenv("LM_NETLOG")){ static uint32_t was = ~0u; const uint32_t now = (uint32_t)net | (vt == VT_CREATE) << 1 |
                              (uint32_t)(cint(0xDC) & 0xFF) << 4 | MR32(0x00657408u) << 12;
        if (now != was){ was = now; fprintf(stderr, "[online] LM2 state: net %d, screen vt %08X (create %d), slot %d, MODE %u\n",
                                            net, vt, vt == VT_CREATE, cint(0xDC), MR32(0x00657408u)); } }
    duration_tick(c);
    if (!pur_menu_online24_want(on, net)) return;
    /* the track picked stays picked when the new list has it (accessor +28 = the row, -1 if none; +30 = a row's text) */
    const uint32_t t = accessor(c, "Track1.Track", 0x005DB2A0u);
    char was[64] = "";
    if (t){ const int32_t row = (int32_t)thiscall(c, t, vfn(t, 0x28), 0, NULL);
            uint32_t ia = (uint32_t)row, sp = row >= 0 ? thiscall(c, t, vfn(t, 0x30), 1, &ia) : 0;
            if (sp) snprintf(was, sizeof was, "%s", (const char *)g_mem + sp); }
    pur_menu_online24(on, net);
    /* the list's row count is the accessor's own (+14), taken when the create screen made it; the 24 hours list (and back)
     * changes the rows under it (00691D04, its +24 = 004F9EF0): 35 rows over 26 tracks, the last nine Monte Carlo
     * Circuit 1 again, and back from 24 hours a list cut short. Its method +08 (004FA660) counts them again (row 0) */
    if (t && MR32(t + 0x24u) == 0x004F9EF0u) thiscall(c, t, vfn(t, 0x08), 0, NULL);
    int now = -1, n = -1;
    if (t){ n = (int)thiscall(c, t, vfn(t, 0x24), 0, NULL);
            for (int i = 0; i < n && i < 256 && now < 0 && was[0]; i++){
                uint32_t ia = (uint32_t)i, sp = thiscall(c, t, vfn(t, 0x30), 1, &ia);
                if (sp && !strcmp((const char *)g_mem + sp, was)) now = i; }
            set_index(c, t, now >= 0 ? now : 0); }
    fprintf(stderr, "[online] LM2: 24 hours track list %s (COMM_MODE %u), %d rows, track '%s' -> row %d\n",
            on ? "on (converted and GT4 tracks)" : "off", MR32(0x00657404u), n, was, now);
    if (getenv("LM_NETLOG") && t){  /* the rows themselves (tests: which tracks the list offers) */
        fprintf(stderr, "[online] LM2: accessor %08X vt %08X:", t, MR32(t));
        for (uint32_t k = 4; k < 0x48; k += 4) fprintf(stderr, " +%02X=%08X", k, MR32(t + k));
        for (uint32_t v = 0x00691D00u; v <= 0x00691D10u; v += 4){ const uint32_t vec = MR32(v);
            fprintf(stderr, " | %08X: %d", v, vec && MR32(vec) && MR32(vec + 4) >= MR32(vec) ? (int)((MR32(vec + 4) - MR32(vec)) / 4) : -1); }
        fprintf(stderr, "\n");
    }
    if (getenv("LM_NETLOG") && t)
        for (int i = 0; i < n && i < 256; i++){
            uint32_t ia = (uint32_t)i, sp = thiscall(c, t, vfn(t, 0x30), 1, &ia);
            fprintf(stderr, "[online] LM2:   row %d '%s'\n", i, sp ? (const char *)g_mem + sp : "?"); }
}
int pu_online_home(uint32_t fe);        /* pu_online.c */
static void online_auto(CPU *c){
    uint32_t fe = c->ecx, obj = fe ? MR32(fe + 0xE0) : 0, vt = obj ? MR32(obj) : 0;
    const double in = now_s() - g_auto_t;
    career_tick(c, fe, vt);
    endurance_tick(c, vt);
    pu_daytime_tick(c, room_page(vt));
    if (g_online_req){ g_online_req = 0; auto_go(1); return; }
    switch (g_auto){
    case 1:   /* on the protocol screen (the button navigated there): Internet */
        if (in < 0.3) break;
        command(c, fe, "SETMODENET"); navigate(c, fe, "accountlogin", 0); auto_go(2); break;
    case 2:
        if (in < 0.5) break;
        if (!g_auto_n){ g_auto_n = 1; set_string(c, "COMMS.ACCOUNTID", online_account()); set_string(c, "COMMS.PASSWORD", "x"); command(c, fe, "SIGNON"); }
        if (cint(0x24) == 0x0E && vt == VT_SERVERS) auto_go(3);
        else if (in > 30){ fprintf(stderr, "[online] no answer from the server (status %d)\n", cint(0x24)); auto_go(0); }
        break;
    case 3: {
        uint32_t sv = accessor(c, "Comms.ServerList", RTTI_SERV);
        int r = sv ? find_row(c, sv, "", "server") : -1;                    /* the row shows once the ping answered */
        if (r < 0){ if (in > 15){ fprintf(stderr, "[online] no server row\n"); auto_go(0); } break; }
        set_index(c, sv, r); command(c, fe, "ENTER"); navigate(c, fe, "udpip", 0); auto_go(4); break; }
    case 4:
        if (vt == VT_GAMES) auto_go(5);
        else if (in > 15) auto_go(0);
        break;
    case 5:   /* in the lobby or a game; back on the server list = leave online */
        if (vt == VT_SERVERS){ command(c, fe, "GOBACK"); auto_go(6); }
        break;
    case 6:   /* accountlogin -> protocol -> main menu */
        if (in < 0.4) break;
        { const int home = pu_online_home(fe); if (home > 0){ auto_go(0); break; } if (home < 0 && in < 3.0) break; }
        if (g_auto_n < 4){ command(c, fe, "GOBACK"); g_auto_n++; g_auto_t = now_s(); }
        else auto_go(0);
        break;
    }
}
/* NETTEST_CAR (the creator) / NETTEST_CAR_J (the joiners) = part of a car list row, any case: the online game's car
 * (PUR-W: "cop 993" = a player cop in an online hot pursuit) */
static void net_car(CPU *c){
    const char *want = getenv(g_role == 1 ? "NETTEST_CAR" : "NETTEST_CAR_J");
    if (!want || !*want) return;
    uint32_t nm = gstr("zMergedList.Car"), acc = call_guest(c, FIND_ACC, 1, &nm);
    if (!acc){ LOG("net car: no zMergedList.Car accessor"); return; }
    int n = (int)thiscall(c, acc, vfn(acc, 0x24), 0, NULL);
    for (int i = 0; i < n && i < 256; i++){
        uint32_t ia = (uint32_t)i, sp = thiscall(c, acc, vfn(acc, 0x30), 1, &ia);
        if (!sp) continue;
        char low[128]; const char *t = (const char*)g_mem + sp; int k = 0;
        for (; t[k] && k < 127; k++) low[k] = (char)tolower((unsigned char)t[k]); low[k] = 0;
        if (strstr(low, want)){ set_index(c, acc, i); LOG("net car: row %d/%d '%.40s'", i, n, t); return; }
    }
    LOG("net car: no '%s' in %d rows", want, n);
}
static void host_mode(CPU *c){
    {   /* the track (PC net_autotest.cpp PickTrack): NETTEST_TRACK = part of its name, else the list's current row */
        uint32_t t = accessor(c, "Track1.Track", 0x005DB2A0u);
        if (!t) LOG("no Track1.Track accessor");
        else {
            int n = (int)thiscall(c, t, vfn(t, 0x24), 0, NULL);
            LOG("tracks: %d", n);
            int r = find_row(c, t, getenv("NETTEST_TRACK") ? getenv("NETTEST_TRACK") : "", "track");
            if (r >= 0) set_index(c, t, r);
        }
    }
    const char *m = getenv("NETTEST_MODE");             /* the MODE combo: 0 PvP, 1 PvE, 3 hot pursuit, 4 24 hours (2, the career, is not offered) */
    if (!m) return;
    uint32_t pm = accessor(c, "Comms.Positional", RTTI_LOCAL);
    int pu_race_mode_row(int);
    const int row = pu_race_mode_row(atoi(m));
    if (row < 0) LOG("race mode %s is not offered", m);
    else if (pm){ set_index(c, pm, row); LOG("race mode %s", m); }
}

/* picks of a test, "zMergedList.Car=gt2;OpponentCar.Car=similar;Track1.Track=snowy": list rows by part of their text (any case),
 * in this order (the opponent modes depend on the player's car) */
static void picks(CPU *c, const char *text, int page){
    char spec[256]; snprintf(spec, sizeof spec, "%s", text);
    for (char *it = strtok(spec, ";"); it; it = strtok(NULL, ";")){
        char *eq = strchr(it, '='); if (!eq) continue; *eq = 0;
        uint32_t nm = gstr(it), acc = call_guest(c, FIND_ACC, 1, &nm);
        if (!acc){ LOG("picks: no %s accessor", it); continue; }
        int n = (int)thiscall(c, acc, vfn(acc, 0x24), 0, NULL), hit = -1;
        if (eq[1] == '#') hit = atoi(eq + 2);          /* a row by its number (Camera.1=#3: rows without a text) */
        for (int i = 0; i < n && i < 256 && hit < 0; i++){
            uint32_t ia = (uint32_t)i, sp = thiscall(c, acc, vfn(acc, 0x30), 1, &ia);
            if (!sp) continue;
            char low[128]; const char *t = (const char*)g_mem + sp; int k = 0;
            for (; t[k] && k < 127; k++) low[k] = (char)tolower((unsigned char)t[k]); low[k] = 0;
            if (strstr(low, eq + 1)){ hit = i; LOG("picks: %s row %d/%d '%.40s'", it, i, n, t); }
        }
        if (hit >= 0){ set_index(c, acc, hit); pu_daytime_tick(c, page); }      /* the time of day follows the track */
        else {
            LOG("picks: %s has no '%s' in %d rows:", it, eq + 1, n);
            for (int i = 0; i < n && i < 64; i++){ uint32_t ia = (uint32_t)i, sp = thiscall(c, acc, vfn(acc, 0x30), 1, &ia);
                                                   if (sp) LOG("  row %d '%.40s'", i, (const char*)g_mem + sp); }
        }
    }
}
/* NETTEST_ROOM=<picks>[|<picks of the next race>...]: the creator's settings of each race of the room */
static void room_picks(CPU *c, int race){
    const char *e = getenv("NETTEST_ROOM");
    for (; e && race > 0; race--){ e = strchr(e, '|'); if (e) e++; }
    if (!e) return;
    char one[256]; snprintf(one, sizeof one, "%s", e);
    char *bar = strchr(one, '|'); if (bar) *bar = 0;
    LOG("room picks: %s", one); picks(c, one, 1);
}

/* ---- CARS2 test: NETTEST=quickrace [NETTEST_OPP=15] [NETTEST_DIFF=0..2] [NETTEST_PROFILE=name]: a single-player Quick Race
 * through the menus; the opponent count and the difficulty are set through their accessors as the combos do, then
 * PLAYGAME.  With CARLOG=<s> the race's cars show in [cars] lines. ---- */
#define RTTI_INT 0x005CD6C8u
/* NETTEST_TOUR="SETTYPEQUICKRACE;quickrace;location;BACK3;...": the menu screens one after another, 4 s each (pictures of them): a
 * word in capitals is a command of the menus, "accessor=text" picks a row, the others are screens (their .lay); a log line "tour <n>: <screen> up" 1 s after each */
static int tour(CPU *c, uint32_t fe){
    static const char *p; static double next; static char last[64];
    if (!p){ p = getenv("NETTEST_TOUR"); if (!p || !*p) return 0; next = now_s(); }
    if (last[0] && now_s() > next - 3.0){ static int nth; LOG("tour %d: %s up", ++nth, last); last[0] = 0; }
    if (now_s() < next) return 1;
    while (*p){
        char w[64]; int n = 0;
        while (*p && *p != ';'){ if (n < 63) w[n++] = *p; p++; }
        w[n] = 0; if (*p) p++;
        if (strchr(w, '=')){ picks(c, w, 0); snprintf(last, sizeof last, "%s", w); next = now_s() + 4.0; return 1; }      /* a row of the screen that is up */
        if (isupper((unsigned char)w[0])){ command(c, fe, w); continue; }
        navigate(c, fe, w, 0); snprintf(last, sizeof last, "%s", w); next = now_s() + 4.0;
        return 1;
    }
    LOG("tour: end"); next = 1e18;
    return 1;
}
static void qr_tick(CPU *c, uint32_t fe, uint32_t vt){
    static int st; static double t0;
    const double in = now_s() - t0;
    if (!st){ st = 1; t0 = now_s(); return; }
    switch (st){
    case 1:
        if (vt != VT_MAIN || in < 4) break;
        { uint32_t u = accessor(c, "UserList.UserList", RTTI_USERS);
          int r = u ? find_row(c, u, getenv("NETTEST_PROFILE") ? getenv("NETTEST_PROFILE") : "", "profile") : -1;
          if (r >= 0) set_index(c, u, r); }
        command(c, fe, "SETNAMETHENBACK"); st = 2; t0 = now_s(); break;
    case 2:
        if (getenv("NETTEST_TOUR") && in >= 3){ tour(c, fe); break; }
        if (vt != VT_MAIN || in < 3) break;
        /* NETTEST_HP=1: the Hot Pursuit entry of the Single Player menu (PUR-W) instead of Quick Race */
        /* NETTEST_SHOWSP=1: stay on the Single Player menu, =2 on the "24 hours" setup, =3 on its track screen (the race
         * time row; shots of the menus, LM2) */
        if (getenv("NETTEST_SHOWSP")){
            const int show = atoi(getenv("NETTEST_SHOWSP"));
            if (show >= 2){ command(c, fe, "SETTYPEENDURANCE"); navigate(c, fe, "endurance", 0); }
            else navigate(c, fe, "singleplayer", 0);
            st = show == 3 ? 98 : 99; t0 = now_s(); break;
        }
        if (getenv("NETTEST_HP")){ command(c, fe, "SETTYPEHOTPURSUIT"); navigate(c, fe, "hotpursuit", 0); }
        /* NETTEST_24H=1: the "24 hours" entry (LM2, runtime/ext/pur_hot_pursuit_menu.cpp) instead of Quick Race */
        else if (getenv("NETTEST_24H")){ command(c, fe, "SETTYPEENDURANCE"); navigate(c, fe, "endurance", 0); }
        else { command(c, fe, "SETTYPEQUICKRACE"); navigate(c, fe, "quickrace", 0); }
        st = 3; t0 = now_s(); break;
    case 3: {
        if (in < 5) break;
        const int n = getenv("NETTEST_OPP") ? atoi(getenv("NETTEST_OPP")) : 15;
        const uint32_t a = accessor(c, "Game.NumOpponents", RTTI_INT);
        if (a){ set_index(c, a, n); LOG("quickrace: opponents %d -> accessor says %d, %d rows", n, (int)thiscall(c, a, vfn(a, 0x6C), 0, NULL),
                                         (int)thiscall(c, a, vfn(a, 0x24), 0, NULL)); }
        else LOG("quickrace: no Game.NumOpponents accessor");
        if (getenv("NETTEST_DIFF")){
            const uint32_t d = accessor(c, "Game.Difficutly", RTTI_LOCAL);
            if (d){ set_index(c, d, atoi(getenv("NETTEST_DIFF"))); LOG("quickrace: difficulty %s", getenv("NETTEST_DIFF")); }
        }
        if (getenv("NETTEST_LAPS")){
            const uint32_t l = accessor(c, "Track1.Laps", RTTI_LOCAL);
            if (l){ int r = find_row(c, l, getenv("NETTEST_LAPS"), "laps"); if (r >= 0) set_index(c, l, r); }
        }
        /* NETTEST_PICK="zMergedList.Car=gt2;OpponentCar.Car=similar;Track1.Track=snowy": list rows by part of their text
         * (any case), in this order (the opponent modes depend on the player's car) */
        if (getenv("NETTEST_PICK")){
            picks(c, getenv("NETTEST_PICK"), 0);
        }
        command(c, fe, "PLAYGAME"); LOG("quickrace: PLAYGAME"); st = 4; t0 = now_s(); break; }
    case 98:  /* NETTEST_SHOWSP=3: the track screen of the "24 hours" setup */
        if (in < 2) break;
        navigate(c, fe, "location", 0); st = 99; break;
    case 4:   /* back in the menus after the race */
        if (vt && in > 12.0 && MR32(SIMTICK) > 640){       /* a race of over 10 s; not the last one's tick, before this one is loaded */
            LOG("quickrace: frontend again (screen vt %08x), sim tick %u", vt, MR32(SIMTICK)); st = 5; t0 = now_s(); }
        break;
    case 5:   /* NETTEST_AGAIN=<n>: n more races from the menu the race came back to */
        /* NETTEST_AFTER=<screen>: the menus' screen to open 2 s after every race (pictures of the menus after a race) */
        { static int went, n; const char *e = getenv("NETTEST_AFTER");
          if (e && *e){
              if (in > 2.0 && !went){ went = 1; n++; command(c, fe, "SETTYPEQUICKRACE"); navigate(c, fe, e, 0); LOG("quickrace: after race %d on '%s'", n, e); }
              if (in < 9.0) break;
              went = 0; } }
        { static int again = -1; if (again < 0){ const char *e = getenv("NETTEST_AGAIN"); again = e ? atoi(e) : 0; }
          /* NETTEST_PICK2: the next races' picks (the quick race screen again: state 3 sets them and plays) */
          if (again > 0 && vt && now_s() - t0 > 4.0){
              again--; LOG("quickrace: again (%d more)", again);
              if (getenv("NETTEST_PICK2")){ 
#ifdef _WIN32
                  _putenv_s("NETTEST_PICK", getenv("NETTEST_PICK2"));
#else
                  setenv("NETTEST_PICK", getenv("NETTEST_PICK2"), 1);
#endif
                   st = 3; t0 = now_s() - 5.0; }
              else { command(c, fe, "PLAYGAME"); st = 4; t0 = now_s(); } } }
        break;
    }
}
static void fe_tick(CPU *c){
    static double since, last_ready, all_since;
    static int phase;
    if (g_busy) return;
    g_busy = 1;
    uint32_t fe = c->ecx, obj = fe ? MR32(fe + 0xE0) : 0, vt = obj ? MR32(obj) : 0;
    double t = now_s();
    int slot = cint(0xDC);
    if (g_role == 3){ qr_tick(c, fe, vt); g_busy = 0; return; }
    if (g_online && online_tick(c, fe, vt)){ g_busy = 0; return; }
    if (g_role == 1){
        if (phase == 0 && vt == VT_CREATE && slot >= 0){ phase = 1; since = t; LOG("create screen, slot %d", slot); if (g_online) host_mode(c); net_car(c); room_picks(c, 0); }
        /* NETTEST_MODE_BACK=<m>: 2 s on the create screen, the MODE row goes to m (tests: the 24 hours list gives way to
         * the whole one, LM2) */
        { static int back; const char *e = getenv("NETTEST_MODE_BACK");
          if (phase == 1 && !back && e && *e && t - since > 2.0){ back = 1;
              uint32_t pm = accessor(c, "Comms.Positional", RTTI_LOCAL); int pu_race_mode_row(int); const int row = pu_race_mode_row(atoi(e));
              if (pm && row >= 0){ set_index(c, pm, row); LOG("race mode back to %s", e); } } }
        /* NETTEST_LOCMP=1: the creator opens its track screen (locationMP.lay) and stays there (shots; LM2's race time) */
        if (phase == 1 && t - since > 3.0 && getenv("NETTEST_LOCMP")){ navigate(c, fe, "locationMP", 0); phase = 9; }
        if (phase == 1 && t - since > 2.0){
            int all = (int)call_guest(c, CANSTART, 0, NULL), m = members();
            if (!(all && m >= g_players && (g_humans < 0 || g_humans >= g_players))) all_since = 0;
            else if (!all_since){ all_since = t; LOG("all %d ready", m); }
            if (all_since && t - all_since > 5.0){ phase = 2; command(c, fe, "PLAYGAME"); LOG("back from PLAYGAME"); }
        }
        /* ON2: the next race of a tournament once the create screen is back; NETTEST_AGAIN=<n>: n more races of any mode */
        static uint32_t raced; static int again = -1;
        if (again < 0){ const char *e = getenv("NETTEST_AGAIN"); again = e ? atoi(e) : 0; }
        if (phase == 2 && vt == VT_CREATE && MR32(SIMTICK) > 64 && MR32(SIMTICK) != raced && (g_dir[0] || again > 0)){
            if (!g_dir[0]) again--;
            raced = MR32(SIMTICK); phase = 1; since = t + 5.0; all_since = 0; { static int nth; room_picks(c, ++nth); } LOG("back on the create screen: next race (%s)", g_dir); }
    } else {
        if (phase == 0 && vt == VT_JOIN && slot >= 0 && cbyte(0xBC)){ phase = 1; since = t; LOG("join screen, slot %d", slot); net_car(c); }
        if (phase == 1 && t - since > 3.0 && slot >= 0 && slot < 8 && cbyte(0xBC)){
            if (!MR32(CARINFO + (uint32_t)slot * 0x580u + CI_READY) && t - last_ready > 3.0){ last_ready = t; command(c, fe, "READY"); }
        }
    }
    g_busy = 0;
}


/* LAMP-NET test, NETTEST_LIGHTS=1: horn, lights and turn signals between the players of a network race.  The creator
 * presses them in its own input packet 005E99DC (byte 0: bit 1 horn, bits 3..7 the event; _mod GP1-race-input-path.md):
 * horn held 4..6 s of race time, then the events 13 lights (8 s), 10 left signal (11 s), 12 hazards (14 s), 13 lights
 * again (17 s).  A joiner: horn 19..20 s, 12 hazards (20 s), 15 high beams (22 s), 12 hazards off (24 s).  Every game
 * logs each racer's horn byte (+D86) and lamp bits (+D87) whenever they change (pu_net.c LAMP-NET). */
static void lamps_test(uint32_t tick, int own){
    static int on = -1; static uint32_t last; static uint8_t seen[16][2]; static int fired;
    if (on < 0){ const char *e = getenv("NETTEST_LIGHTS"); on = e ? atoi(e) : 0; }
    if (!on) return;
    if (tick < last){ fired = 0; memset(seen, 0, sizeof seen); }
    last = tick;
    {   /* times in sim ticks (64 a second); NETTEST_LIGHTS=2: every game's headlights and hazards at once, on the grid
         * (a picture of the other's car: online_test --shot) */
        static const struct { uint32_t t; uint8_t ev; } host[] = { {8 * 64, 13}, {11 * 64, 10}, {14 * 64, 12}, {17 * 64, 13} },
                                                        join[] = { {20 * 64, 12}, {22 * 64, 15}, {24 * 64, 12} },
                                                        grid[] = { {32, 13}, {48, 12} };
        const int creator = g_role == 1, n_ev = on == 2 ? 2 : creator ? 4 : 3;
        const uint32_t h0 = on == 2 ? 0u : creator ? 4u : 19u, h1 = on == 2 ? 0u : creator ? 6u : 20u;
        uint8_t *pk = g_mem + 0x005E99DCu;
        if (tick >= h0 * 64u && tick < h1 * 64u) pk[0] |= 2;
        const int f = fired < n_ev ? fired : 0;
        const uint32_t s = on == 2 ? grid[f].t : creator ? host[f].t : join[f].t;
        const uint8_t ev = on == 2 ? grid[f].ev : creator ? host[f].ev : join[f].ev;
        if (fired < n_ev && tick >= s && (pk[0] >> 3) == 0){
            pk[0] = (uint8_t)((pk[0] & 7) | (ev << 3));
            LOG("lamps: event %u pressed at tick %u", ev, tick); fired++;
        }
    }
    const int n = (int)MR32(0x005E8AE8u);
    for (int i = 0; i < n && i < 16; i++){
        const uint32_t k = MR32(CARS_L_RACER + 4u * (uint32_t)i); if (!k) continue;
        const uint8_t h = MR8(k + 0xD86u), l = MR8(k + 0xD87u);
        if (h != seen[i][0] || l != seen[i][1]){
            seen[i][0] = h; seen[i][1] = l;
            LOG("lamps: tick %u car %d%s horn %u lamps %02x", tick, i, i == own ? " (own)" : "", h, l);
        }
    }
}

/* leave the race as the race menu's "quit" entry does (004152E0 case 5) */
static void menu_quit(CPU *c){
    call_guest(c, 0x004AB270u, 0, NULL);
    call_guest(c, 0x004120F0u, 0, NULL);
    MR32(0x00606A90u) = 0; MR32(0x00606A8Cu) = 1; MR32(0x00606A88u) = 0;
    if ((int)MR32(0x005E99F4u) < 2){ uint32_t one = 1; MR32(0x00657424u) = 3; call_guest(c, 0x00416AC0u, 1, &one); }
}

void pu_race_quit(CPU *c){ menu_quit(c); }

/* A network race never ends by itself (00417010 skips the "everyone finished" end for game type 3): every player leaves
 * through the race menu, and the creator's results (tournaments) hold only the cars that finished before it left.  So in a
 * network race (006573E8 == 3) the runtime leaves for the player as the menu's "quit" entry does (004152E0 case 5; PC mod
 * NetAutotest_RaceTick): 8 s after every racer has a result (time to read them); with only bots still on the road 30 s
 * after the own finish; with a player still racing up to 2 minutes, 5 for the player whose game drives the bots and the
 * police (HPNET1: it left after 30 s and everybody else's police and bots stood still; the next player takes them over
 * now, but a change of driver is better not needed).  From the race's input hook 0x413800. */
void nettest_race(CPU *c){
    static uint32_t finished_at, last_tick; static int left;
    if (g_role == 3){                                                                         /* quickrace: AI drives the player */
        if (getenv("NETTEST_AI")) MR32(CARINFO + CI_AIDRIVE) = 1;
        /* NETTEST_TRACE=1 (PERF2, A/B of builds): every 10 s of race time each racer's progress (+B54), speed (+35C) and finish
         * state (+B50) */
        static int tr = -1; static uint32_t last;
        if (tr < 0){ const char *e = getenv("NETTEST_TRACE"); tr = e && *e == '1'; }
        const uint32_t tick = MR32(SIMTICK);
        if (tr && tick / 640u != last / 640u){
            char line[600]; int k = snprintf(line, sizeof line, "trace tick %u:", tick);
            const int n = (int)MR32(0x005E8AE8u);
            for (int i = 0; i < n && i < 16 && k < (int)sizeof line - 40; i++){
                const uint32_t car = MR32(CARS_L_RACER + 4u * (uint32_t)i); if (!car) continue;
                float v; memcpy(&v, g_mem + car + 0x35C, 4);
                k += snprintf(line + k, sizeof line - (size_t)k, " %d/%.0f/%d", (int)MR32(car + 0xB54), v, (int)MR32(car + 0xB50));
            }
            LOG("%s", line);
        }
        last = tick;
        /* NETTEST_RACE_S=<s>: leave each race after s seconds of race time (the race menu's quit, as below) */
        { static int rs = -1; static uint32_t qlast; static int quit;
          if (rs < 0){ const char *e = getenv("NETTEST_RACE_S"); rs = e ? atoi(e) : 0; }
          if (tick < qlast) quit = 0;
          qlast = tick;
          if (rs > 0 && !quit && tick > (uint32_t)rs * 64u){
              quit = 1; LOG("quickrace: leaving the race after %d s (tick %u)", rs, tick);
              menu_quit(c);
          } }
        return;
    }
    if (MR32(0x006573E8u) != 3u || !comms()) return;
    const uint32_t tick = MR32(SIMTICK);
    static uint32_t over_at;                                           /* since when every racer is done, 0 = not yet */
    if (tick < last_tick) finished_at = over_at = 0, left = 0;
    last_tick = tick;
    const int pi = (int)MR32(0x0065741Cu);
    if (left || pi < 0 || pi > 15) return;
    /* NETTEST_QUIT_H / NETTEST_QUIT_J=<s>: the creator / a joiner quits after s seconds of race, as a player does in the menu */
    if (g_role > 0){
        static int qs = -1;
        if (qs < 0){ const char *e = getenv(g_role == 1 ? "NETTEST_QUIT_H" : "NETTEST_QUIT_J"); qs = e ? atoi(e) : 0; }
        if (qs > 0 && tick > 0x1C0u + (uint32_t)qs * 64u){ left = 1; LOG("test: quits the race at tick %u", tick); menu_quit(c); return; }
    }
    const uint32_t car = MR32(CARS_L_RACER + 4u * (uint32_t)pi);
    if (!car) return;
    lamps_test(tick, pi);
    const int b50 = (int)MR32(car + 0xB50u);
    if (!b50){ finished_at = 0; return; }
    if (!finished_at){ finished_at = tick ? tick : 1; over_at = 0; LOG("local car finished (state %d) at tick %u", b50, tick); return; }
    const int over = pu_netrace_over(), players = pu_netrace_humans_racing();
    if (!over) over_at = 0;
    if (over && !over_at) over_at = tick;
    if (over ? tick - over_at < 8 * 64 : tick - finished_at < (!players ? 30u : pu_net_driving() ? 300u : 120u) * 64u) return;
    left = 1;
    LOG("leaving the race (tick %u, %s)", tick, over ? "every racer is done" : players ? "a player still races" : "only bots still race");
    menu_quit(c);
}

void nettest_hook(CPU *c, uint32_t ip){
    if (g_role < 0) init_role();
    /* test: NETTEST_DIMOUSE=1 puts the mouse in the DirectInput access mode as the race's pause menu does (mouse.c
     * MOUSE_setstate 005370C0, INPUT_STATE_ACCESSMODE 7); the menus' clicks must still land where they are made */
    { static int done; if (!done && ip == 0x4D2B80u && getenv("NETTEST_DIMOUSE")){ done = 1;
        uint32_t a[2] = { 7, 1 }; call_guest(c, 0x005370C0u, 2, a); LOG("mouse access mode %u", MR32(0x005DE758u)); }
      static uint32_t n; if (done && ip == 0x4D2B80u && ++n % 120 == 0)
        LOG("mouse mode %u cursor %d,%d window %d,%d", MR32(0x005DE758u), (int)MR32(0x0069E07Cu), (int)MR32(0x0069E080u),
            (int)MR32(0x006A6448u), (int)MR32(0x006A6444u)); }
    if (!g_role || (g_online && getenv("NETTEST_UI"))){
        if (ip == 0x4D2B80u && !g_busy){
            g_busy = 1; online_auto(c);
            const uint32_t fe = c->ecx, obj = fe ? MR32(fe + 0xE0u) : 0;
            pu_online_tick(c, fe, obj ? MR32(obj) : 0);        /* ON3 */
            g_busy = 0;
        }
        if (!g_role) return; }
    if (ip == 0x4D2B80u){                                /* tests: LM2's race time row and TOD1's too */
        if (!g_busy){ const uint32_t obj = c->ecx ? MR32(c->ecx + 0xE0u) : 0;
                      g_busy = 1; duration_tick(c); if (!(g_online && getenv("NETTEST_UI"))) pu_daytime_tick(c, room_page(obj ? MR32(obj) : 0)); g_busy = 0; }
        fe_tick(c);
    }
    /* the joiner connects at game start and again when the frontend starts (the second
     * hung it): cmp ecx,ebx / je at 004D3D00 taken = no second join */
    else if (ip == 0x4D3D00u && g_role == 2){ c->ecx = c->ebx; LOG("frontend's second join skipped"); }
}
