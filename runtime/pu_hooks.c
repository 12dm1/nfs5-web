/* nfs5-web: PU's instruction hooks (HOOK_SITE, gen.sh HOOKS=...).  Wait loops need none:
 * GUEST_BACKEDGE (cpu.h) covers them.  0x4D2B80 + 0x4D3D00 are the network autotest's (nettest.c). */
#include "cpu.h"
#include "decls.h"
#include "ext/hs_ai.h"

void nettest_hook(CPU *c, uint32_t ip);

/* The race's video mode: 00467FC0(w, h, bpp, 2) at race start and in network games (PC mod NP1). A new profile asks for
 * 640x480x16, where the LOD selector (00439F90 divides by the width) picks low-poly cars close by; so 32 bits and the
 * picture's own size whatever the settings say. */
void thrash_race_mode(int *w, int *h);
static void race_mode(CPU *c){
    const uint32_t a = c->esp;
    int w, h;
    thrash_race_mode(&w, &h);
    MR32(a) = (uint32_t)w; MR32(a + 4) = (uint32_t)h; MR32(a + 8) = 32;
}

/* AI on the converted tracks (runtime/ext/hs_ai.cpp): the PC wrapper's call patches, as hooks before the same instructions */
static void stuck_check(CPU *c){
    const uint32_t car = MR32(c->esp), sp = c->esp;     /* push esi; call 0040F740: eax, ecx, edx are free here */
    if (!car || !hs_ai_stuck(g_mem + car)) return;
    c->esp -= 4; MR32(c->esp) = 0;
    c->esp -= 4; MR32(c->esp) = 1;
    c->esp -= 4; MR32(c->esp) = car;
    c->esp -= 4; MR32(c->esp) = 0;
    sub_0040f540(c);
    c->esp = sp;
    hs_ai_stuck_done(g_mem + car);
}
void pu_car_lod(CPU *c);
void pu_car_lod_record(CPU *c);
void pu_pad_input(void);
void pu_race_camera(CPU *c);
void pu_race_camera_fe(CPU *c);
void pu_career_save(CPU *c);
void pu_pad_impact(CPU *c);
void pu_hud_mode(void);
void pu_hud_preview(CPU *c, int height);
void pu_hud_text_begin(CPU *c);
void pu_hud_text_end(CPU *c);
void pu_hud_text_now(CPU *c, int after);
void pu_cam_before(CPU *c);
void pu_cam_after(CPU *c);
void pu_cam_replay(CPU *c);
void pu_cam_tree_before(CPU *c);
void pu_cam_tree_after(CPU *c);
uint32_t pu_daytime_table(uint32_t width);      /* pu_daytime.c */
void pu_cam_footprint(CPU *c);
void pu_cam_sky_before(CPU *c);
void pu_cam_sky_after(CPU *c);
void pu_loop_stat(CPU *c);
void pu_cars_monitor(void);
void pu_cars_setup_hook(uint32_t ip);
void pu_cars_smack_cap(void);
void pu_interp_restore(void);
void pu_cube_capture(CPU *c);
void pu_fe_begin_view(CPU *c);
void pu_text_tile(CPU *c);
void pu_fe_capture(CPU *c);
void r_capture_sun(int on) __attribute__((weak));
void r_precip(int on) __attribute__((weak));
void pur_hook(CPU *c, uint32_t ip);
void pu_career_sale(CPU *c, uint32_t ip);
void pu_career_unlock(CPU *c);
void pu_demo_tick(CPU *c);
int pu_hook(CPU *c, uint32_t ip){
    switch (ip){
    case 0x48F61Eu: { void pu_ghost_packet(uint32_t); pu_ghost_packet(c->ebx); }     /* GHOST1: a remote car's ghost (pu_ghost.c) */
        { void pu_netrace_packet(uint32_t); pu_netrace_packet(c->ebx); }              /* HPNET1: results, wheel slip (pu_netrace.c) */
        /* fall through */
    case 0x4ED1D9u: case 0x4ED279u: case 0x4AAF2Cu: case 0x4AB00Eu: case 0x4A8D68u:
        pur_hook(c, ip); return 1;                    /* PUR-W Hot Pursuit (runtime/pu_pur.c) */
    case 0x4F416Du: pu_career_unlock(c); return 1;      /* Quick Race: what the career shop has had */
    case 0x4F426Bu: case 0x4F811Eu: pu_career_sale(c, ip); return 1;      /* the add-on cars for sale (runtime/pu_career.c) */
    case 0x415C6Eu: pu_loop_stat(c); pu_cars_monitor(); return 1;
    case 0x4B4DBBu: case 0x4B6AC3u: case 0x413E8Bu: case 0x414002u: case 0x414699u: case 0x413DD1u:
        pu_cars_setup_hook(ip); return 1;             /* CARS1: the moved carInfo follows the setup block */
    case 0x414E1Cu: pu_cars_smack_cap(); return 1;   /* CARS2: roadside objects + cars <= 128 */
    case 0x415C7Fu: pu_interp_restore(); return 1;
#ifdef __wasm__
    case 0x468AA6u: pu_cube_capture(c); return 1;
    case 0x4D2FEAu: pu_fe_begin_view(c); return 1;
    case 0x5725A5u: pu_text_tile(c); return 1;
    case 0x4D3091u: pu_fe_capture(c); return 1;
    case 0x45D6F6u: case 0x45D25Cu: r_capture_sun(1); { void lm_sun(uint32_t); lm_sun(c->ecx); } return 1;   /* the sun and the flares: their light goes into the cube's alpha; LM2 the sun's course */
    case 0x45D6FBu: r_capture_sun(0); { void pu_fireworks_sky(uint32_t); pu_fireworks_sky(c->ebx); } return 1;   /* FW1: NFS4's fireworks, in the sky pass after the sun (ebx = the sky) */
    case 0x45D261u: r_capture_sun(0); return 1;
#endif
    /* SNOW1: the snow and rain (00459020 -> 004564E0 x2) and the wheels' spray (00459200 -> 00457E60) take the hour's light (r_web.c) */
    case 0x4591B0u: case 0x45923Cu: if (r_precip) r_precip(1); return 1;
    case 0x433613u: { void pu_map_zoom(CPU *); pu_map_zoom(c); } return 1;   /* MAP1: the minimap's width (pu_ext.c) */
    case 0x433110u: { void pu_map_cars(CPU *); pu_map_cars(c); } return 1;   /* MAP1: its cars' marks */
    case 0x4591BDu: case 0x459241u: if (r_precip) r_precip(0); return 1;
    case 0x46700Cu: case 0x467162u: pu_cam_before(c); return 1;
    case 0x467011u: case 0x467167u: pu_cam_after(c); return 1;
    case 0x539133u: pu_cam_replay(c); return 1;
    case 0x47FB6Fu: pu_cam_tree_before(c); return 1;
    case 0x47FB74u: pu_cam_tree_after(c); return 1;
    case 0x47F642u: pu_cam_footprint(c); return 1;
    case 0x45B3BEu: case 0x45BD7Eu: pu_cam_sky_before(c); return 1;
    case 0x45B3C3u: case 0x45BD83u: pu_cam_sky_after(c); return 1;
    case 0x44E324u: case 0x44EC58u: pu_hud_mode(); return 1;
    case 0x4CBBDEu: pu_hud_preview(c, 0); return 1;
    case 0x4CBBF9u: pu_hud_preview(c, 1); return 1;
    case 0x41A495u: pu_hud_text_begin(c); return 1;
    case 0x41A4AEu: pu_hud_text_end(c); return 1;
    case 0x431369u: pu_hud_text_now(c, 0); return 1;
    case 0x43136Eu: pu_hud_text_now(c, 1); return 1;
    case 0x4C2545u: { void pu_online_chat(CPU *c); pu_online_chat(c); } return 1;
    case 0x413800u: pu_pad_input(); { void pu_netrace_frame(CPU *c), nettest_race(CPU *c), pu_online_race(CPU *c); pu_netrace_frame(c); nettest_race(c); pu_online_race(c); } pu_race_camera(c); return 1;
    case 0x40F740u: pu_pad_impact(c); return 1;
    case 0x43A3B0u: pu_car_lod(c); return 1;
    case 0x43C431u: pu_car_lod_record(c); return 1;
    case 0x40B6FDu: ST(0) *= hs_ai_speed_lookahead(); return 1;         /* fstp [ebp+8]: the slices the planner looks ahead */
    case 0x40BA91u: ST(0) *= hs_ai_zone(g_mem + c->esi); return 1;      /* after fmulp: the bend severity */
    case 0x40BAF0u: { float f; memcpy(&f, g_mem + c->ebp - 0x14, 4);      /* after fstp [esi+EB8]: idx, severity / 3 */
                      hs_ai_target(g_mem + c->esi, (int)MR32(c->ebp + 8), f); return 1; }
    case 0x40C865u: hs_ai_guard(g_mem + c->esi, (float *)(g_mem + MR32(c->esp + 4)), (const float *)(g_mem + MR32(c->esp + 8))); return 1;
    case 0x40C8DAu: hs_ai_throttle(g_mem + c->esi); return 1;
    case 0x41041Eu: { void pu_ghost_tick(CPU *), pu_netrace_skid(uint32_t); pu_netrace_skid(c->esi); pu_ghost_tick(c); } stuck_check(c); return 1;
    case 0x443124u: { void pu_ghost_draw(CPU *); pu_ghost_draw(c); } return 1;      /* GHOST1: a ghost blinks (pu_ghost.c) */
    case 0x442A7Fu: { void pu_cop_pages(CPU *, int); pu_cop_pages(c, 0); } return 1;      /* ERR6: a police car's texture pages (pu_cars.c) */
    case 0x442F83u: { void pu_cop_pages(CPU *, int); pu_cop_pages(c, 1); } return 1;
    case 0x4D2B80u: pu_demo_tick(c); { void pu_lastcar_tick(CPU *); pu_lastcar_tick(c); } pu_race_camera_fe(c); pu_career_save(c); nettest_hook(c, ip); return 1;    /* the frontend's tick */
    case 0x4D3D00u: nettest_hook(c, ip); return 1;
    case 0x4BA2B4u: { void pu_lobby_row(CPU *); pu_lobby_row(c); } return 1;        /* HPNET1: the state of a game in the online list */
    case 0x4FA3A2u: c->ecx += pu_daytime_table(c->ebx); return 1;      /* TOD3: the knockout's table, its lines between the columns */
    case 0x4FA3E3u: c->edx += pu_daytime_table(c->ebx); return 1;
    case 0x4FA42Au: c->eax += pu_daytime_table(c->ebx); return 1;
    case 0x50BB13u: { void pu_race_mode_rows(uint32_t); pu_race_mode_rows(c->eax); } return 1;   /* the online MODE combo's rows (runtime/pu_ext.c) */
    case 0x41562Eu: case 0x4B6CB9u: race_mode(c); return 1;
    }
    return 0;
}
