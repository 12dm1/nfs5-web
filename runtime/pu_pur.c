/* PUR-W: the PC mod's Hot Pursuit (cop AI, rules, sirens, light bars, HUD, radio, the menu entry) in the browser.
 * The PC sources live in runtime/ext/pur_*.cpp (docs/tasks/PUR-W-web-pursuit.md); this file is their way into the lifted
 * game: the overrides that stand where the PC wrapper redirected a call or a vtable slot, the instruction hooks that stand
 * for its code byte patches, and the guest calls the C++ side makes (pur_call / pur_orig).
 *
 * A PC call redirect touched one call site; an override catches every caller, so each one asks the return address on
 * the guest stack (the lifted code pushes the real one) and runs the stock body for any other caller.
 * Wasm only: the C++ side reads game memory through plain pointers (g_mem is 0 there); the native build keeps the stock game. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "pu_cars.h"
#include "decls.h"
#include <math.h>

void dispatch_indirect(CPU *c, uint32_t target);
uint32_t gheap_alloc(int kind, uint32_t size, int zero);
#ifdef __wasm__
int host_vk_down(int vk);         /* runtime/web/input_web.c */
#endif

/* runtime/ext/pur_*.cpp */
void pur_init(void);
int pur_copai_on(void); void pur_copai_chase(uint32_t state);
int pur_copai_director_on(void); int pur_copai_spawn_pick(uint32_t A);
void pur_copai_spawn_place(int car, int slice, int dir, int dir2, int moving);
int pur_copai_lane_on(void); int pur_copai_lane_test(int car);
int pur_rules_on(void); void pur_rules_scheduler(void); int pur_rules_limit_on(void); float pur_rules_limit(void);
int pur_rules_detector_on(uint32_t vtable); void pur_rules_detector(uint32_t P);
int pur_fx_flag(int which); uint32_t pur_fx_bank_name(void); int pur_fx_siren_slot(void); int pur_fx_cops_wanted(void);
void pur_fx_update_lights(uint32_t self); void pur_fx_glow(uint32_t rec, int matrix, int a3, float intensity);
int pur_fx_cheat_race_type(int bit); int pur_fx_cheat_cops(int bit);
int pur_fx_track_rec(int mode, uint32_t a, uint32_t b, uint32_t c, uint32_t d); int pur_fx_cop_model(int id);
void pur_fx_records(uint32_t self); int pur_fx_car_inst(uint32_t self, const uint32_t *a);
void pur_fx_classify(int car); void pur_fx_player_audio(int k); void pur_fx_lap(int car);
void pur_fx_board_value(uint32_t self, const uint32_t *a); void pur_fx_hud_flush(void);
void pur_fx_load_banks(void); void pur_fx_siren_start(int ch, int super);
void pur_fx_siren_voice(int idx, int vol, int a3, int a4, int a5);
int pur_radio_on(void); void pur_radio_after_banks(void); void pur_radio_free_banks(void); void pur_radio_audio_update(void);
int pur_menu_on(void); void pur_menu_dispatch(uint32_t self, uint32_t cmd); void pur_menu_track_lists(void);
const char *pur_menu_string(uint32_t id);
void pur_net_after_build(void); void pur_net_host_send(uint32_t link); void pur_net_packet(uint32_t msg);
int pur_net_cop_fresh(int idx); void pur_net_fed_car(uint32_t car);
int pur_net_own_flags(void); void pur_cop_cars_add(void); int pur_cop_cars_installed(int id);
void sub_004f3e40_orig(CPU *); void sub_004f4450_orig(CPU *);

#define RETURN_NAME 0x006E2F00u      /* patches/exe_v35.txt: the screen the frontend reopens after a Quick Race */

/* One of each per guest thread.  The network thread comes in here too (0048F61E, 004A0DF0), and guest threads change places in
 * any guest loop (GUEST_BACKEDGE): with one CPU for all, the main thread, back from a guest call in the middle of the police AI,
 * went on with the network thread's registers and stack, and that thread, stopped in its walk over the players, read garbage
 * ("memory access out of bounds" in 0048F060 after 2-3 minutes of an online pursuit, HPNET1 2026-12-25) */
static _Thread_local CPU *g_pc;
static _Thread_local uint32_t g_esp;              /* the guest esp at the innermost override's entry */
static int g_on = -1;               /* -1: not started yet */

#ifdef __wasm__
int pur_key_down(int vk){ return host_vk_down(vk); }
#else
int pur_key_down(int vk){ (void)vk; return 0; }
#endif
uint32_t pur_esp(void){ return g_esp; }

