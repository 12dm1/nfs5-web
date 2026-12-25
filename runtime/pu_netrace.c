/* HPNET1 (user 2026-12-25): an online race that looks and ends the same for everybody in it (game type 3).
 *
 * WHO DRIVES THE REST.  The bots and the police are run by one player's game, the driver: the player with the lowest slot
 * who is still in the race (the creator, as before, until it leaves).  When it leaves, the next one takes them over where
 * they are.  Before, they stood still for everybody else.
 *
 * RESULTS.  A player's finish time reaches the others with the game's own message (B7: slot, time), judged on the player's
 * own PC.  The game kept no other result: a bot, an arrest, a police player or somebody who left had none, the Race Summary
 * listed only players with a time, and while a member who had left was still counted as racing nobody's place was known
 * (0048D770).  So every car's result is kept here:
 *   finished (time), arrested, out, the police won / lost.
 *  - the same message carries the ones that are no time, as numbers no race time reaches (T_*, below 800000h: the field is
 *    signed 24 bits); web/online/netgather.mjs knows them (NO_TIME);
 *  - the state packet [BE][C0 | slot] says it again four times a second, for the bots too, with the pursuit's state (tickets,
 *    meter, arrest: runtime/ext/pur_pursuit_rules.cpp), so that nobody judges somebody else's car;
 *  - 0048D770 / 0048D7F0 (finish time, place) answer from here, the bots counted;
 *  - the Race Summary lists every racer: the finished by time, the rest on the road, the arrested, the ones who left, the
 *    police (0042C080 the window's own update, 0042C110 its refresh: pu_ext.c);
 *  - an arrested player and the police get the summary too (a race end without a place), and stay in the race as the
 *    finished do.
 *
 * THE OTHERS' CARS.
 *  - A remote car is pulled 8 % of the way to its place a tick (004A04A0), a steady 11.5 ticks (0.18 s) behind: 6 m at
 *    120 km/h.  Now it first moves with the car's own speed (the PC mod's net_smooth); the filter only smooths corrections.
 *  - Its physics runs with no speed of its own, so its wheels "slip" at 0.4..0.95 all the time: smoke from 0.5 on (0043EF80).
 *    The owner's real slip comes with the car state (header byte 3, front and rear in 4 bits each, bit 1 of byte 2 says so).
 *  - The own car's state goes out 16 times a second instead of 8.
 *
 * ?env=  NET_SMOOTH=0  NET_RATE=8  NET_SLIP=0 (tests: as before)   NETRACE_LOG=1 (more lines) */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "pu_cars.h"
#include "pu_netrace.h"

uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
uint32_t gheap_alloc(int heap, uint32_t n, int zero);
void sub_0042c080_orig(CPU *);
void pu_probe_summary(uint32_t table, int place);

#define COMMS     0x00628C70u
#define GTYPE     0x006573E8u      /* 3 = a network race */
#define RACETYPE  0x006573ECu      /* 1 = pursuit */
#define COMM_MODE 0x00657404u      /* != 0: a network race that sends car states */
#define RMODE     0x00657408u      /* the online mode: 0 quick race .. 3 hot pursuit, 4 "24 hours" */
#define MYCAR     0x0065741Cu
#define SIMTICK   0x00606AC4u
#define GREEN     0x1C0            /* the tick of the green light; race times count from it */
#define DERBY     0x00657400u
#define F_HUMAN   0x4u
#define F_COP     0x20u
#define F_HCOP    0x200u

enum { T_ARRESTED = 0x400000, T_OUT = 0x500000, T_COPS_WIN = 0x600000, T_COPS_LOSE = 0x700000, T_END = 0x800000 };

typedef struct {
    int kind, value;               /* NR_*, the B7 number */
    int slot, member, in;          /* the member's slot (-1: no member), in the list now, still in the race (E5) */
    int last48; uint32_t heard;    /* the member's last packet tick, and when it changed here */
    float progress;                /* laps at the end */
    int state_b50; uint32_t state_at;  /* what its owner said last, and when (0: never) */
    float slip_f, slip_r; uint32_t slip_at;
    int slice, slice_n; uint32_t slice_at;   /* the road slice its owner says (state packet 21..22), packets in a row that ours is another road */
    uint32_t gone;                 /* the tick this player's game was no longer in the race (0: it is) */
} Res;
static Res g_res[CARS_MAX];
static int g_run, g_driver = -1, g_own_sent, g_own_end;
static uint32_t g_last = ~0u, g_buf, g_state_n;
/* CONN: the server's word, twice a second ([BE][FF][slot][slots]): who drives the bots and the police, and whom it has not heard of
 * for 1.5 s.  Without one (an older server) the driver is found here */
static int g_said = -1; static uint32_t g_away, g_said_at;
static int g_smooth = -1, g_rate = 16, g_slip = 1, g_log;

static float rf(uint32_t a){ float f; memcpy(&f, g_mem + a, 4); return f; }
static void wf(uint32_t a, float f){ memcpy(g_mem + a, &f, 4); }
static int16_t rs(uint32_t a){ return (int16_t)MR16(a); }
static int car_ok(uint32_t car){ return car >= 0x10000u && car < GUEST_END - 0x2000u; }
static uint32_t car_at(int idx){
    const uint32_t car = idx >= 0 && idx < CARS_MAX && (uint32_t)idx < MR32(CARS_N_CARS) ? MR32(CARS_L_CARS + 4u * (uint32_t)idx) : 0;
    return car_ok(car) ? car : 0;
}
static int own(void){ const uint32_t i = MR32(MYCAR); return i < CARS_MAX ? (int)i : -1; }
static uint32_t comms(void){ const uint32_t k = MR32(COMMS); return k && MR32(k + 8) && !MR8(k + 0xBF) ? k : 0; }

