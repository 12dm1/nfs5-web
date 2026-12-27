/* nfs5-web ON1: PvE bots of a network race (port of the PC wrapper's net_sync_probe.cpp "PvE bots" and race_modes.cpp
 * "keep the car the server picked for a slot").  Overrides of lifted functions: gen.sh OVERRIDE=...
 *
 * A bot is a member of the game that no client speaks for: the server (web/online/netgather.mjs) invents it.  One player's
 * game, the driver (the creator; when it leaves the next player: runtime/pu_netrace.c), runs it with its own AI and, after
 * each of its own car-state packets (BE, 0x28 bytes, 0055D4D0), sends one more for every bot.  Every client applies them
 * through the full car array (patches/exe_v35.txt 0048F665).
 * The server announces a bot's car with records 0x226 (car id) and 0x225 (colour); the network race build (004B4E32)
 * replays the frontend's own setup over carInfo and loses them, so they are kept per slot and written back after it. */
#include "cpu.h"
#include "pu_cars.h"
#include "pu_netrace.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

uint32_t call_guest(CPU *c, uint32_t fn, int nargs, const uint32_t *args);
uint32_t gheap_alloc(int heap, uint32_t n, int zero);
void sub_0055d4d0_orig(CPU *);
void sub_004a0df0_orig(CPU *);
void sub_004b4b80_orig(CPU *);
void sub_0048d6a0_orig(CPU *);
void pur_net_build(CPU *c); void pur_net_send(CPU *c, uint32_t link); void pur_net_fed(CPU *c, uint32_t car);   /* PUR-W, pu_pur.c */
void pur_net_flags(CPU *c, uint32_t buf);
void pu_ghost_mark(uint32_t buf, uint32_t car);                  /* GHOST1, pu_ghost.c */
void pu_netrace_send(CPU *c, uint32_t link);                     /* HPNET1, pu_netrace.c */
void pu_netrace_build(void);
int pur_net_bot_block(uint32_t ci, int car_id, uint32_t colour, const char *name); /* HPNET1, ext/pur_net_pursuit.cpp */

#define COMMS     0x00628C70u
#define CARS      CARS_L_CARS      /* CARS1: moved (pu_cars.h) */
#define MYCAR     0x0065741Cu
#define SIMTICK   0x00606AC4u
#define CARINFO   CARS_INFO        /* CARS1: moved */
#define CI_STRIDE 0x580u
#define BUILD_CAR_STATE 0x004A0110u
#define SEND      0x0055D4D0u
#define FIND_CAR  0x004F4360u
#define CATALOGUE 0x006919E8u
#define HUMAN     4u                      /* car +52C: a player's car */

static uint32_t g_packets, g_pkt;
static int g_in_send;

/* LAMP-NET (user 2026-12-10): headlights, turn signals and hazards of the other players' cars.  The car state packet
 * (004A0110) carries the car's raw input byte (car+D8A: bit 0 handbrake, bit 1 horn, bits 3..7 the event of that input
 * frame) and a remote car (car+DAC) takes only the handbrake and the horn from it (004991E0 via car+3B), so the horn
 * reaches the others but a lamp switch, an event of one input frame, never does.  So every BE car state this game
 * sends carries the car's lamp bits (car+D87 & 1F: 03 headlights, 04, 08 / 10 the turn signals, both = hazards) in
 * bits 3..7 of that byte with bit 2 as the mark, and a received one with the mark sets them on the remote car; the
 * renderer (00439360) draws every car's lamps from car+D87.  Packets of the PC game (no mark) stay as they were. */
#define LAMP_BITS 0x1Fu
#define LAMP_MARK 0x04u
static void lamps_put(uint32_t state, uint32_t car){                 /* state = the car state (packet + 4) */
    if (!car) return;
    MR8(state + 3) = (uint8_t)((MR8(state + 3) & 3u) | LAMP_MARK | ((MR8(car + 0xD87) & LAMP_BITS) << 3));
}
static void lamps_take(uint32_t car, uint8_t b){
    if (!(b & LAMP_MARK)) return;
    const uint8_t was = MR8(car + 0xD87), want = (uint8_t)((was & ~LAMP_BITS) | (b >> 3));
    if (want == was) return;
    /* the blinker phases as the switch events set them (004991E0 cases 10..12) */
    if ((want & 0x08) && !(was & 0x08)) MR8(car + 0x1230) |= 0x80;
    if ((want & 0x10) && !(was & 0x10)) MR8(car + 0x1232) |= 0x80;
    if (!(want & 0x08)) MR16(car + 0x1230) = 0;
    if (!(want & 0x10)) MR16(car + 0x1232) = 0;
    MR8(car + 0xD87) = want;
}