/* every override and hook comes in here first: the CPU for the guest calls, the start-up on the first one */
static int enter(CPU *c){
    g_pc = c;
    if (g_on < 0){
        if (!MR8(RETURN_NAME)) memcpy(g_mem + RETURN_NAME, "quickrace", 10);
#ifdef __wasm__
        g_on = 1;
        pur_init();
#else
        g_on = 0;
#endif
    }
    return g_on;
}
int pur_enter(CPU *c){ return enter(c); }

/* ---- the C++ side's guest calls ---- */
static uint32_t call_with(CPU *c, void (*fn)(CPU *), uint32_t target, uint32_t ecx, const uint32_t *args, int n){
    const uint32_t sp = c->esp, keep = c->ecx;
    for (int i = n - 1; i >= 0; i--) PUSH32(args[i]);
    PUSH32(0);
    c->ecx = ecx;
    if (fn) fn(c); else dispatch_indirect(c, target);
    const uint32_t r = c->eax;
    c->esp = sp; c->ecx = keep;
    return r;
}
uint32_t pur_call(uint32_t fn, uint32_t ecx, const uint32_t *args, int n){
    return g_pc ? call_with(g_pc, NULL, fn, ecx, args, n) : 0;
}
float pur_call_f(uint32_t fn, uint32_t ecx, const uint32_t *args, int n){
    if (!g_pc) return 0.0f;
    CPU *c = g_pc;
    call_with(c, NULL, fn, ecx, args, n);
    const float r = (float)ST(0);
    FPOP();
    return r;
}
static void (*orig_of(uint32_t fn))(CPU *){
    switch (fn){
    case 0x0040CF70u: return sub_0040cf70_orig;
    case 0x00405440u: return sub_00405440_orig;
    case 0x00407890u: return sub_00407890_orig;
    case 0x00402790u: return sub_00402790_orig;
    case 0x00406720u: return sub_00406720_orig;
    case 0x0040AF60u: return sub_0040af60_orig;
    case 0x00403990u: return sub_00403990_orig;
    case 0x00439360u: return sub_00439360_orig;
    case 0x0043CDD0u: return sub_0043cdd0_orig;
    case 0x004D8790u: return sub_004d8790_orig;
    case 0x004FC0B0u: return sub_004fc0b0_orig;
    case 0x004F43A0u: return sub_004f43a0_orig;
    case 0x00433A20u: return sub_00433a20_orig;
    case 0x004EE3B0u: return sub_004ee3b0_orig;
    case 0x0040F160u: return sub_0040f160_orig;
    case 0x004A7660u: return sub_004a7660_orig;
    case 0x00416310u: return sub_00416310_orig;
    case 0x004312B0u: return sub_004312b0_orig;
    case 0x0041A330u: return sub_0041a330_orig;
    case 0x004A8CD0u: return sub_004a8cd0_orig;
    case 0x004AAE90u: return sub_004aae90_orig;
    case 0x004AAFB0u: return sub_004aafb0_orig;
    case 0x004B0D70u: return sub_004b0d70_orig;
    case 0x004A6B80u: return sub_004a6b80_orig;
    case 0x004A8120u: return sub_004a8120_orig;
    case 0x0050D6D0u: return sub_0050d6d0_orig;
    case 0x004FBC10u: return sub_004fbc10_orig;
    case 0x00490140u: return sub_00490140_orig;
    default: return NULL;
    }
}
uint32_t pur_orig(uint32_t fn, uint32_t ecx, const uint32_t *args, int n){
    if (!g_pc) return 0;
    void (*o)(CPU *) = orig_of(fn);
    if (!o){ fprintf(stderr, "[pur] no stock body for %08x\n", fn); return call_with(g_pc, NULL, fn, ecx, args, n); }
    return call_with(g_pc, o, fn, ecx, args, n);
}
float pur_orig_f(uint32_t fn, uint32_t ecx, const uint32_t *args, int n){
    if (!g_pc) return 0.0f;
    CPU *c = g_pc;
    pur_orig(fn, ecx, args, n);
    const float r = (float)ST(0);
    FPOP();
    return r;
}

/* ---- overrides ---- */
#define RET (MR32(c->esp))
#define ARG(i) (MR32(c->esp + 4u + 4u * (uint32_t)(i)))
#define ARGF(i) (*(float *)(g_mem + c->esp + 4u + 4u * (uint32_t)(i)))
/* the C++ hook runs with g_esp = this frame; the function returns as the stock one would (cdecl: ret, thiscall: ret 4n) */
#define IN() const uint32_t _esp0 = g_esp; g_esp = c->esp; g_pc = c
#define OUT(pop) do { g_esp = _esp0; g_pc = c; POP32(c->eip); c->esp += 4u * (pop); } while (0)