static void config(void){
    if (g_smooth >= 0) return;
    const char *e = getenv("NET_SMOOTH"); g_smooth = !(e && *e == '0');
    if ((e = getenv("NET_RATE")) && *e) g_rate = atoi(e) >= 16 ? 16 : 8;
    if ((e = getenv("NET_SLIP")) && *e == '0') g_slip = 0;
    g_log = getenv("NETRACE_LOG") != NULL;
}

int pu_netrace_on(void){
    const uint32_t k = comms();
    return k && MR32(GTYPE) == 3u && MR32(COMM_MODE) && !MR8(k + 0xBC) && (int)MR32(k + 0xDC) >= 0;
}

/* ---- the members (comms+260: node+8 the player, +40 its slot, +4C its car index, +48 its last packet, +50 its time) ---- */
typedef struct { uint32_t pl; int slot, idx, in; } Member;
static int members(Member *m, int cap){
    const uint32_t k = comms(), head = k ? MR32(k + 0x260) : 0;
    int n = 0;
    for (uint32_t p = head ? MR32(head) : 0; p && p != head && n < cap; p = MR32(p)){
        const uint32_t pl = MR32(p + 8);
        if (!pl) continue;
        m[n].pl = pl; m[n].slot = (int)MR32(pl + 0x40); m[n].idx = (int)MR32(pl + 0x4C);
        m[n].in = m[n].slot >= 0 && m[n].slot < 8 && (MR8(k + 0xE5) >> m[n].slot & 1);
        n++;
    }
    return n;
}

/* ---- the driver ---- */
static int find_driver(void){
    Member m[16];
    const int n = members(m, 16);
    int best = -1;
    for (int i = 0; i < n; i++) if (g_said >= 0 && m[i].slot == g_said && m[i].in && car_at(m[i].idx)) return g_said;
    for (int i = 0; i < n; i++){
        const uint32_t car = car_at(m[i].idx);
        if (!m[i].in || !car || !(MR32(car + 0x52C) & F_HUMAN)) continue;
        if (best < 0 || m[i].slot < best) best = m[i].slot;
    }
    return best < 0 ? 0 : best;
}
int pu_net_driving(void){
    const uint32_t k = comms();
    if (!k) return 0;
    return (int)MR32(k + 0xDC) == (g_run ? g_driver : 0);
}

/* ---- results ---- */
static int kind_of(int v){
    return v < 0 ? NR_RACING : v < T_ARRESTED ? NR_FINISHED : v < T_OUT ? NR_ARRESTED : v < T_COPS_WIN ? NR_OUT :
           v < T_COPS_LOSE ? NR_COPS_WIN : NR_COPS_LOSE;
}
static const char *const k_kind[] = { "racing", "finished", "arrested", "out", "the police won", "the police lost" };
static const char *name_of(int idx){
    const uint32_t car = car_at(idx), ci = car ? MR32(car + 0x558) : 0;
    return ci ? (const char *)g_mem + ci + 0x17C : "?";
}
static void set_result(int idx, int v, const char *how){
    Res *r = &g_res[idx];
    const uint32_t car = car_at(idx);
    if (r->kind != NR_RACING || v < 0 || v >= T_END || !car) return;
    r->kind = kind_of(v); r->value = v;
    if (r->progress <= 0.0f) r->progress = rf(car + 0xAF8);
    char t[32] = "";
    if (r->kind == NR_FINISHED) snprintf(t, sizeof t, " %d:%05.2f", v / 3840, (v % 3840) / 64.0);
    fprintf(stderr, "[netrace] car %d '%.24s' %s%s (%s, tick %u)\n", idx, name_of(idx), k_kind[r->kind], t, how, MR32(SIMTICK));
}
int pu_netrace_kind(int idx){ return idx >= 0 && idx < CARS_MAX && g_run ? g_res[idx].kind : NR_RACING; }

/* the finish time of a car, -1 while it has none; and while somebody who still races has not been heard of up to that time
 * (0.1 s: their packets are on the way), so a place is not shown before it is certain.  Somebody silent for 2 s, a bot this
 * game drives and a player who left do not count (the stock code waited for them for ever) */