/* 0055D4D0(link, buf, len): send on a link, unreliable, cdecl */
void sub_0055d4d0(CPU *restrict c){
    const uint32_t link = MR32(c->esp + 4), buf = MR32(c->esp + 8), len = MR32(c->esp + 12);
    if (!g_in_send && len == 0x28 && buf && MR8(buf) == 0xBE){
        const uint32_t k = MR32(COMMS), mine = MR32(MYCAR);
        const int own = k && MR8(buf + 1) == (uint8_t)MR32(k + 0xDC) && mine < CARS_MAX;
        if (own) MR8(buf + 2) = MR8(buf + 3) = 0;                /* GHOST1: the stock code leaves header bytes 2..3 unset */
        pur_net_flags(c, buf);                                   /* PUR-W: a player cop's siren */
        if (own){
            lamps_put(buf + 4, MR32(CARS + 4u * mine));          /* LAMP-NET: the own car's lamps */
            pu_ghost_mark(buf, MR32(CARS + 4u * mine));          /* GHOST1 (runtime/pu_ghost.c): a respawned car is a ghost */
            pu_netrace_mark(buf, MR32(CARS + 4u * mine), 0);     /* HPNET1: how much its wheels slip */
        }
    }
    sub_0055d4d0_orig(c);
    if (g_in_send || len != 0x28 || !buf || MR8(buf) != 0xBE) return;
    const uint32_t eax = c->eax, comms = MR32(COMMS), mine = MR32(MYCAR);
    pur_net_send(c, link);                                       /* PUR-W: the driver's police in an online hot pursuit */
    if (!g_pkt) g_pkt = gheap_alloc(1, 0x28, 1);
    const uint32_t head = comms && pu_net_driving() ? MR32(comms + 0x260) : 0;   /* the member list, node+8 = player */
    g_in_send = 1;
    int n = 0;
    for (uint32_t node = head ? MR32(head) : 0; node && node != head && n < 16; node = MR32(node), n++){
        const uint32_t pl = MR32(node + 8);
        if (!pl) continue;
        const int slot = (int)MR32(pl + 0x40), idx = (int)MR32(pl + 0x4C);
        if (idx < 0 || idx > 8 || (uint32_t)idx == mine || slot < 0 || slot > 7) continue;
        const uint32_t car = MR32(CARS + 4u * (uint32_t)idx);
        if (!car || (MR32(car + 0x52Cu) & HUMAN)) continue;      /* a player speaks for it */
        memset(g_mem + g_pkt, 0, 0x28);
        MR8(g_pkt) = 0xBE; MR8(g_pkt + 1) = (uint8_t)slot;
        { const uint32_t a[2] = { g_pkt + 4, car }; call_guest(c, BUILD_CAR_STATE, 2, a); }
        pu_net_stamp(g_pkt + 4);
        lamps_put(g_pkt + 4, car);                               /* LAMP-NET: a bot's lamps (night races) */
        pu_ghost_mark(g_pkt, car);                               /* GHOST1 */
        pu_netrace_mark(g_pkt, car, 0);
        { const uint32_t a[3] = { link, g_pkt, 0x28 }; call_guest(c, SEND, 3, a); }
        if ((g_packets++ & 4095) == 0) fprintf(stderr, "[bots] %u car state packets sent (slot %d)\n", g_packets, slot);
    }
    pu_netrace_send(c, link);                                    /* HPNET1: results and the pursuit's state */
    g_in_send = 0;
    c->eax = eax;
}

/* ---- the send buffers (HPNET1) ----
 * A socket object of the game (00587660) has 8 buffers for the datagrams that wait for its send thread; one more in the same go
 * is dropped, and nobody looks at the answer (00587950 returns 0).  The game that drives an online hot pursuit sends 13 to 20
 * in one go, eight times a second: its own car, five police cars, the bots, the race's state.  So the last bots never came
 * (one stood 130 slices from its place on the other PC), and neither did the results.  A socket gets 40 more at its first send:
 * a buffer is [next, .. the address] +18 broadcast +1C -> the type byte (+28) +20 -> the data (+29) +24 the length, 144h bytes. */