/* cop AI: the chase state's update (vtable 005B26C8 slot 0), fastcall(state) */
void sub_0040cf70(CPU *restrict c){
    if (!enter(c) || !pur_copai_on()){ sub_0040cf70_orig(c); return; }
    IN(); pur_copai_chase(c->ecx); OUT(0);
}
/* the spawn picker, fastcall(A) from 0040405E */
void sub_00405440(CPU *restrict c){
    if (RET != 0x00404063u || !enter(c) || !pur_copai_director_on()){ sub_00405440_orig(c); return; }
    IN(); const int r = pur_copai_spawn_pick(c->ecx); c->eax = (uint32_t)r; OUT(0);
}
/* the spawn placement, cdecl(car, slice, dir, dir2, moving) from 00404238 */
void sub_00407890(CPU *restrict c){
    if (RET != 0x0040423Du || !enter(c) || !pur_copai_director_on()){ sub_00407890_orig(c); return; }
    IN(); pur_copai_spawn_place((int)ARG(0), (int)ARG(1), (int)ARG(2), (int)ARG(3), (int)ARG(4)); OUT(0);
}
/* the puppet's lane test, cdecl(car) from 00402A72 */
void sub_00402790(CPU *restrict c){
    if (RET != 0x00402A77u || !enter(c) || !pur_copai_lane_on()){ sub_00402790_orig(c); return; }
    IN(); const int r = pur_copai_lane_test((int)ARG(0)); c->eax = (uint32_t)r; OUT(0);
}
/* rules: the AI scheduler, from the sim step at 004150A9 */
void sub_00406720(CPU *restrict c){
    if (RET != 0x004150AEu || !enter(c) || !pur_rules_on()){ sub_00406720_orig(c); return; }
    IN(); pur_rules_scheduler(); OUT(0);
}
/* the offence detector's speed limit (st0), from 004039A4 */
void sub_0040af60(CPU *restrict c){
    if (RET != 0x004039A9u || !enter(c) || !pur_rules_limit_on()){ sub_0040af60_orig(c); return; }
    IN(); const float v = pur_rules_limit(); FPUSH(v); OUT(0);
}
/* the offence detector, thiscall(P), slot 2 of the perp vtables */
void sub_00403990(CPU *restrict c){
    if (!enter(c) || !c->ecx || !pur_rules_detector_on(MR32(c->ecx))){ sub_00403990_orig(c); return; }
    IN(); pur_rules_detector(c->ecx); OUT(0);
}
/* fx: R3DCar::UpdateLights, thiscall(self) (vtable slot 005B3638) */
void sub_00439360(CPU *restrict c){
    if (!enter(c) || !pur_fx_flag(3)){ sub_00439360_orig(c); return; }
    IN(); pur_fx_update_lights(c->ecx); OUT(0);
}
/* the glow quad, cdecl(rec, matrix, a3, intensity) from 0043DA77 / 0043DD62 */
void sub_0043cdd0(CPU *restrict c){
    {   /* GLOWCOL=1 (debug): the glow record's colours, kind, and where the car's R3DCar points near it */
        static int gc = -1; if (gc < 0){ const char *e = getenv("GLOWCOL"); gc = e && *e == '1'; }
        if (gc && (RET == 0x0043DA7Cu || RET == 0x0043DD67u)){
            static int seen[32];
            const uint32_t rec = ARG(0), mat = ARG(1), n = MR32(0x005E8B58u);
            for (uint32_t i = 0; i < n && i < 32; i++){
                const uint32_t car = MR32(0x006CE180u + 4u * i);
                if (!car || MR32(car + 0x41Cu) != mat) continue;
                if (seen[i]++ < 6){
                    const uint32_t r3d = MR32(car + 0x74Cu);
                    fprintf(stderr, "[glowcol] car %u ret %x rec %08x col %08x %08x kind %u r3d %08x", i, RET, rec, MR32(rec + 0x40u), MR32(rec + 0x44u), MR8(rec + 0x4Cu), r3d);
                    const uint32_t fx = MR32(MR32(r3d + 0xB0u)), ents = MR32(fx + 0xCu), cnt = MR32(fx + 0x10u);
                    fprintf(stderr, " fx %08x ents %08x n %u:", fx, ents, cnt);
                    for (uint32_t k = 0; k < cnt && k < 128; k++)
                        for (uint32_t f = 0; f < 0x54u; f += 4){
                            const uint32_t p = MR32(ents + 0x54u * k + f);
                            if (p >= 0x10000u && p <= rec && rec - p < 0x40000u) fprintf(stderr, " e%u+%x->+%x", k, f, rec - p);
                        }
                    fprintf(stderr, "\n");
                }
                break;
            }
        }
    }
    {   /* GLOWLOG=1 (debug, FAR2): each car's distance to the camera / ticks since its last glow call, the camera's +C */
        static int gl = -1; if (gl < 0){ const char *e = getenv("GLOWLOG"); gl = e && *e == '1'; }
        if (gl && (RET == 0x0043DA7Cu || RET == 0x0043DD67u)){
            static uint32_t last[32], lastlog;
            const uint32_t mat = ARG(1), cam = MR32(MR32(0x00628130u) + 0x10u), tick = MR32(0x00606AC4u);
            const uint32_t n = MR32(0x005E8B58u);
            for (uint32_t i = 0; i < n && i < 32; i++){
                const uint32_t car = MR32(0x006CE180u + 4u * i);   /* CARS_L_CARS (pu_cars.h, moved) */
                if (car && MR32(car + 0x41Cu) == mat){ last[i] = tick; break; }
            }
            if (tick - lastlog >= 60){ lastlog = tick;
                fprintf(stderr, "[glow] t %u camC %g I %g car:dist/age", tick, MRF32(MR32(0x00628130u) + 0xCu), ARGF(3));
                for (uint32_t i = 0; i < n && i < 32; i++){
                    const uint32_t car = MR32(0x006CE180u + 4u * i); if (!car) continue;
                    const float dx = MRF32(car + 0x330u) - MRF32(cam + 0x10Cu), dy = MRF32(car + 0x334u) - MRF32(cam + 0x110u), dz = MRF32(car + 0x338u) - MRF32(cam + 0x114u);
                    fprintf(stderr, " %u:%.0f/%d", i, sqrtf(dx * dx + dy * dy + dz * dz), last[i] ? (int)(tick - last[i]) : -1);
                }
                fprintf(stderr, "\n");
            }
        }
    }
    /* FAR2: the glow's depth bias is round(-20000 [005B36EC] * facing * level * cam[+C] / d^2) (0043D446 fistp -> 00537A60 -> the
     * Thrash depth-bias state, r_web.c: value / 4096 of the depth left, about value * d / 4096 m toward the camera). It pulls the
     * glow out of the lamp; it falls as 1 / d and rounds to 0 at ~100 m (cam[+C] 0.5, level 1), where the glow sinks behind the lamp
     * (checked: no glow at ~105 m, glows at 100-137 m with GLOWFAR=0.3). A camera with +C 0.15 (seen in
     * some runs) cuts it at ~60 m. GLOWFAR=<m>: the constant grows with the distance for the call, so the pull stays >= m metres. */
    static float gf = -1.0f; if (gf < 0.0f){ const char *e = getenv("GLOWFAR"); gf = e ? (float)atof(e) : 0.3f; if (!(gf > 0.0f && gf < 5.0f)) gf = 0.0f; }   /* on: 0.3 m, GLOWFAR=0 off */
    const int glow = RET == 0x0043DA7Cu || RET == 0x0043DD67u;
    uint32_t k0 = 0;
    if (gf > 0.0f && glow){
        const uint32_t mat = ARG(1), cam = MR32(MR32(0x00628130u) + 0x10u), n = MR32(0x005E8B58u);
        const float cc = MRF32(MR32(0x00628130u) + 0xCu);
        for (uint32_t i = 0; i < n && i < 32; i++){
            const uint32_t car = MR32(0x006CE180u + 4u * i);   /* CARS_L_CARS (pu_cars.h, moved) */
            if (!car || MR32(car + 0x41Cu) != mat) continue;
            const float dx = MRF32(car + 0x330u) - MRF32(cam + 0x10Cu), dy = MRF32(car + 0x334u) - MRF32(cam + 0x110u), dz = MRF32(car + 0x338u) - MRF32(cam + 0x114u);
            const float d = sqrtf(dx * dx + dy * dy + dz * dz), sc = cc > 0.01f ? gf * 4096.0f * d / (20000.0f * cc) : 0.0f;
            if (sc > 1.0f && sc < 1000.0f){ k0 = MR32(0x005B36ECu); MRF32(0x005B36ECu) = -20000.0f * sc; }
            break;
        }
    }
    if (!glow || !enter(c) || !pur_fx_flag(4)) sub_0043cdd0_orig(c);
    else { IN(); pur_fx_glow(ARG(0), (int)ARG(1), (int)ARG(2), ARGF(3)); OUT(0); }
    if (k0) MR32(0x005B36ECu) = k0;
}
/* the cheat bits, cdecl(bit) -> al: RACE_TYPE (004EB4FF) and the cops of a race setup (004ED1A7) */
void sub_004d8790(CPU *restrict c){
    const uint32_t r = RET;
    if ((r != 0x004EB504u && r != 0x004ED1ACu) || !enter(c) || !pur_fx_flag(5)){ sub_004d8790_orig(c); return; }
    IN();
    const int v = r == 0x004EB504u ? pur_fx_cheat_race_type((int)ARG(0)) : pur_fx_cheat_cops((int)ARG(0));
    c->eax = (c->eax & 0xFFFFFF00u) | (uint32_t)(v & 0xFF);
    OUT(0);
}
/* the track record of the race setup, cdecl(mode, a, b, c, d) from 004ED1D9 */
void sub_004fc0b0(CPU *restrict c){
    { void pu_daytime_setup(uint32_t, int); pu_daytime_setup(RET, (int)ARG(0)); }      /* TOD1 (pu_daytime.c) */
    if (RET != 0x004ED1DEu || !enter(c) || !pur_fx_flag(5)){ sub_004fc0b0_orig(c); return; }
    IN(); c->eax = (uint32_t)pur_fx_track_rec((int)ARG(0), ARG(1), ARG(2), ARG(3), ARG(4)); OUT(0);
}
/* the cop car's model, cdecl(id) from 004ED203 */
void sub_004f43a0(CPU *restrict c){
    if (RET != 0x004ED208u || !enter(c) || !pur_fx_flag(5)){ sub_004f43a0_orig(c); return; }
    IN(); c->eax = (uint32_t)pur_fx_cop_model((int)ARG(0)); OUT(0);
}
/* the results' track records, thiscall(self) (vtable slot 005B32B8) */
void sub_00433a20(CPU *restrict c){
    if (!enter(c) || !pur_fx_flag(8)){ sub_00433a20_orig(c); return; }
    IN(); pur_fx_records(c->ecx); OUT(0);
}
/* the player's car instance, thiscall(self, rec, 6 more) from the setup serialiser */
void sub_004ee3b0(CPU *restrict c){
    const uint32_t r = RET;
    if ((r != 0x004EB857u && r != 0x004EB916u && r != 0x004EB9A5u) || !enter(c) || !pur_fx_flag(5)){ sub_004ee3b0_orig(c); return; }
    IN();
    uint32_t a[7];
    for (int i = 0; i < 7; i++) a[i] = ARG(i);
    c->eax = (uint32_t)pur_fx_car_inst(c->ecx, a);
    OUT(7);
}
/* the car classification, cdecl(car) from 00411241 */
void sub_0040f160(CPU *restrict c){
    if (RET != 0x00411246u || !enter(c) || !pur_fx_flag(5)){ sub_0040f160_orig(c); return; }
    IN(); pur_fx_classify((int)ARG(0)); OUT(0);
}
/* a local player's car audio, cdecl(k) from 004A8225 */
void sub_004a7660(CPU *restrict c){
    if (RET != 0x004A822Au || !enter(c) || !pur_fx_flag(5)){ sub_004a7660_orig(c); return; }
    IN(); pur_fx_player_audio((int)ARG(0)); OUT(0);
}
/* the lap update, cdecl(car) from 00416A14; LM1 endurance (runtime/pu_lemans.c): its clock runs first */
int lm_race_on(void); void lm_lap(uint32_t car); void lm_hud(void); uint32_t lm_lap_slot(uint32_t car);
void lm_lap_done(uint32_t car, int32_t lap0);
void sub_00416310(CPU *restrict c){
    uint32_t keep = 0, kept = 0, car = 0; int32_t lap0 = 0;
    if (RET == 0x00416A19u && lm_race_on()){
        car = ARG(0); lap0 = (int32_t)MR32(car + 0xB20u);
        lm_lap(car); keep = lm_lap_slot(car); if (keep) kept = MR32(keep);
    }
    /* pur_fx_flag(5) is on whenever the pursuit module is in (every race): the body goes through pur_fx_lap then, so the
     * endurance's after-steps run on both ways */
    if (RET != 0x00416A19u || !enter(c) || !pur_fx_flag(5)) sub_00416310_orig(c);
    else { IN(); pur_fx_lap((int)ARG(0)); OUT(0); }
    if (car) lm_lap_done(car, lap0);
    if (keep) MR32(keep) = kept;
}
/* a text visual's draw, thiscall(self, text, a, b, c) from the position board 0042B4CC */
void sub_004312b0(CPU *restrict c){
    {   /* LM_TEXTLOG=1 (debug): each new text a HUD text visual draws, once, with its caller */
        static int tl = -1; static uint32_t seen[256]; static int ns;
        if (tl < 0) tl = getenv("LM_TEXTLOG") && *getenv("LM_TEXTLOG") == '1';
        const uint32_t t = MR32(c->esp + 4u);
        if (tl && t && t < 0x7F000000u){
            char b[96]; memcpy(b, g_mem + t, sizeof b - 1); b[sizeof b - 1] = 0;
            int digits = 1; for (const char *q = b; *q; q++) if (!strchr("0123456789:./ ", *q)) digits = 0;
            if (digits) goto text_done;
            uint32_t h = RET * 2654435761u; for (const char *q = b; *q; q++) h = h * 31u + (uint8_t)*q;
            int k = 0; while (k < ns && seen[k] != h) k++;
            if (k == ns && ns < 256){ seen[ns++] = h; fprintf(stderr, "[lm] text from %08x: '%s'\n", RET, b); }
        }
    }
text_done:
    /* LM2: the lap panel (00432B60) draws the race's lap count (_itoa of 006573F0 at 00432EED) from 00432F7E; an endurance
     * race has 99 laps to never end by laps, so that text is left out there ("lap 3", not "lap 3/99") */
    if (RET == 0x00432F7Eu && lm_race_on() && enter(c)){
        static uint32_t blank; static int logged;
        if (!blank){ blank = gheap_alloc(1, 4, 1); MR32(blank) = 0; }
        if (!logged){ logged = 1; fprintf(stderr, "[lm] LM2 lap panel: total '%.8s' left out\n", (const char *)(g_mem + ARG(0))); }
        MR32(c->esp + 4u) = blank;
    }
    if (RET != 0x0042B4D1u || !enter(c) || !pur_fx_flag(5)){ sub_004312b0_orig(c); return; }
    IN();
    uint32_t a[4];
    for (int i = 0; i < 4; i++) a[i] = ARG(i);
    pur_fx_board_value(c->ecx, a);
    OUT(4);
}
/* the HUD text flush, cdecl() from 00425B1A (after the wrong-way message) */
void sub_0041a330(CPU *restrict c){
    if (RET == 0x00425B1Fu && enter(c)){ lm_race_on(); IN(); lm_hud(); { void pu_night_frame(void); pu_night_frame(); } g_esp = _esp0; g_pc = c; }   /* NIGHT1 (pu_night.c) */
    if (RET != 0x00425B1Fu || !enter(c) || !pur_fx_flag(6)){ sub_0041a330_orig(c); return; }
    IN(); pur_fx_hud_flush(); OUT(0);
}
/* the race sound banks, cdecl() from 004B6849 */
void sub_004a8cd0(CPU *restrict c){
    if (RET != 0x004B684Eu || !enter(c) || !pur_fx_flag(2)){ sub_004a8cd0_orig(c); return; }
    IN(); pur_fx_load_banks(); OUT(0);
}
/* a siren's start, cdecl(channel, super) from 004A75E9 / 004A7D51 */
void sub_004aae90(CPU *restrict c){
    if ((RET != 0x004A75EEu && RET != 0x004A7D56u) || !enter(c) || !pur_fx_flag(2)){ sub_004aae90_orig(c); return; }
    IN(); pur_fx_siren_start((int)ARG(0), (int)ARG(1)); OUT(0);
}
/* a siren's voice update, cdecl(idx, vol, a3, a4, a5) from 004A7628 / 004A7D74 */
void sub_004aafb0(CPU *restrict c){
    if ((RET != 0x004A762Du && RET != 0x004A7D79u) || !enter(c) || !pur_fx_flag(7)){ sub_004aafb0_orig(c); return; }
    IN(); pur_fx_siren_voice((int)ARG(0), (int)ARG(1), (int)ARG(2), (int)ARG(3), (int)ARG(4)); OUT(0);
}
/* radio: the pump right after the race banks (004B684E), the race bank free (004A8B35), the race audio update (004150E3) */
void sub_004b0d70(CPU *restrict c){
    if (RET != 0x004B6853u || !enter(c) || !pur_radio_on()){ sub_004b0d70_orig(c); return; }
    IN(); pur_radio_after_banks(); OUT(0);
}
void sub_004a6b80(CPU *restrict c){
    if (RET != 0x004A8B3Au || !enter(c) || !pur_radio_on()){ sub_004a6b80_orig(c); return; }
    IN(); pur_radio_free_banks(); OUT(0);
}
void sub_004a8120(CPU *restrict c){
    if (RET != 0x004150E8u || !enter(c) || !pur_radio_on()){ sub_004a8120_orig(c); return; }
    IN(); pur_radio_audio_update(); OUT(0);
}
/* menu: the FE command dispatcher, thiscall(cmd) */
void pu_options_cmd(const char *cmd);       /* pu_ext.c */
void sub_0050d6d0(CPU *restrict c){
    { const uint32_t cmd = MR32(c->esp + 4u); if (cmd && mem_is_committed(cmd + 15u)) pu_options_cmd((const char *)g_mem + cmd); }
    if (!enter(c) || !pur_menu_on()){ sub_0050d6d0_orig(c); return; }
    IN(); pur_menu_dispatch(c->ecx, ARG(0)); OUT(1);
}
/* the track lists, cdecl(): the stock rebuild, then Hot Pursuit's exclusions */
void sub_004fbc10(CPU *restrict c){
    if (getenv("NETTEST_ALLTRACKS")){                    /* tests: no track locked behind the career (record +6C = 3) */
        const uint32_t v = MR32(0x00691D00u);
        for (uint32_t p = v ? MR32(v) : 0; p && p < MR32(v + 4u); p += 4u) if (MR32(p) && MR16(MR32(p) + 0x6Cu) == 3u) MR16(MR32(p) + 0x6Cu) = 0;
    }
    sub_004fbc10_orig(c);
    if (!enter(c) || !pur_menu_on()) return;
    const uint32_t _esp0 = g_esp; g_esp = c->esp; pur_menu_track_lists(); g_esp = _esp0; g_pc = c;
}
/* 004E06D0 (runtime/pu_ext.c): the menu's strings 30101..30112 (Hot Pursuit, LM2 24 hours), a guest copy each; while the
 * laps row is the 24 hours race time (runtime/nettest.c duration_tick) its label, 13508 (location.lay) and 22804
 * (locationMP.lay), is 30111 "race time" and its help, 1276 "Specify number of laps.", is 30112 */