static int time_of(int idx){
    if (idx < 0 || idx >= CARS_MAX || g_res[idx].kind != NR_FINISHED) return -1;
    const int t = g_res[idx].value;
    const uint32_t now = MR32(SIMTICK);
    for (int i = 0; i < CARS_MAX; i++){
        const Res *r = &g_res[i];
        if (i == idx || r->kind != NR_RACING || !r->member || !r->in || i == own()) continue;
        const uint32_t car = car_at(i);
        if (!car || (MR32(car + 0x52C) & F_HCOP) || (!(MR32(car + 0x52C) & F_HUMAN) && pu_net_driving())) continue;
        if (r->last48 >= 0 && r->last48 < T_ARRESTED && r->last48 - GREEN < t && now - r->heard < 128u) return -1;
    }
    return t;
}
static int endurance(void){ return MR32(RMODE) == 4u; }
static int before(int a, int b){                      /* car a's result is better than b's; both finished */
    if (endurance() && fabsf(g_res[a].progress - g_res[b].progress) > 1e-4f) return g_res[a].progress > g_res[b].progress;
    return g_res[a].value < g_res[b].value;
}
static int place_of(int idx){
    if (time_of(idx) < 0) return -1;
    int n = 1;
    for (int i = 0; i < CARS_MAX; i++) if (i != idx && g_res[i].kind == NR_FINISHED && before(i, idx)) n++;
    return n;
}
/* 0048D770(car index) the finish time, 0048D7F0(car index) the place, both -1 = not yet; cdecl */
void sub_0048d770(CPU *restrict c){ const int i = (int)MR32(c->esp + 4); c->eax = (uint32_t)(g_run && pu_netrace_on() ? time_of(i) : -1); POP32(c->eip); }
void sub_0048d7f0(CPU *restrict c){ const int i = (int)MR32(c->esp + 4); c->eax = (uint32_t)(g_run && pu_netrace_on() ? place_of(i) : -1); POP32(c->eip); }

/* every racer has a result (the police players' own comes with it) */
int pu_netrace_over(void){
    if (!g_run) return 0;
    for (int i = 0; i < CARS_MAX; i++){
        const uint32_t car = g_res[i].member ? car_at(i) : 0;
        if (car && g_res[i].kind == NR_RACING && g_res[i].in) return 0;
    }
    return 1;
}
int pu_netrace_humans_racing(void){                   /* the other players without a result */
    int n = 0;
    for (int i = 0; i < CARS_MAX; i++){
        const uint32_t car = g_res[i].member && g_res[i].in && i != own() ? car_at(i) : 0;
        if (car && g_res[i].kind == NR_RACING && (MR32(car + 0x52C) & F_HUMAN)) n++;
    }
    return n;
}

/* the own race ends without a finish line: arrested, or the police player's team has won or lost (pur_pursuit_rules.cpp) */
void pu_netrace_end(int kind){
    const int i = own();
    if (!g_run || i < 0 || g_res[i].kind != NR_RACING) return;
    const int left = 0xFFFFF - (int)MR32(SIMTICK);
    set_result(i, (kind == NR_ARRESTED ? T_ARRESTED : kind == NR_COPS_WIN ? T_COPS_WIN : kind == NR_COPS_LOSE ? T_COPS_LOSE : T_OUT)
                  + (left > 0 ? left : 0), "own");
    g_own_end = 1;
}

/* ---- the Race Summary: table + 4 + (row * 6 + column) * 32, 4 columns in a network race (place, name, car, time) ---- */
static void cell(uint32_t table, int row, int col, const char *t){
    snprintf((char *)g_mem + table + 4u + ((uint32_t)row * 6u + (uint32_t)col) * 32u, 32, "%s", t);
}
static const char *ordinal(int n){
    static char t[16];
    const int r = n % 100;
    snprintf(t, sizeof t, "%d%s", n, r >= 11 && r <= 13 ? "th" : r % 10 == 1 ? "st" : r % 10 == 2 ? "nd" : r % 10 == 3 ? "rd" : "th");
    return t;
}
typedef struct { int idx, group; double key; } Row;
void pu_netrace_summary(CPU *c, uint32_t self){
    const uint32_t table = MR32(self + 0x120u);
    if (!table) return;
    Row rows[CARS_MAX]; int n = 0;
    const int racers = (int)MR32(CARS_N_RACERS);
    for (int k = 0; k < racers && k < CARS_MAX; k++){
        const uint32_t car = MR32(CARS_L_RACER + 4u * (uint32_t)k);
        if (!car_ok(car)) continue;
        const int i = (int)MR32(car + 0x520u);
        if (i < 0 || i >= CARS_MAX) continue;
        const Res *r = &g_res[i];
        Row w = { i, 0, 0.0 };
        if (MR32(car + 0x52C) & F_HCOP){ w.group = 4; w.key = i; }
        else if (r->kind == NR_FINISHED){ w.group = 0; w.key = endurance() ? -(double)r->progress : r->value; }
        else if (r->kind == NR_RACING){ w.group = 1; w.key = -(double)rf(car + 0xAF8); }
        else if (r->kind == NR_ARRESTED){ w.group = 2; w.key = r->value; }                 /* the later arrest first */
        else { w.group = 3; w.key = -(double)r->progress; }
        int at = n++;
        while (at > 0 && (rows[at - 1].group > w.group || (rows[at - 1].group == w.group && rows[at - 1].key > w.key))){ rows[at] = rows[at - 1]; at--; }
        rows[at] = w;
    }
    const int me = own();
    int mine = -1;
    for (int r = 0; r < n; r++) if (rows[r].idx == me) mine = r;
    if (mine > 7){ rows[7] = rows[mine]; mine = 7; }
    static uint32_t tb; if (!tb) tb = gheap_alloc(1, 64, 1);
    for (int r = 0; r < 8; r++){
        if (r >= n){ for (int k = 0; k < 6; k++) cell(table, r, k, " "); continue; }
        const int i = rows[r].idx;
        const uint32_t car = car_at(i), ci = car ? MR32(car + 0x558u) : 0;
        if (!ci) continue;
        const Res *q = &g_res[i];
        char t[32];
        cell(table, r, 0, rows[r].group == 0 ? ordinal(place_of(i) > 0 ? place_of(i) : r + 1) : rows[r].group == 4 ? "Cop" : "-");
        cell(table, r, 1, (const char *)g_mem + ci + 0x17C);
        snprintf(t, 16, "%s", (const char *)g_mem + ci + 0x534u);                          /* as the stock row: 15 letters */
        cell(table, r, 2, t);
        { const uint32_t a[3] = { (uint32_t)r, 2u, MR32(ci + 0x218u) }; pu_guest_call(c, MR32(MR32(table) + 0x14u), table, a, 3); }
        if (q->kind == NR_FINISHED && endurance()) snprintf(t, sizeof t, "%.2f laps", (double)q->progress);
        else if (q->kind == NR_FINISHED){ const uint32_t a[3] = { (uint32_t)q->value, tb, 0 }; pu_guest_call(c, 0x004356E0u, 0, a, 3);
                                          snprintf(t, sizeof t, "%s", (const char *)g_mem + tb); }
        else snprintf(t, sizeof t, "%s", rows[r].group == 4 ? (q->kind == NR_COPS_WIN ? "COPS WIN" : q->kind == NR_COPS_LOSE ? "COPS LOSE" :
                                                               q->kind == NR_OUT ? "Left" : "On duty")
                                         : q->kind == NR_RACING ? "Racing" : q->kind == NR_ARRESTED ? "ARRESTED" : "DNF");
        cell(table, r, 3, t);
        cell(table, r, 4, " "); cell(table, r, 5, " ");
        MR32(self + 0x1BCu + 4u * (uint32_t)(i & 15)) = 1u;
    }
    { const uint32_t a = (uint32_t)(mine + 1); pu_guest_call(c, MR32(MR32(table) + 8u), table, &a, 1); }
    pu_probe_summary(table, me >= 0 ? place_of(me) : -1);
}
/* 0042C080, thiscall: the window's update of every frame; it added a player's row once their time was known */
void sub_0042c080(CPU *restrict c){
    static uint32_t filled;
    const uint32_t self = c->ecx, now = MR32(SIMTICK);
    if (!pu_netrace_on() || !g_run){ sub_0042c080_orig(c); return; }
    if (now - filled >= 32u){ filled = now; pu_netrace_summary(c, self); }
    pu_guest_call(c, 0x0041A7A0u, self, NULL, 0);
    if ((pu_guest_call(c, 0x0042A3B0u, self, NULL, 0) & 0xFFu) && !(pu_guest_call(c, 0x0042A410u, self, NULL, 0) & 0xFFu)){
        const uint32_t table = MR32(self + 0x120u);
        pu_guest_call(c, MR32(MR32(table) + 4u), table, NULL, 0);
    }
    POP32(c->eip);
}