#define SEND_FREE  0x8Cu                  /* the socket's list of free send buffers */
#define SEND_GROWN 0x2Bu                  /* a byte of the socket object the game leaves 0 */
#define SEND_MORE  40u
#define SEND_BUF   0x144u
void gheap_free(int heap, uint32_t p);
void sub_00587950_orig(CPU *); void sub_00587860_orig(CPU *);
static struct { uint32_t sock, block; } g_more[16];
void sub_00587950(CPU *restrict c){                               /* (socket, address, type, data, length), cdecl */
    const uint32_t sock = MR32(c->esp + 4), len = MR32(c->esp + 20);
    /* CONN: a link nothing comes on for 15 s was closed (0048FF09: the rate * 15): the player was out of the race although the
     * server kept the place.  Now LINK_S, longer than the server's patience (netgather.mjs PATIENCE); a player whose place is gone
     * hears it at once from the server ('K') */
    { const uint32_t hz = MR32(0x005DEB48u); static int link_s; if (!link_s){ const char *e = getenv("LINK_S"); link_s = e ? atoi(e) : 100; }
      if (hz) MR32(0x005DF6A8u) = hz * (uint32_t)link_s;
      MR32(0x005E1A04u) = 10u * (uint32_t)link_s; }      /* the same for the server's keepalive '*': 45 s, counted in 0.1 s (00587D01) */
    if (sock && !MR8(sock + SEND_GROWN)){
        MR8(sock + SEND_GROWN) = 1;
        int k = 0;
        while (k < 16 && g_more[k].sock) k++;
        const uint32_t block = k < 16 ? gheap_alloc(1, SEND_MORE * SEND_BUF, 1) : 0;
        if (block){
            g_more[k].sock = sock; g_more[k].block = block;
            for (uint32_t i = 0; i < SEND_MORE; i++){
                const uint32_t b = block + i * SEND_BUF, a[2] = { sock + SEND_FREE, b };
                MR32(b + 0x1C) = b + 0x28; MR32(b + 0x20) = b + 0x29;
                call_guest(c, 0x005806E0u, 2, a);
            }
        }
    }
    sub_00587950_orig(c);
    static uint32_t lost;                                         /* (an empty datagram is answered with 0 too) */
    if (!c->eax && len && (lost++ & 255u) == 0) fprintf(stderr, "[net] %u datagrams dropped: the send buffers are all in use\n", lost);
}
void sub_00587860(CPU *restrict c){                               /* (socket): closes it */
    const uint32_t sock = MR32(c->esp + 4);
    sub_00587860_orig(c);
    for (int k = 0; k < 16; k++) if (sock && g_more[k].sock == sock){ gheap_free(1, g_more[k].block); g_more[k].sock = g_more[k].block = 0; }
}

/* a car state from nowhere (HPNET1): the game would look for the road from there for ever (004A0CC7) */
static int place_ok(uint32_t state){
    static uint32_t n;
    for (uint32_t i = 0; i < 3u; i++){
        float v; memcpy(&v, g_mem + state + 0x18u + 4u * i, 4);
        if (v > -30000.0f && v < 30000.0f) continue;
        if ((n++ & 255u) == 0) fprintf(stderr, "[net] a car state from nowhere is dropped (%u)\n", n);
        return 0;
    }
    return 1;
}

/* 004A0DF0(car, packet): apply a received car state, cdecl.  A packet for a car this client has not built yet would
 * read car+3C */
void sub_004a0df0(CPU *restrict c){
    const uint32_t car = MR32(c->esp + 4);
    if (!car){ POP32(c->eip); return; }
    /* a bot this game drives: a late packet of the driver before it (HPNET1) */
    if (pu_net_driving() && !(MR32(car + 0x52Cu) & HUMAN)){ POP32(c->eip); return; }
    const uint32_t pkt = MR32(c->esp + 8);
    if (pkt && !place_ok(pkt)){ POP32(c->eip); return; }
    pur_net_fed(c, car);                                         /* PUR-W: a host bot on a client: remote */
    static int lost_fix = -1;
    if (lost_fix < 0){ const char *e = getenv("NET_LOST"); lost_fix = !(e && *e == '0'); }
    if (lost_fix) MR32(car + 0x64) = 0;                          /* QUALITY-1: not "lost" after five states 1 s old: see below */
    sub_004a0df0_orig(c);
    /* QUALITY-1: the stock code calls a car lost (+70: its own AI drives it, with no regard to the packets) at one state older than 2 s,
     * or five older than 1 s, and takes it back only after nine states in a row that are at most 0.5 s old.  After a stall the old
     * states arrive in one go and set it, and with a line over 0.5 s (or a clock that far off) it stays so while newer states arrive:
     * measured 23 s, 190 m from its place.  A state at most 2 s old is better than no state: the car is back at once. */
    if (lost_fix && pkt && MR32(car + 0x70) && MR32(car + 0x3C) == MR32(pkt + 4)){
        const int lag = (int)(MR32(SIMTICK) - MR32(car + 0x3C));
        if (lag <= 128 && lag >= -128){ MR32(car + 0x70) = 0; MR32(car + 0x60) = 9; }
    }
    /* LAMP-NET: the lamps of a remote car, from a packet the stock code took (not an older one) */
    if (pkt && MR32(0x00657404u) && MR32(car + 0xDAC) && MR32(car + 0x3C) == MR32(pkt + 4)) lamps_take(car, MR8(pkt + 3));
}