int pur_menu_duration_on(void);
uint32_t pur_string(CPU *c, uint32_t id){
    if ((id == 13508u || id == 22804u) && pur_menu_duration_on()) id = 30111u;
    if (id == 1276u && pur_menu_duration_on()) id = 30112u;
    if (id < 30101u || id > 30112u || !enter(c) || !pur_menu_on()) return 0;
    static uint32_t copy[12];
    const char *s = pur_menu_string(id);
    if (!s) return 0;
    if (!copy[id - 30101u]){
        const uint32_t n = (uint32_t)strlen(s) + 1;
        copy[id - 30101u] = gheap_alloc(1, n, 1);
        memcpy(g_mem + copy[id - 30101u], s, n);
    }
    return copy[id - 30101u];
}

/* ---- online hot pursuit (runtime/ext/pur_net_pursuit.cpp; calls from the ON1 overrides in runtime/pu_net.c) ---- */
#define NET_CALL(expr) do { if (!enter(c)) break; const uint32_t _e = g_esp, _a = c->eax; g_esp = c->esp; expr; g_esp = _e; g_pc = c; c->eax = _a; } while (0)
void pur_net_build(CPU *c){ NET_CALL(pur_net_after_build()); }          /* 0048D6A0 from 004B5051, after ON1's slot fixes */
void pur_net_send(CPU *c, uint32_t link){ NET_CALL(pur_net_host_send(link)); }   /* after the own car state (0055D4D0) */
void pur_net_pending(void);
void pur_net_late(CPU *c){ NET_CALL(pur_net_pending()); }                       /* pu_netrace.c, after a sim step */
void pur_net_fed(CPU *c, uint32_t car){ NET_CALL(pur_net_fed_car(car)); }        /* 004A0DF0: a car got its state */
/* 0055D4D0 before the send: byte [2] of the own BE car state = a player cop's siren (the others' light bar) */
void pur_net_flags(CPU *c, uint32_t buf){ int f = -1; NET_CALL(f = pur_net_own_flags()); if (f >= 0) MR8(buf + 2u) = (uint8_t)f; }
/* N1 cop cars (runtime/ext/pur_cop_cars.cpp): 004F3E40 rebuilds the car lists, then the police cars join the catalogue */
void pu_career_records(void);      /* runtime/pu_career.c */
void pu_lastcar_lists(CPU *c);
void pu_carrule_lists(CPU *c);
void sub_004f3e40(CPU *restrict c){ pu_career_records(); sub_004f3e40_orig(c); NET_CALL(pur_cop_cars_add()); pu_carrule_lists(c); pu_lastcar_lists(c); }
/* 004F4450(id): is this car installed? A police car is (stock searches 006919F0, which holds none) */
void sub_004f4450(CPU *restrict c){
    const int id = (int)ARG(0);
    sub_004f4450_orig(c);
    if ((c->eax & 0xFFu) || !enter(c)) return;
    if (pur_cop_cars_installed(id)){ c->eax = (c->eax & ~0xFFu) | 1u; return; }
    /* a car this answers no for stops everybody's READY in an online game (0050A300, 0050A4F0) without a word in the log */
    static int said[8], n;
    for (int i = 0; i < n; i++) if (said[i] == id) return;
    if (n < 8){ said[n++] = id; fprintf(stderr, "[online] car id %d is not among the installed cars\n", id); }
}
/* HPNET1: a bot this PC drives itself.  The position panel's dot asks how late its packets are (0042B4DE); none come, so it was red */
int pu_netrace_on(void); int pu_net_driving(void);
static int driven_here(int idx){
    const uint32_t car = idx >= 0 && idx < CARS_MAX ? MR32(CARS_L_CARS + 4u * (uint32_t)idx) : 0;
    return car && pu_netrace_on() && pu_net_driving() && !(MR32(car + 0x52Cu) & 4u);
}
/* 00490140(car index) from 0049B9C8: the host's cops count as fresh (0) on a client, so the physics tick moves them; every
 * remote car then moves on by itself before it is pulled to its place (HPNET1, runtime/pu_netrace.c) */