/* ---- the race's own frame (hook 00413800): the end of the own race goes to the others, with the summary for a race that
 * ended without a place (as 00426A80(1) opens it after a finish: no place pop-up) ---- */
void pu_netrace_frame(CPU *c){
    if (!g_own_end || g_own_sent || !pu_netrace_on()) return;
    const int i = own();
    if (i < 0) return;
    g_own_sent = 1;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    pu_guest_call(c, 0x0042E030u, 0, NULL, 0);
    pu_guest_call(c, 0x00436F60u, 0, NULL, 0);
    if (!MR8(0x0060CA70u)){
        const uint32_t w = MR32(0x0060CA5Cu);
        if (w) pu_guest_call(c, MR32(MR32(w) + 8u), w, NULL, 0);
        const uint32_t one = 1;
        pu_guest_call(c, 0x00426C90u, 0, &one, 1);
        MR8(0x0060CA70u) = 1;
    }
    MR32(0x0060CA90u) = MR32(0x0060CA94u) = 0; MR8(0x0060CA78u) = 0;
    const uint32_t a[2] = { (uint32_t)g_res[i].value, 0 };
    pu_guest_call(c, 0x0048DA60u, 0, a, 2);
    fprintf(stderr, "[netrace] the own race is over (%s): the summary is up\n", k_kind[g_res[i].kind]);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* ---- the state packet: [0] BE [1] C0 | slot [2..7], [16..19] the pursuit's state (pur_rules_state_get) [8] the result (-1
 * racing) [12] laps done (float) [20] race status +B50 [21..23] 0 ---- */