/* ---- the server's car per slot ----
 * A bot's setup block holds what this PC's own frontend left there: an opponent of the last single player race, with the
 * server's car id, model and one colour written over it: no name, no parts, the paint of one pure colour everywhere
 * (HPNET1, user 2026-12-25: "the bots are painted strangely").  Now the whole block is made from the car's record, as the
 * race setup of a single player opponent is (004EEDA0), the same on every PC: pur_net_bot_block. */
static int g_slot_car[8], g_slot_colour[8];
static uint32_t g_built;                  /* the car indices a player sent a block for at the race build (its .sim name) */
/* The "Gulliver" cheat (car info +518h .TINYCAR, setup record 24Fh): sent only by the player who typed it, never as 0.  This PC's own
 * list is applied by slot first (004B4DFE), and where the own slot is not the own car index (a player left the room) the small car
 * of the cheat stayed on the block of whoever has that index: another player's car was small on this PC only (2026-12-27). */
#define CI_TINY 0x518u
static uint32_t g_tiny;                   /* the car indices whose player sent .TINYCAR at the race build */

/* 004B4B80(record): apply a received setup record [id][slot][value], cdecl */
void sub_004b4b80(CPU *restrict c){
    const uint32_t rec = MR32(c->esp + 4), from = MR32(c->esp);
    sub_004b4b80_orig(c);
    const uint32_t comms = MR32(COMMS);
    if (!rec) return;
    const uint32_t id = MR32(rec), slot = MR32(rec + 4), v = MR32(rec + 8);
    if (id == 0x1Fu && comms && MR8(comms + 0xBC)){ void pu_daytime_record(uint32_t); pu_daytime_record(slot); return; }   /* TOD1: [id][row] */
    if (slot >= 8) return;
    /* the race build: every player sends its car again with its dense race index in the slot field.  (The build itself applies this
     * PC's own list first, 004B4DFE, with the opponents of the last single player race in it: those are nobody's cars here.) */
    if (comms && !MR8(comms + 0xBC)){
        if (from == 0x0048F9BDu){ if (id == 0x13Eu) g_built |= 1u << slot; if (id == 0x24Fu && v) g_tiny |= 1u << slot; }
        return;
    }
    g_built = g_tiny = 0;
    if (id == 0x225) g_slot_colour[slot] = (int)v;
    if (id == 0x226) g_slot_car[slot] = (int)v;
}

/* 0048D6A0: called by the network race build at 004B5051, after the frontend's setup replay */
void sub_0048d6a0(CPU *restrict c){
    const uint32_t ret = MR32(c->esp);
    sub_0048d6a0_orig(c);
    if (ret != 0x004B5056u) return;
    pu_netrace_build();
    const uint32_t comms = MR32(COMMS), head = comms ? MR32(comms + 0x260) : 0;
    int n = 0, own = -1;
    for (uint32_t p = head ? MR32(head) : 0; p && p != head && n < 16; p = MR32(p), n++){
        const uint32_t pl = MR32(p + 8);
        const int slot = pl ? (int)MR32(pl + 0x40) : -1, d = pl ? (int)MR32(pl + 0x4C) : -1;
        if (slot < 0 || slot > 7 || d < 0 || d > 7) continue;
        if (slot == (int)MR32(comms + 0xDC)) own = d;
        const uint32_t ci = CARINFO + (uint32_t)d * CI_STRIDE;
        /* nobody sent this one: a bot, the server's car (the block there is another car's: this PC's own one when the bot's
         * index is the slot of this player) */
        if (slot != (int)MR32(comms + 0xDC) && !(g_built >> d & 1u) && g_slot_car[slot] &&
            pur_net_bot_block(ci, g_slot_car[slot], (uint32_t)g_slot_colour[slot], (const char *)g_mem + pl))
            fprintf(stderr, "[bots] slot %d (car index %d) -> car %d (%s) colour %08X\n", slot, d, g_slot_car[slot],
                    (const char *)g_mem + ci + 0x228, MR32(ci + 0x10));
        /* the name over the car, on the board and in the results is the one of the lobby (it was the single player
         * profile's, or a random opponent's) */
        snprintf((char *)g_mem + ci + 0x17C, 25, "%s", (const char *)g_mem + pl);
    }
    /* a small car is only the one whose player typed the cheat */
    for (int i = 0; own >= 0 && i < CARS_MAX; i++)
        if (i != own) MR32(CARINFO + (uint32_t)i * CI_STRIDE + CI_TINY) = i < 8 ? g_tiny >> i & 1u : 0u;
    g_built = g_tiny = 0;
    pur_net_build(c);                                            /* PUR-W: the cops of an online hot pursuit */
}