void pu_netrace_remote(uint32_t car, int pulled);
void sub_00490140(CPU *restrict c){
    if (RET == 0x0042B4E3u && driven_here((int)ARG(0))){ c->eax = 0; POP32(c->eip); return; }
    if (RET != 0x0049B9CDu){ sub_00490140_orig(c); return; }
    const int idx = (int)ARG(0);
    if (enter(c) && pur_net_cop_fresh(idx)){ c->eax = 0; POP32(c->eip); }
    else sub_00490140_orig(c);
    pu_netrace_remote(c->esi, (int)c->eax <= 2);              /* 0049B8E0 keeps the car in esi */
}

/* ---- instruction hooks (runtime/pu_hooks.c) ---- */
void pur_hook(CPU *c, uint32_t ip){
    if (!enter(c)) {
        if (ip == 0x004ED279u && c->ebx >= 4u) c->ebx = 0x10u;      /* the stock 4 cops (patched cmp ebx, 10h) */
        return;
    }
    switch (ip){
    case 0x0048F61Eu: { const uint32_t a = c->eax, d = c->edx; pur_net_packet(c->ebx); g_pc = c; c->eax = a; c->edx = d; break; }   /* a received BE packet */
    case 0x004ED1D9u: {        /* before the track record call: [esp+30h] = the cop count (PC: mov [esp+30h], 4 -> n) */
        const int n = pur_fx_cops_wanted();
        if (n >= 0) MR32(c->esp + 0x30u) = (uint32_t)n;
        break; }
    case 0x004ED279u: {        /* the cop loop's end: cmp ebx, 10h (patched from 4) leaves it when ebx reaches the count */
        const int n = pur_fx_cops_wanted();
        if (c->ebx >= (uint32_t)(n >= 0 ? n : 4)) c->ebx = 0x10u;
        break; }
    case 0x004AAF2Cu: if (pur_fx_flag(0)) c->eax = (uint32_t)pur_fx_siren_slot(); break;   /* siren start: push eax = the slot */
    case 0x004AB00Eu: if (pur_fx_flag(0)) c->edx = (uint32_t)pur_fx_siren_slot(); break;   /* siren replay: push edx */
    case 0x004A8D68u: if (pur_fx_flag(1)) c->edi = pur_fx_bank_name(); break;               /* the race bank's name: SND_cop */
    }
}