#define ST_LEN 24
void pur_rules_state_get(int idx, uint8_t *p);
void pur_rules_state_set(int idx, const uint8_t *p);
void pu_netrace_send(CPU *c, uint32_t link){
    if (!g_run || (g_state_n++ & (g_rate == 16 ? 3u : 1u))) return;
    static uint32_t pkt; if (!pkt) pkt = gheap_alloc(1, ST_LEN, 1);
    const int me = own(), driving = pu_net_driving();
    for (int i = 0; i < CARS_MAX; i++){
        const Res *r = &g_res[i];
        const uint32_t car = r->member ? car_at(i) : 0;
        if (!car || r->slot < 0 || !(i == me || (driving && !(MR32(car + 0x52C) & F_HUMAN)))) continue;
        uint8_t *p = g_mem + pkt;
        memset(p, 0, ST_LEN);
        pur_rules_state_get(i, p);
        p[0] = 0xBE; p[1] = (uint8_t)(0xC0 | r->slot);
        MR32(pkt + 8) = (uint32_t)(r->kind == NR_RACING ? -1 : r->value);
        wf(pkt + 12, r->kind == NR_RACING ? rf(car + 0xAF8) : r->progress);
        p[20] = (uint8_t)MR32(car + 0xB50);
        { const uint16_t sl = (uint16_t)(MR16(car + 8) + 1u); p[21] = (uint8_t)sl; p[22] = (uint8_t)(sl >> 8); }
        const uint32_t a[3] = { link, pkt, ST_LEN };
        const uint32_t ok = pu_guest_call(c, 0x0055D4D0u, 0, a, 3);
        static unsigned n;
        if (g_log && (n++ & 1023u) == 0) fprintf(stderr, "[netrace] state packet %u sent: slot %d, result %d (send says %d)\n", n, r->slot, (int)MR32(pkt + 8), (int)ok);
    }
}
/* the marks of a car state this game sends: header byte 2 bit 1 (a car), bit 2 (a police car), byte 3 the slips */
void pu_netrace_mark(uint32_t buf, uint32_t car, int police){
    if (!car) return;
    float f = fmaxf(rf(car + 0x870), rf(car + 0x934)), r = fmaxf(rf(car + 0x9F8), rf(car + 0xABC));
    if (!(f >= 0.0f)) f = 0.0f; if (f > 1.0f) f = 1.0f;
    if (!(r >= 0.0f)) r = 0.0f; if (r > 1.0f) r = 1.0f;
    MR8(buf + 2) |= police ? 4 : 2;
    MR8(buf + 3) = (uint8_t)((int)(f * 15.0f + 0.5f) << 4 | (int)(r * 15.0f + 0.5f));
}
static int idx_of_slot(int slot){ for (int i = 0; i < CARS_MAX; i++) if (g_res[i].member && g_res[i].slot == slot) return i; return -1; }

/* hook 0048F61E: every received BE packet, before the game's own code */
void pu_netrace_packet(uint32_t msg){
    if (!msg || !g_run) return;
    const uint8_t who = MR8(msg + 1);
    if (who == 0xFFu){ g_said = MR8(msg + 2); g_away = MR8(msg + 3); g_said_at = MR32(SIMTICK); return; }
    int i = -1;
    if ((who & 0xC0) == 0xC0){                                          /* a state packet (the game drops it: no such slot) */
        i = idx_of_slot(who & 0x3F);
        const uint32_t car = car_at(i);
        static unsigned n;
        if (g_log && (n++ & 1023u) == 0) fprintf(stderr, "[netrace] state packet %u: slot %d = car %d, result %d, status %d\n", n, who & 0x3F, i, (int)MR32(msg + 8), MR8(msg + 20));
        if (!car || i == own() || (!(MR32(car + 0x52C) & F_HUMAN) && pu_net_driving())) return;
        Res *r = &g_res[i];
        r->state_at = MR32(SIMTICK); r->state_b50 = MR8(msg + 20);
        const int v = (int)MR32(msg + 8);
        if (v >= 0){ r->progress = rf(msg + 12); set_result(i, v, "its owner"); }
        pur_rules_state_set(i, g_mem + msg);
        r->slice = (MR8(msg + 21) | MR8(msg + 22) << 8) - 1; r->slice_at = MR32(SIMTICK) + 1u;
        return;
    }
    const uint8_t flags = MR8(msg + 2);
    if (who & 0x80){ i = who & 0x7F; if (!(flags & 4)) return; }
    else { i = idx_of_slot(who); if (!(flags & 2)) return; }
    if (i < 0 || i >= CARS_MAX) return;
    const uint8_t s = MR8(msg + 3);
    g_res[i].slip_f = (s >> 4) / 15.0f; g_res[i].slip_r = (s & 15) / 15.0f; g_res[i].slip_at = MR32(SIMTICK) + 1u;
}

/* a remote car's wheels slip as its owner says: before the skid sound of the tick (its own physics has just written its numbers) and
 * after the step (the smoke and the spray, drawn from the same place) */
static void slips(uint32_t car, int i){
    if (!g_slip || i < 0 || i >= CARS_MAX) return;
    const Res *r = &g_res[i];
    const int fresh = r->slip_at && MR32(SIMTICK) - (r->slip_at - 1u) < 64u;
    const float f = fresh ? r->slip_f : 0.0f, b = fresh ? r->slip_r : 0.0f;
    wf(car + 0x870, f); wf(car + 0x934, f); wf(car + 0x9F8, b); wf(car + 0xABC, b);
}
/* hook 0041041E: a car's turn after the physics of the tick, just before its skid sound (0040FFF0 -> 0040FBC0) */
void pu_netrace_skid(uint32_t car){ if (g_run && car_ok(car) && MR32(car + 0xDAC)) slips(car, (int)MR32(car + 0x520u)); }
static void all_slips(void){
    const int n = (int)MR32(CARS_N_CARS);
    for (int i = 0; i < n && i < CARS_MAX; i++){ const uint32_t car = car_at(i); if (car && MR32(car + 0xDAC)) slips(car, i); }
}

/* 0049B9C8 (pu_pur.c sub_00490140): the physics tick is about to pull a remote car to its place (004A0A40), when pulled is
 * set.  First it moves on by itself, with the speed of the last packet turned as 004A0A40 turns it, less what its own
 * physics moved it */
void pu_netrace_remote(uint32_t car, int pulled){
    if (!g_run || !car_ok(car)) return;
    if (g_smooth <= 0 || !pulled || MR32(car + 0x70) || !MR32(car + 0x3C)) return;
    const int dt = (int)(MR32(SIMTICK) - MR32(car + 0x3C));
    if (dt < -64 || dt > 128) return;
    const float vx = rs(car + 0x4A) * 0.01f, vy = rs(car + 0x4C) * 0.01f, vz = rs(car + 0x4E) * 0.01f;
    const float a = -(float)dt * rs(car + 0x40) * 0.001f / 64.0f, co = cosf(a), si = sinf(a);
    const float v[3] = { co * vx - si * vz, vy, co * vz + si * vx };
    for (uint32_t k = 0; k < 3u; k++) wf(car + 0x330 + 4u * k, rf(car + 0x330 + 4u * k) + (v[k] - rf(car + 0x33C + 4u * k)) / 64.0f);
}

/* ---- a race begins, a driver leaves ---- */
int pur_net_take_over(void);
static void take_over(void){
    /* the bots of a race without police keep their own AI on every PC and are only corrected by the packets (004A0A40): from
     * now on they are not.  In a hot pursuit they are remote cars: runtime/ext/pur_net_pursuit.cpp makes them the AI's again */
    int bots = pur_net_take_over();
    const int n = (int)MR32(CARS_N_CARS);
    for (int i = 0; i < n && i < CARS_MAX; i++){
        const uint32_t car = car_at(i);
        if (!car || (MR32(car + 0x52C) & (F_HUMAN | F_COP)) || !MR32(car + 0xDAC)) continue;
        MR32(car + 0xDAC) = 0; MR32(car + 0x3C) = 0; MR32(car + 0x70) = 0; MR32(car + 0xDA8) = 0;
        bots++;
    }
    fprintf(stderr, "[netrace] this game drives the bots and the police now: %d cars (tick %u)\n", bots, MR32(SIMTICK));
}
static void clear(void){
    memset(g_res, 0, sizeof g_res);
    for (int i = 0; i < CARS_MAX; i++){ g_res[i].slot = -1; g_res[i].last48 = -1; g_res[i].value = -1; }
    g_own_sent = g_own_end = 0; g_state_n = 0; g_said = -1; g_away = 0;
}
static void start(void){ clear(); g_run = 1; }
/* the network race build (pu_net.c, 0048D6A0): whatever the last race left is gone.  The results too: the race loop asks for the own
 * place on its first frame, before the first step (00415CF6), and opened the last race's summary over the new one */
void pu_netrace_build(void){ config(); clear(); g_run = 0; g_last = ~0u; g_driver = -1; }

/* a car state just built (004A0110) for own_state_again belongs to the step before the clock's.  (Turning the clock itself back for
 * that time looked like a new race to the network thread, when it got its turn just then) */
static int g_behind;
void pu_net_stamp(uint32_t state){ if (g_behind) MR32(state + 4u) -= 1u; }
static void own_state_again(CPU *c){                  /* the state the game sent four steps ago, once more: 16 a second */
    const uint32_t k = comms(), tick = MR32(SIMTICK);
    const int me = own();
    const uint32_t car = car_at(me);
    if (g_rate != 16 || !k || !car || ((tick - 1u) & 7u) != 3u) return;
    if (!g_buf) g_buf = gheap_alloc(1, 0x28, 1);
    memset(g_mem + g_buf, 0, 0x28);
    MR8(g_buf) = 0xBE; MR8(g_buf + 1) = (uint8_t)MR32(k + 0xDC);
    g_behind = 1;                                     /* 0048EDF0 runs before the step's tick is counted */
    { const uint32_t a[2] = { g_buf + 4, car }; pu_guest_call(c, 0x004A0110u, 0, a, 2); }
    pu_net_stamp(g_buf + 4);
    { const uint32_t a[3] = { MR32(MR32(k + 8) + 4), g_buf, 0x28 }; pu_guest_call(c, 0x0055D4D0u, 0, a, 3); }
    g_behind = 0;
}

/* A player who left the race, or is back in the menu after the own end: nobody moves the car any more, it stood on the road for the
 * others to run into.  It blinks like a respawned one for 3 s, without collisions (pu_ghost.c), then it is off the road the way the
 * game takes its traffic off (+7F = 0: no picture, no sound, no mark on the map, and the AI does not steer round it) */
#define GONE_TICKS 192u
int pu_netrace_gone(uint32_t car){
    if (!g_run || !car) return 0;
    for (int i = 0; i < CARS_MAX; i++) if (g_res[i].gone && car_at(i) == car) return 1;
    /* CONN: a player nobody hears of is a ghost: nobody runs into a car that is not where it seems to be */
    if (g_away && MR32(SIMTICK) - g_said_at < 128u)
        for (int i = 0; i < CARS_MAX; i++) if (g_res[i].member && g_res[i].slot >= 0 && g_res[i].slot < 8 && (g_away >> g_res[i].slot & 1u) && i != own() && car_at(i) == car) return 1;
    return 0;
}
static void cars_of_the_gone(uint32_t tick, int me){
    for (int i = 0; i < CARS_MAX; i++){
        Res *r = &g_res[i];
        const uint32_t car = r->member && !r->in && i != me ? car_at(i) : 0;
        if (!car || !(MR32(car + 0x52C) & F_HUMAN)) continue;
        if (!r->gone){
            r->gone = tick | 1u;
            fprintf(stderr, "[netrace] car %d '%.24s': its player is gone, off the road in 3 s (tick %u)\n", i, name_of(i), tick);
        }
        if (tick - (r->gone & ~1u) >= GONE_TICKS && MR8(car + 0x7Fu)) MR8(car + 0x7Fu) = 0;
    }
}

/* ---- the time this PC lost (a page in the background, a stall, a simulation too slow) ----
 * An online race runs on the server's clock (004A45D0: the ticks due follow the time since C5).  What a PC missed was simulated later: up to
 * a second of it in one frame, the rest at 1.2 x speed, and so long the others' packets were too far apart to move its cars (+70).  Now what
 * is more than a second behind is left out: the clock goes on to where the others are, the car goes on from where it was.
 * Called before a step (00414FF0), on the main thread. */
#define LOOP_TICK 0x00606AA0u      /* the race loop's next step, of the due ones */
#define DUE_TICKS 0x006559F8u
#define PASS_DUE  0x00606A9Cu      /* the last step of this pass, taken when it began */
#define LATE_MAX  64               /* ticks: a second is still simulated at once (the user's choice of 0.5 or 1 s, 2026-12-25) */
#define AHEAD_MAX 16
uint32_t host_ms(void);
void pu_netrace_late(void){
    static int on = -1;
    if (on < 0){ const char *e = getenv("CLK_SKIP"); on = !(e && *e == '0'); }       /* ?env=CLK_SKIP=0 (tests): as before */
    const uint32_t tick = MR32(SIMTICK), k = comms();
    if (!on || !g_run || !k || !pu_netrace_on() || tick < GREEN + 64u) return;
    const uint32_t clk = MR32(k + 0x18u);
    /* what the clock is still behind the server's, 1/128 s, which it would make up at 1.2 x speed */
    const int behind = clk ? (int)((host_ms() + MR32(clk) - MR32(k + 0x15Cu)) * 128u - MR32(0x00655A00u)) / 1000 : 0;
    int skip = 0;
    if (behind / 2 > LATE_MAX && behind < 128 * 3600){
        skip = behind / 2;
        MR32(0x00655A00u) += (uint32_t)skip * 2000u;
        MR32(DUE_TICKS) += (uint32_t)skip; MR32(0x006559ECu) += (uint32_t)skip;
    }
    /* the timer makes up its missed second of callbacks right after (pu_ext.c), and 004A45D0 leaves out only every fifth of them: what is due
     * ahead of the server's clock is taken back, as far as it is not simulated yet */
    else if (behind / 2 < -AHEAD_MAX){
        const int open = (int)(MR32(DUE_TICKS) - 1u - MR32(LOOP_TICK)), n = -behind / 2 < open ? -behind / 2 : open;
        if (n > 0){
            MR32(0x00655A00u) -= (uint32_t)n * 2000u;
            MR32(DUE_TICKS) -= (uint32_t)n; MR32(0x006559ECu) -= (uint32_t)n;
            if ((int)(MR32(PASS_DUE) - (MR32(DUE_TICKS) - 1u)) > 0) MR32(PASS_DUE) = MR32(DUE_TICKS) - 1u;
            fprintf(stderr, "[netrace] %d ticks due ahead of the server's clock taken back (tick %u)\n", n, tick);
        }
    }
    const int late = (int)(MR32(DUE_TICKS) - 1u - MR32(LOOP_TICK));
    if (late <= LATE_MAX) return;
    const uint32_t j = (uint32_t)(late - 2) & ~7u;
    MR32(LOOP_TICK) += j; MR32(SIMTICK) = tick + j;
    fprintf(stderr, "[netrace] this game was %.1f s behind: left out (tick %u -> %u)\n", late / 64.0, tick, tick + j);
}

/* Two roads side by side (a fork): the game looks for a car's slice from its last one, so a car put to its place by packets can be on
 * the other road's slices here, to the end of the race: a wrong place on the board, no finish, and when this game takes the bot over
 * the car jumps to that slice.  The owner's slice comes with the state packet: a car whose own is far from it in two packets
 * running takes it, if the car does stand there (a car that is only late by a long gap in the packets keeps its own) */
static float slice_far(uint32_t car, int slice){   /* metres (x + z) from the car to the middle of that slice */
    const uint32_t p = MR32(MR32(0x00628BC0u) + 0xCu) + (uint32_t)slice * 0x50u + 4u;
    const float x = rf(car + 0x330) - rf(p), z = rf(car + 0x338) - rf(p + 8);
    return (x < 0 ? -x : x) + (z < 0 ? -z : z);
}
static void other_road(uint32_t tick, int me){
    const uint32_t road = MR32(0x00628BC0u);
    const int slices = road ? (int)MR32(road) : 0;
    for (int i = 0; i < CARS_MAX; i++){
        Res *r = &g_res[i];
        const uint32_t car = r->member && i != me ? car_at(i) : 0;
        if (!car || !r->slice_at || (!(MR32(car + 0x52C) & F_HUMAN) && pu_net_driving())) continue;
        r->slice_at = 0;
        int d = abs(r->slice - (int)rs(car + 8));
        if (d > slices / 2) d = slices - d;
        if (r->slice < 0 || r->slice >= slices || d <= 12 ||
            slice_far(car, r->slice) >= slice_far(car, rs(car + 8))){ r->slice_n = 0; continue; }   /* only late, not on the other road */
        if (++r->slice_n < 2) continue;
        fprintf(stderr, "[netrace] car %d is on the other road: slice %d -> %d (tick %u)\n", i, rs(car + 8), r->slice, tick);
        MR16(car + 8) = (uint16_t)r->slice; r->slice_n = 0;
    }
}
/* after every sim step (00414FF0, pu_ext.c) */
void pur_net_late(CPU *c);
void pu_netrace_step(CPU *c){
    if (!pu_netrace_on()){ g_run = 0; return; }
    config();
    pur_net_late(c);                                  /* the police and the bots whose first packets came during the step */
    const uint32_t tick = MR32(SIMTICK), eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    if (!g_run || tick < g_last) start();
    g_last = tick;

    Member m[16];
    const int n = members(m, 16), me = own();
    int seen[CARS_MAX] = { 0 };
    for (int k = 0; k < n; k++){
        const int i = m[k].idx;
        const uint32_t car = car_at(i);
        if (!car) continue;
        Res *r = &g_res[i];
        const int first = !r->member;
        r->member = 1; r->slot = m[k].slot; r->in = m[k].in; seen[i] = 1;
        if (first && g_log && i == 0) fprintf(stderr, "[netrace] settings: mode %u, laps %u, damage %u, traffic %u\n", MR32(0x00657408u), MR32(0x006573F0u), MR32(0x00657A2Cu), MR32(0x00657418u));
        if (first && g_log) fprintf(stderr, "[netrace] car %d is slot %d '%.24s'\n", i, r->slot, name_of(i));
        const int t48 = (int)MR32(m[k].pl + 0x48), t50 = (int)MR32(m[k].pl + 0x50);
        if (t48 != r->last48 || first){ r->last48 = t48; r->heard = tick; }
        if (t50 >= 0 && i != me) set_result(i, t50, "finish message");
        if (!r->in) set_result(i, T_OUT + 0xFFFFF - (int)(tick & 0xFFFFF), "left the race");
    }
    for (int i = 0; i < CARS_MAX; i++)
        if (g_res[i].member && !seen[i]){ g_res[i].in = 0; set_result(i, T_OUT + 0xFFFFF - (int)(tick & 0xFFFFF), "left the game"); }

    /* the driver; the first one of a race has every car as it is */
    const int was = g_driver, now = find_driver();
    if (now != was){
        const int mine = (int)MR32(comms() + 0xDC) == now;
        g_driver = now;
        if (was >= 0){ fprintf(stderr, "[netrace] slot %d left the race or is away: slot %d drives the bots and the police\n", was, now); if (mine) take_over(); }
        else if (g_log) fprintf(stderr, "[netrace] slot %d drives the bots and the police\n", now);
    }

    /* the results this game judges: its own car and the cars it drives */
    const int driving = pu_net_driving();
    for (int i = 0; i < CARS_MAX; i++){
        Res *r = &g_res[i];
        const uint32_t car = r->member ? car_at(i) : 0;
        if (!car) continue;
        const uint32_t fl = MR32(car + 0x52C);
        const int b50 = (int)MR32(car + 0xB50);
        if (i == me || (driving && !(fl & F_HUMAN))){
            if (r->kind != NR_RACING || !b50 || (fl & F_HCOP) || MR32(DERBY)) continue;
            const int t = (int)MR32(car + 0xB14) - GREEN;
            if (b50 == 2 && t > 0) set_result(i, t, i == me ? "own finish" : "a bot's finish");
            else if (i == me) pu_netrace_end(NR_OUT);
            else set_result(i, (pur_rules_arrested(i) ? T_ARRESTED : T_OUT) + 0xFFFFF - (int)(tick & 0xFFFFF), "a bot");
        } else if (r->kind == NR_FINISHED){                                    /* on every PC the owner's own time */
            MR32(car + 0xB50) = 2; MR32(car + 0xB14) = (uint32_t)(r->value + GREEN); MR32(car + 0xB24) = (uint32_t)r->value;
        } else if (r->kind == NR_ARRESTED || r->kind == NR_OUT){
            if (!b50){ MR32(car + 0xB50) = 3; MR32(car + 0xB14) = 0; MR32(car + 0xB24) = 99999; }
        } else if (b50 && !(fl & F_HCOP) && r->state_at && !r->state_b50 && tick - r->state_at < 64u && tick - MR32(car + 0xB14) > 128u){
            /* out here (its packets did not come for a while: 00416310), but its owner still races */
            MR32(car + 0xB50) = 0; MR32(car + 0xB14) = 0; MR32(car + 0xB24) = 0;
            fprintf(stderr, "[netrace] car %d '%.24s' races on: its owner says so (it was %u here, tick %u)\n", i, name_of(i), b50, tick);
        }
    }
    /* a finish the game sends no message for: "24 hours", where the time is up for everybody at once (pu_lemans.c) */
    if (me >= 0 && g_res[me].kind == NR_FINISHED && !g_own_sent){
        g_own_sent = 1;
        if (!MR8(comms() + 0xBD)){
            const uint32_t a[2] = { (uint32_t)g_res[me].value, 0xFFFFFFFFu };
            pu_guest_call(c, 0x0048DA60u, 0, a, 2);
        }
    }
    other_road(tick, me);
    cars_of_the_gone(tick, me);
    all_slips();
    own_state_again(c);
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
