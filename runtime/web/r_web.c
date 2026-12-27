/* nfs5-web WEB3: the renderer behind the THRASH driver (thrash_hle.c r_*) in the browser.
 *
 * The game thread records into a shared ring of segments; the page (web/src/gpu/renderer.ts) replays them with
 * WebGPU. This file holds the same behaviour as the native renderer's base path (renderer/dx11z: dx11_state.cpp,
 * dx11_texture.cpp, dx11_draw.cpp, thrash_dx11.cpp), without the PC mod's features (materials, cars, reflections).
 *
 * A segment: a word stream of commands + its vertices + its texture pixels. Everything of one segment's uploads
 * reaches the GPU before its draws, so updating a texture this segment already drew with closes the segment first.
 * The protocol is web/src/gpu/proto.ts. */
#include "../cpu.h"
#include "../pu_cars.h"
#include "../pu_nlook.h"
#include "host_abi.h"
#include "../../renderer/dx11z/thrash_api.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include <stdatomic.h>

void guest_wait_begin(void);
void guest_wait_end(void);
void thrash_wait_begin(void); void thrash_wait_end(void);   /* thrash_hle.c: a wait that gives the guest lock up */

/* ---- protocol ---- */
enum { C_VIDEO = 1, C_TEX_CREATE, C_TEX_DESTROY, C_TEX_WRITE, C_TEX_GENMIPS, C_SCISSOR, C_PIPE, C_BIND, C_UNIFORM, C_DRAW, C_PRESENT, C_READRECT, C_TARGET, C_CUBE_MIPS, C_PAINT, C_HEADBOX, C_BOTLAMP };
#define SEGS 3
#define CMD_WORDS (1u << 18)
#define VTX_BYTES (24u << 20)
#define UP_BYTES  (24u << 20)
#define VSIZE 48
#define UNI 64                 /* floats of a draw's uniform block (one 256-byte UBO slot) */
typedef struct {
    volatile int32_t ready;         /* 0 free, 1 published (game -> page -> 0) */
    uint32_t cmd_words, vtx_bytes, up_bytes, has_present;
    uint32_t cmd, vtx, up;          /* addresses in linear memory */
} Seg;
typedef struct {
    uint32_t magic, seg_count;
    volatile int32_t published, consumed;   /* segment counters; notified on change */
    volatile int32_t presents_pub, presents_done;
    Seg seg[SEGS];
    volatile int32_t win_w, win_h;          /* the page: the mode a race started now would use */
    /* FPS1: the race for the page's automatic measures and its line in the log (web/src/gpu/perf.ts). Counters since the start,
     * wrapping: race frames, the game thread's own work in them (us); what the race is (perf_flags); its track's folder name */
    volatile uint32_t perf_frames, perf_work_us, perf_flags;
    char perf_track[16];
    volatile int32_t display_us;            /* the page: the display's frame, us (0: not known yet) */
    uint32_t look;                          /* TOD2: the night tool's values (runtime/pu_nlook.c, web/src/nighttool.ts) */
} Ring;
static Ring g_ring;
static Seg *g_cur;
static uint32_t *g_cmd, g_ncmd;
static uint8_t *g_vtx, *g_up;
static uint32_t g_nvtx, g_nup;

typedef struct { float x, y, z, w, u, v; uint32_t color, specular; float rect[4]; } DV;
typedef struct { float x, y, z, rhw; uint32_t color, specular; float u, v; } TV;

/* PERFSTAT=1: every 5 s the game thread's frame: its own work, the waits for a free segment and for the page's present */
static double g_pf_wait_seg, g_pf_wait_present, g_pf_last, g_pf_t0, g_pf_frame_max, g_pf_work_max; static int g_pf_n, g_pf_slow, g_pf_on = -1;
static double g_seg_wait_ms, g_seg_waited_ms;   /* FPS1: this frame's waits for a free segment; the last frame's */
static double pf_now(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void seg_acquire(void){
    static int next;
    Seg *s = &g_ring.seg[next];
    if (__atomic_load_n(&s->ready, __ATOMIC_ACQUIRE)){
        const double w0 = pf_now();
        thrash_wait_begin();
        while (__atomic_load_n(&s->ready, __ATOMIC_ACQUIRE))
            __builtin_wasm_memory_atomic_wait32((int32_t *)&s->ready, 1, 100000000LL);
        thrash_wait_end();
        const double ws = pf_now() - w0;
        g_seg_wait_ms += ws;
        if (g_pf_on > 0) g_pf_wait_seg += ws;
    }
    next = (next + 1) % SEGS;
    g_cur = s;
    g_cmd = (uint32_t *)(uintptr_t)s->cmd; g_vtx = (uint8_t *)(uintptr_t)s->vtx; g_up = (uint8_t *)(uintptr_t)s->up;
    g_ncmd = g_nvtx = g_nup = 0;
}

/* the state a segment starts with is unknown to the page: re-sent on demand */
static int g_seg_serial;
static void dirty_all(void);
static void close_draw(void);
static void seg_publish(int present){
    close_draw();
    Seg *s = g_cur;
    s->cmd_words = g_ncmd; s->vtx_bytes = g_nvtx; s->up_bytes = g_nup; s->has_present = (uint32_t)present;
    __atomic_store_n(&s->ready, 1, __ATOMIC_RELEASE);
    __atomic_add_fetch(&g_ring.published, 1, __ATOMIC_ACQ_REL);
    if (present) __atomic_add_fetch(&g_ring.presents_pub, 1, __ATOMIC_ACQ_REL);
    __builtin_wasm_memory_atomic_notify((int32_t *)&g_ring.published, 0x7FFFFFFFu);
    g_seg_serial++;
    seg_acquire();
    dirty_all();
}
static inline void cmd_room(uint32_t n){ if (g_ncmd + n + 32 > CMD_WORDS) seg_publish(0); }

/* ---- states (dx11_state.cpp) ---- */
#define NST 0x10100
static int g_st[NST];
static int g_vstride = 32, g_istride = 4, g_race;
static int g_lw = 640, g_lh = 480;
static int g_zcmp = 3, g_zwrite, g_blend, g_cull;
static float g_alpharef, g_depthbias, g_fogdensity, g_fogscale = 1.0f;
static int g_fogon; static uint32_t g_fogcolor, g_clearcolor = 0xFF000000u;
static int g_filter = 1, g_clamp_s = 1, g_clamp_t = 1; static float g_lodbias;
static int g_clip[4], g_clipvalid;
/* textures */
#define MAX_TEX 8192
typedef struct { int used, w, h, fmt, levels, cutout, keyed, seg, paint, lane; uint64_t sum, paint_sum; } Tex;     /* paint: 1 a car's paint page, 2 its glass page (pu_paint.c); sum: UP1 below */
static Tex g_tex[MAX_TEX];
static int g_bound;             /* slot + 1, 0 none */
#define LFB_SLOT (MAX_TEX - 1)
static uint32_t g_tex_mean[LFB_SLOT];   /* GLASSLOG debug */
static uint16_t g_tex_bright[LFB_SLOT]; /* per mille of opaque texels brighter than the cube's emissive threshold (0.85) */
#define SHADE_N 32
static uint8_t *g_tex_shade[LFB_SLOT];  /* dark textures: SHADE_N x SHADE_N cells of alpha, luma (the car shadow layer) */
static long g_frames;

static void update_fogscale(void){
    const float w63 = 262144.0f / 5.0f;
    const float d = 1.0f - expf(-g_fogdensity * w63);
    g_fogscale = d > 1e-6f ? 1.0f / d : 1.0f;
}
static int bound_keyed(void){ return g_bound && g_tex[g_bound - 1].keyed; }
/* HardCutoutWanted without the per-draw suppress, which comes from the vertices */
static int hard_wanted(void){
    if (!g_race || g_blend != 0 || g_zcmp == 7) return 0;
    if (!g_zwrite) return g_alpharef >= 10.0f / 255.0f && bound_keyed();
    if (g_alpharef >= 128.0f / 255.0f && g_alpharef <= 160.0f / 255.0f) return bound_keyed();
    return g_alpharef >= 10.0f / 255.0f && bound_keyed();
}

/* what the next draw needs; sent when it differs from what this segment last sent */
static uint32_t g_s_pipe = ~0u, g_s_sampler = ~0u, g_s_tex = ~0u, g_s_scissor[4]; static int g_s_scissor_ok, g_s_video;
static float g_s_uni[UNI]; static int g_s_uni_ok;
static uint32_t g_s_paint = ~0u;
static uint32_t g_draw_first, g_draw_count; static int g_draw_open;
static void dirty_all(void){ g_s_pipe = g_s_sampler = g_s_tex = g_s_paint = ~0u; g_s_scissor_ok = g_s_uni_ok = g_s_video = 0; }
static void close_draw(void){
    if (g_draw_open && g_draw_count){       /* in cmd_room's margin: seg_publish comes here too */
        g_cmd[g_ncmd++] = C_DRAW; g_cmd[g_ncmd++] = g_draw_first; g_cmd[g_ncmd++] = g_draw_count;
    }
    g_draw_open = 0; g_draw_count = 0;
}
/* the states of one draw, in full */
typedef struct { int blend, zcmp, zwrite, cull, topo, colorwrite; int tex; int filter, cs, ct, mips; float alpharef, bias, fogon; int hard; float depthbias; int paint, paint_tex; int nwmode; } DrawState;

/* a cube face is the target (pu_cube.c) */
static int g_cap, g_cap_clear, g_cap_opaque, g_cap_sun, g_cube_faces;
extern float g_paint_sun[3];
/* the paint shader's camera (PC car_reflection.cpp BuildConstants, materials.cpp): basis rows, projection, the pixels' centre and half size,
 * the game's car light in camera space */
int pu_wheel_cars(float *out, float *spins, int max);
static void paint_uniform(float *u){
    const uint32_t eagl = MR32(0x0069E0D4u), engine = MR32(0x00628130u);
    const uint32_t view = engine ? MR32(engine + 0x10) : 0, cam = view ? MR32(view + 0x0C) : 0;
    if (!eagl || !cam) return;
    float R[3], U[3], F[3], f;
    memcpy(R, g_mem + view + 0xE8, 12); memcpy(U, g_mem + view + 0xF4, 12); memcpy(F, g_mem + view + 0x100, 12);
    for (int k = 0; k < 3; k++){ u[16 + k] = R[k]; u[20 + k] = U[k]; u[24 + k] = F[k]; }
    u[19] = g_cube_faces >= 6 ? 1.0f : 0.0f;    /* the cube holds a whole capture */
    const int menu = MR32(0x0065B928u) != 0;
    u[23] = menu ? 0.0f : u[19];               /* its alpha is the sun mask; a room has no sun sprite */
    /* the cockpit camera (view 0's camera 00627F3C = 1, pu_ext.c CAM_VIEW0): the glass the player looks through has no
     * reflection from inside (renderer.ts fs_glass, the glass near the camera; user 2026-12-18: the windscreen shone) */
    u[27] = !menu && (int16_t)MR16(0x00627F3Cu) == 1 ? 1.0f : 0.0f;
    u[40] = menu ? 0.5f : 9.0f;                /* [car_paint] env_hdr_menu (the showroom's lamps are close and bright), env_hdr */
    memcpy(&f, g_mem + cam + 0x148, 4); u[28] = f;
    memcpy(&f, g_mem + cam + 0x15C, 4); u[29] = -f;
    memcpy(&f, g_mem + cam + 0x168, 4); u[30] = -f;
    memcpy(&f, g_mem + cam + 0x16C, 4); u[31] = -f;
    memcpy(&u[32], g_mem + eagl + 0x38, 4); memcpy(&u[33], g_mem + eagl + 0x3C, 4);
    memcpy(&u[34], g_mem + eagl + 0x2C, 4); memcpy(&u[35], g_mem + eagl + 0x30, 4);
    static const float k_menu_sun[3] = { 0.0f, 1.0f, 0.0f };   /* the showroom's light comes from above: [car_paint] menu_sun_dir */
    const float *sd = menu ? k_menu_sun : g_paint_sun;
    float sc[3] = { R[0] * sd[0] + R[1] * sd[1] + R[2] * sd[2], U[0] * sd[0] + U[1] * sd[1] + U[2] * sd[2], -(F[0] * sd[0] + F[1] * sd[1] + F[2] * sd[2]) };
    const float l = sqrtf(sc[0] * sc[0] + sc[1] * sc[1] + sc[2] * sc[2]);
    if (l > 1e-6f) for (int k = 0; k < 3; k++) u[36 + k] = sc[k] / l;
}
/* HEAD1: the headlight beams (renderer.ts headAt) for a track draw (the paint camera's projection 28..35: the pixel's ray) and for the
 * cars' paint, glass and rims (HEAD2): the player's front axle in camera space (48..50), the car's forward (52..54), right (56..58), up
 * (60..62); the left / right lamp on (51, 55), high beams (59), the night (63). Again whenever the engine's camera changes (one frame
 * draws the race view, the mirror, the minimap and the dials' 3D views); off for a camera over 60 m from the car (the minimap's, the
 * dials'). The camera space is the one wheel_corners goes back from: world = cam + R x + U y + F depth. track: the whole camera block
 * (16..63), else the head part only (48..63, over the paint camera already there). */
int pu_head_frame(float *o);
/* MODS1, the new headlights off at night: the original game's (pu_paint.c pu_head_old, renderer.ts oldHead), on the track's draws only
 * (g_oh_skip, from submit). The same block, with no beam in it: the forward 52..54 stays 0 and stands in 51, 55, 59 instead; the
 * car's own place, not the axle, in 48..50. */
int pu_head_old(float *o);
static int g_oh_skip;
static float g_hc[UNI]; static int g_hc_old;
static int head_cam(void){
    static long frame = -1; static uint8_t key[0x30]; static int ok;
    float *const c = g_hc;
    const uint32_t engine = MR32(0x00628130u), view = engine ? MR32(engine + 0x10) : 0;
    if (!view) return 0;
    if (frame != g_frames || memcmp(key, g_mem + view + 0xE8, sizeof key)){
        frame = g_frames; memcpy(key, g_mem + view + 0xE8, sizeof key); ok = 0;
        float h[16];
        const int beams = pu_head_frame(h);
        g_hc_old = !beams && pu_head_old(h);
        if (beams || g_hc_old){
            memset(c, 0, sizeof c);
            paint_uniform(c);
            float R[3], U[3], F[3], cam[3];
            memcpy(R, g_mem + view + 0xE8, 12); memcpy(U, g_mem + view + 0xF4, 12); memcpy(F, g_mem + view + 0x100, 12);
            memcpy(cam, g_mem + view + 0x10C, 12);
            const float d[3] = { h[0] - cam[0], h[1] - cam[1], h[2] - cam[2] };
            #define CS(o, v) do { c[(o)] = R[0] * (v)[0] + R[1] * (v)[1] + R[2] * (v)[2]; c[(o) + 1] = U[0] * (v)[0] + U[1] * (v)[1] + U[2] * (v)[2]; \
                                  c[(o) + 2] = -(F[0] * (v)[0] + F[1] * (v)[1] + F[2] * (v)[2]); } while (0)
            CS(48, d); CS(52, h + 3); CS(56, h + 6); CS(60, h + 9);
            #undef CS
            /* the night: the game's flag (pu_head_frame); the left / right lamp on, high beams (car+D87) */
            if (g_hc_old){ c[51] = c[52]; c[55] = c[53]; c[59] = c[54]; c[52] = c[53] = c[54] = 0.0f; }
            else { c[51] = h[13]; c[55] = h[14]; c[59] = h[15]; }
            c[63] = h[12];
            const float dist = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            ok = dist < 60.0f && fabsf(c[28]) > 1e-6f && fabsf(c[34]) > 1e-6f;
            { static int lg = -1; if (lg < 0){ const char *e = getenv("HEADLOG"); lg = e && *e == '1'; }
              if (lg && ok){ static int k; if (++k % 200 == 0)
                  fprintf(stderr, "[head] axle in cam %.2f %.2f %.2f  fwd %.2f %.2f %.2f  right %.2f %.2f %.2f  up %.2f %.2f %.2f  dark %.2f\n",
                          c[48], c[49], c[50], c[52], c[53], c[54], c[56], c[57], c[58], c[60], c[61], c[62], h[12]); } }
        }
    }
    return ok;
}
static void head_fill(float *u, int track){
    if (!head_cam() || (g_hc_old && (!track || g_oh_skip))) return;
    if (track) memcpy(u + 16, g_hc + 16, (UNI - 16) * sizeof(float)); else memcpy(u + 48, g_hc + 48, 16 * sizeof(float));
}
/* HEAD2: the other cars as boxes in the player's car frame (right, up, forward from the front axle), once a frame: the beams' shadows
 * (renderer.ts headShadow). C_HEADBOX: count, 3 floats, then 16 boxes of 12 floats (pu_paint.c pu_head_boxes). */
#define HEAD_BOXES 16
int pu_head_boxes(float *o, int max);
static void head_boxes(void){
    static long frame = -1; static int last_n = -1;
    if (frame == g_frames) return;
    frame = g_frames;
    float b[4 + HEAD_BOXES * 12];
    memset(b, 0, sizeof b);
    const int n = pu_head_boxes(b + 4, HEAD_BOXES);
    if (n == 0 && last_n == 0) return;
    last_n = n; b[0] = (float)n;
    close_draw();
    cmd_room(1 + 4 + HEAD_BOXES * 12);
    g_cmd[g_ncmd++] = C_HEADBOX; memcpy(g_cmd + g_ncmd, b, sizeof b); g_ncmd += 4 + HEAD_BOXES * 12;
}
/* LAMP2: the other cars' headlights at night as a cheap pool each, once a frame (renderer.ts botLamps). C_BOTLAMP: count, the
 * strength per lamp (BOTLAMPK, default 1.2: the player's beam has a hot spot on top), 2 floats, then 6 lamps of 12 floats (pu_paint.c pu_bot_lamps). */
#define BOT_LAMPS 6
int pu_bot_lamps(float *o, int max); uint32_t pu_lamp_col_me(void); void pu_pathrec(void);
static void bot_lamps(void){
    static long frame = -1; static int last_n = -1; static float gain = -1.0f; static uint32_t last_col = 0xFFFFFFFFu;
    if (frame == g_frames) return;
    frame = g_frames;
    if (gain < 0.0f){ const char *e = getenv("BOTLAMPK"); gain = e ? (float)atof(e) : 1.2f; if (!(gain >= 0.0f)) gain = 1.2f; }
    float b[4 + BOT_LAMPS * 12];
    memset(b, 0, sizeof b);
    const int n = pu_bot_lamps(b + 4, BOT_LAMPS);
    const uint32_t col = pu_lamp_col_me();      /* LAMPCOL: the player's own lamp colour, 0xRRGGBB in b[2] (0 = the tuning's) */
    if (n == 0 && last_n == 0 && col == last_col) return;
    last_n = n; last_col = col; b[0] = (float)n; b[1] = gain; b[2] = (float)col;
    close_draw();
    cmd_room(1 + 4 + BOT_LAMPS * 12);
    g_cmd[g_ncmd++] = C_BOTLAMP; memcpy(g_cmd + g_ncmd, b, sizeof b); g_ncmd += 4 + BOT_LAMPS * 12;
}
static const float *g_pu_frozen;   /* GLASS1: a deferred glass pass keeps the camera it was drawn with */
/* LM1 day/night (runtime/pu_lemans.c): the light of the hour, by draw: the HUD's passes none, the sky (depth test "always": the sky
 * pass 0045D4F0 sets 00537830(7)) the sky's, additive draws (lamps, glows) none, the rest the world's. Uniform 44..47 (renderer.ts dayl) */
static int g_dl_on;
static float g_dl_world[3], g_dl_sky[3], g_dl_sun[3];
void r_daylight(int on, const float *world, const float *sky){
    g_dl_on = on;
    if (!on) return;
    memcpy(g_dl_world, world, sizeof g_dl_world); memcpy(g_dl_sky, sky, sizeof g_dl_sky);
    /* the sun and its flares (pu_hooks.c 45D6F6 / 45D25C: g_cap_sun) go out with the day: the sky's colour, gone below light 0.3 */
    const float lum = 0.299f * world[0] + 0.587f * world[1] + 0.114f * world[2];
    float k = (lum - 0.3f) / 0.5f; k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
    for (int i = 0; i < 3; i++) g_dl_sun[i] = sky[i] * k;
}
/* LM2 morning mist (runtime/pu_lemans.c, GT4 tracks at dawn): the world's fog gets denser and takes the mist's colour; the
 * sky (and the backdrop ring drawn with it) a constant share of the mist */
static float g_mist, g_mist_rgb[3], g_mist_sky, g_mist_sky_rgb[3];
/* NIGHT4 rainy day: the sky's mist itself and its colour (0: LM2's, by density, of the mist's colour) */
void r_mist_sky(float amount, const float *rgb){ g_mist_sky = rgb ? amount : 0.0f; if (rgb) memcpy(g_mist_sky_rgb, rgb, sizeof g_mist_sky_rgb); }
static int g_dome_on;
static float g_dl_dome[3];
void r_sky_dome(int on, const float *rgb){ g_dome_on = on && rgb; if (g_dome_on) memcpy(g_dl_dome, rgb, sizeof g_dl_dome); }
/* NIGHT4 rainy day: the rain's streaks by night in the town's lamps' light (NULL: the world's, SNOW1) */
static int g_rain_lit_on;
static float g_dl_rain[3];
void r_rain_light(const float *rgb){ g_rain_lit_on = rgb != NULL; if (rgb) memcpy(g_dl_rain, rgb, sizeof g_dl_rain); }
void r_mist(float density, const float *rgb){
    g_mist = density > 0.0f ? density : 0.0f;
    if (rgb) memcpy(g_mist_rgb, rgb, sizeof g_mist_rgb);
}
/* SNOW1 (user 2026-12-15: the snowflakes glowed at night): the precipitation's draws (pu_hooks.c 4591B0..4591BD the snow and
 * rain emitters from 00459020, 45923C..459241 the wheels' spray from 00459200) take the world's light of the hour whatever
 * their blend; the night leaves other additive draws (lamps, glows) alone. Not NIGHT1's light (that one is for df colours). */
static int g_precip;
void r_precip(int on){
    static int off = -1;
    if (off < 0){ const char *e = getenv("SNOW1"); off = e && *e == '0'; }     /* SNOW1=0: the old look (A/B) */
    g_precip = on && !off;
}
/* NIGHT1 (runtime/pu_night.c): a converted track's df colours blend to NFS4's night ones (k 0 day .. 1 night); those carry
 * the darkness themselves, so the track's draws (world draws that are no car page) take the light rgb by the same k */
static float g_nt_k, g_nt_rgb[3];
/* NIGHT2 (runtime/pu_night.c pu_night_cars): a draw whose corners all lie in one car's box is that car's (night_car_of, from
 * submit) and takes the night light under the car instead, by the same k */
static const float *g_nt_car;
/* NIGHT3 (runtime/pu_night.c windows_parse): a wall texture's lit window map over its draws by the same k (night_win_bind);
 * NIGHT4: a night track's day texture under 1 - k */
static int g_nnw;
static int night_win_bind(int tex, int *mode);
static float g_nw_gain = 1.0f;
void r_night_track(float k, const float *rgb){
    g_nt_k = k > 0.0f ? k : 0.0f;
    if (rgb) memcpy(g_nt_rgb, rgb, sizeof g_nt_rgb);
}
static int g_hud_w0;
/* TOD2, the night tool's values (runtime/pu_nlook.c) on a draw: the sky pass by its layer (0045D470: 2 the backdrop's ring, 1 a dome,
 * whose first texture is the sky's own colours, the others its clouds), the cars, the fog. All 1 = the draw as it was.
 * g_sky_flash: the dome's draws are a lightning's patch alone (pu_nlook.c), added, in that light and not the night's */
static int g_sky_kind, g_sky_base = -1;
static int g_star_draw;                                     /* sky_stars: its draws are nobody's layer */
void r_sky_layer(int kind){ g_sky_kind = kind; }
static float g_sky_flash;
void r_sky_flash(float k){ g_sky_flash = k; }
static float g_look_cam[22]; static long g_look_cam_at = -10, g_look_sky_at = -10;
int r_look_camera(float *o){ if (g_frames - g_look_cam_at > 3) return 0; memcpy(o, g_look_cam, sizeof g_look_cam); return 1; }
static struct { long frame; int on; float car, sky, hue, hills, clouds, cloudlight, fog, foglight; } g_lk = { .frame = -1 };
static void look_apply(float *u, const DrawState *d, int nt_car){
    if (g_star_draw) return;
    if (g_lk.frame != g_frames){
        g_lk.frame = g_frames;
        g_lk.car = pu_look(NL_CAR); g_lk.sky = pu_look(NL_SKY); g_lk.hue = pu_look(NL_SKYHUE); g_lk.hills = pu_look(NL_HILLS);
        g_lk.clouds = pu_look(NL_CLOUDS); g_lk.cloudlight = pu_look(NL_CLOUDLIGHT); g_lk.fog = pu_look(NL_FOG);
        g_lk.foglight = pu_look(NL_FOGLIGHT);
        g_lk.on = g_lk.car != 1.0f || g_lk.sky != 1.0f || g_lk.hue != 1.0f || g_lk.hills != 1.0f || g_lk.clouds != 1.0f || g_lk.cloudlight != 1.0f ||
                  g_lk.fog != 1.0f || g_lk.foglight != 1.0f;
    }
    const int sky = d->zcmp == 7;
    if (!sky) g_sky_base = -1;
    else if (g_sky_kind == 1 && g_sky_base < 0) g_sky_base = d->tex;
    /* the race view's camera, for the tool's marks: its sky is a frame's first (drawn about the origin), the place comes with the track's next draw */
    if (sky && g_sky_kind && !g_cap) g_look_sky_at = g_frames;
    if (!sky && !d->paint && !g_cap && g_look_sky_at == g_frames && g_look_cam_at != g_frames){
        float c[UNI]; memset(c, 0, sizeof c); paint_uniform(c);
        const uint32_t engine = MR32(0x00628130u), view = engine ? MR32(engine + 0x10) : 0;
        if (view && c[28] != 0.0f){
            memcpy(g_look_cam, g_mem + view + 0x10C, 12);
            for (int k = 0; k < 3; k++){ g_look_cam[3 + k] = c[16 + k]; g_look_cam[6 + k] = c[20 + k]; g_look_cam[9 + k] = c[24 + k]; }
            memcpy(g_look_cam + 12, c + 28, 32); g_look_cam[20] = (float)g_lw; g_look_cam[21] = (float)g_lh;
            g_look_cam_at = g_frames;
        }
    }
    { static int lg = -1; static long at; if (lg < 0){ const char *e = getenv("LOOKLOG"); lg = e ? atoi(e) : 0; }      /* LOOKLOG=<frame>: that race frame's sky draws */
      if (lg && sky && (at || g_sky_kind) && g_frames >= lg && (!at || at == g_frames)){ at = g_frames;
          fprintf(stderr, "[look] sky draw: layer %d blend %d zwrite %d tex %d (%dx%d) cap %d light %.2f %.2f %.2f %.0f fog %.0f %.5f x%.2f colour %.2f %.2f %.2f\n", g_sky_kind, d->blend, d->zwrite, d->tex,
                  d->tex > 0 ? g_tex[d->tex - 1].w : 0, d->tex > 0 ? g_tex[d->tex - 1].h : 0, g_cap | g_cap_sun << 1, u[44], u[45], u[46], u[47], u[7], u[8], u[9], u[4], u[5], u[6]); } }
    if (sky && g_sky_kind == 1 && g_sky_flash > 0.0f){
        u[44] = u[45] = u[46] = g_sky_flash; u[47] = d->tex == g_sky_base ? 1.0f : g_lk.clouds > 1e-3f ? g_lk.clouds : 1e-3f;
        u[4] = u[5] = u[6] = 0.0f; u[12] = u[13] = u[14] = 0.0f;       /* the fog dims it and adds nothing; no lamp's gain in the cars' cube */
        return;
    }
    if (!g_lk.on || g_cap_sun || g_precip) return;
    /* the same depth test, but no layer of the sky: a picture on the screen (the loading map after a night took the sky's light: Normandie's
     * is 10, user 2026-12-26 "it breaks, sometimes the HUD too") */
    if (sky && !g_sky_kind) return;
    float m = 1.0f, alpha = 1.0f;
    if (sky){
        const int cloud = g_sky_kind == 1 && d->tex != g_sky_base;
        m = g_sky_kind == 2 ? g_lk.hills : cloud ? g_lk.cloudlight : g_lk.sky;
        if (cloud) alpha = g_lk.clouds > 1e-3f ? g_lk.clouds : 1e-3f;
    } else if (d->blend == 1) return;
    else if (!nt_car && d->paint) m = g_lk.car;      /* nt_car: its light has them (pu_night.c slice_light) */
    const int on = u[47] > 0.0f;
    float L[3], N[3];
    for (int j = 0; j < 3; j++){ L[j] = on ? u[44 + j] : 1.0f; N[j] = L[j] * m; }
    if (sky && g_sky_kind != 2 && g_lk.hue != 1.0f){ const float g = 0.299f * N[0] + 0.587f * N[1] + 0.114f * N[2]; for (int j = 0; j < 3; j++){ N[j] = g + (N[j] - g) * g_lk.hue; if (N[j] < 0.0f) N[j] = 0.0f; } }
    for (int j = 0; j < 3; j++) u[44 + j] = N[j];
    u[47] = alpha;
    if (u[7] > 0.0f){                /* the fog keeps the hour's light (the shader tints it by the draw's) and has its own values */
        for (int j = 0; j < 3; j++) u[4 + j] *= L[j] * g_lk.foglight / (N[j] > 1e-3f ? N[j] : 1e-3f);
        if (g_lk.fog != 1.0f && !(sky && u[8] >= 63.0f)){
            const float was = 1.0f - expf(-u[8] * 262144.0f / 5.0f), dens = u[8] * g_lk.fog, now = 1.0f - expf(-dens * 262144.0f / 5.0f);
            u[9] = now > 1e-6f ? u[9] * was / now : 0.0f; u[8] = dens;
        } else if (g_lk.fog != 1.0f){ u[9] *= g_lk.fog; if (u[9] > 1.0f) u[9] = 1.0f; }
    }
}
static void emit_state(const DrawState *d){
    /* a change of anything closes the running draw */
    uint32_t pipe = (uint32_t)d->blend | (uint32_t)d->zcmp << 3 | (uint32_t)d->zwrite << 6 | (uint32_t)d->cull << 7 |
                    (uint32_t)d->topo << 9 | (uint32_t)d->colorwrite << 11;
    pipe |= (uint32_t)(d->paint == 1) << 15 | (uint32_t)(d->paint == 2) << 16 | (uint32_t)(d->paint == 3) << 17 | (uint32_t)(d->paint == 4) << 18;
    pipe |= (uint32_t)(d->hard == 2) << 19;
    if (g_cap) pipe |= 1u << 12 | (uint32_t)(g_cap_clear && d->blend == 0) << 13 | (uint32_t)(g_cap_sun && d->blend == 1) << 14;
    uint32_t sam = (uint32_t)d->filter | (uint32_t)d->cs << 1 | (uint32_t)d->ct << 3 | (uint32_t)d->mips << 5;
    if (g_race && !g_cap){ head_boxes(); bot_lamps(); pu_pathrec(); }
    float u[UNI];
    memset(u, 0, sizeof u);
    u[0] = (float)g_lw; u[1] = (float)g_lh; u[2] = d->alpharef; u[3] = d->depthbias;
    u[4] = (float)((g_fogcolor >> 16) & 255) / 255.0f; u[5] = (float)((g_fogcolor >> 8) & 255) / 255.0f;
    u[6] = (float)(g_fogcolor & 255) / 255.0f; u[7] = d->fogon;
    u[8] = g_fogdensity; u[9] = g_fogscale; u[10] = (float)d->hard; u[11] = d->bias;
    u[12] = u[13] = u[14] = u[15] = 0.0f;
    /* PC [reflection] emissive: in the HDR cube the additive lights go above 1, and in the dark so do unlit lamp panels */
    if (g_cap){
        if (d->blend == 1){ u[12] = 5.0f; u[13] = 0.6f; u[14] = 2.0f; }
        else if (d->blend == 0 && g_cap_opaque){
            float dark = 1.0f;
            const uint32_t sky = MR32(0x006115CCu);
            if (sky){
                float amb[3]; memcpy(amb, g_mem + sky + 0x1C, 12);
                const float al = 0.299f * amb[0] + 0.587f * amb[1] + 0.114f * amb[2];
                if (al >= 0.0f && al < 16.0f){ dark = (0.5f - al) / 0.2f; dark = dark < 0.0f ? 0.0f : dark > 1.0f ? 1.0f : dark; }
            }
            /* Monaco at night: only small bright spots (lamp bulbs) go HDR there; a texture bright over a large part of it
             * (a lit shop window) keeps its colour, or its reflection outshines the lamps. CAP_OPAQUE = the gain in the dark (4),
             * CAP_AREA = the bright share (per mille) where the gain starts to fade, gone at twice that (60 on the Monaco
             * tracks; given, it counts on every track). */
            static float g_max = -1.0f, g_area = 0.0f;
            if (g_max < 0.0f){ const char *e = getenv("CAP_OPAQUE"); g_max = e && *e ? (float)atof(e) : 4.0f; e = getenv("CAP_AREA"); if (e && *e){ g_area = (float)atof(e); if (g_area < 1.0f) g_area = 1.0f; } }
            const float area = g_area > 0.0f ? g_area : !strncasecmp((const char *)(g_mem + 0x00628940u), "monaco", 6) ? 60.0f : 0.0f;
            float wa = 1.0f;
            if (area > 0.0f && d->tex > 0){ wa = (2.0f * area - (float)g_tex_bright[d->tex - 1]) / area; wa = wa < 0.0f ? 0.0f : wa > 1.0f ? 1.0f : wa; }
            u[12] = 1.0f + (g_max - 1.0f) * dark * wa; u[13] = 0.85f; u[14] = -4.0f;
            { static int lg = -1; if (lg < 0){ const char *e = getenv("CAPLOG"); lg = e && *e && *e != '0'; }
              static long last = -1000;
              if (lg && g_frames - last >= 300){ last = g_frames; fprintf(stderr, "[caplog] frame %ld opaque emissive gain %.2f (dark %.2f)\n", g_frames, u[12], dark); }
              static uint8_t seen[LFB_SLOT];
              if (lg && d->tex > 0 && !seen[d->tex - 1] && g_tex_bright[d->tex - 1] > 0){ seen[d->tex - 1] = 1; const uint32_t m = g_tex_mean[d->tex - 1];
                  fprintf(stderr, "[caplog] opaque tex %d %dx%d bright %u/1000 mean %06x\n", d->tex, g_tex[d->tex - 1].w, g_tex[d->tex - 1].h, g_tex_bright[d->tex - 1], m & 0xFFFFFF); } }
        }
        u[15] = g_cap_sun && d->blend == 1 ? 1.0f : 0.0f;
    }
    /* HEAD2: the beams on the cars' paint, glass and rims too (not on the game's reflection pass over a car page, paint 2) */
    if (d->paint){ if (g_pu_frozen) memcpy(u + 16, g_pu_frozen + 16, (UNI - 16) * sizeof(float)); else { paint_uniform(u); if (g_race && !g_cap && d->paint != 2) head_fill(u, 0); } }
    else if (g_race && !g_cap && d->blend == 0 && d->topo == 0) head_fill(u, 1);
    int nt_car = 0;
    if (g_dl_on && g_race && !g_hud_w0){
        /* NIGHT4 rainy day: the track's own night sky and backdrop by their own light (r_sky_dome: the stock's 1 at night), its
         * sun too (the cars' paint takes its light from the sun in the cube), the rain by the lamps' at night */
        const float *sk = g_dome_on ? g_dl_dome : g_dl_sky;
        const float *L = g_cap_sun ? (g_dome_on ? sk : g_dl_sun) : g_precip ? (g_rain_lit_on ? g_dl_rain : g_dl_world) :
                         d->zcmp == 7 ? sk : d->blend == 1 ? NULL : g_dl_world;
        { static int lg = -1; if (lg < 0){ const char *e = getenv("PRECIPLOG"); lg = e && *e == '1'; }
          static long last = -1000;
          if (lg && g_precip && g_frames - last >= 300){ last = g_frames; fprintf(stderr, "[precip] frame %ld blend %d zcmp %d zwrite %d tex %d fog %.0f light %.2f %.2f %.2f\n",
                  g_frames, d->blend, d->zcmp, d->zwrite, d->tex, d->fogon, L[0], L[1], L[2]); } }
        if (L){ u[44] = L[0]; u[45] = L[1]; u[46] = L[2]; u[47] = 1.0f; }
        /* NIGHT1: the track's draws (no car page); NIGHT2: a car's draws (night_car_of), the night light under that car */
        const float *C = g_nt_car && L == g_dl_world && g_nt_k > 0.0f ? g_nt_car : NULL;
        const int nt = L == g_dl_world && g_nt_k > 0.0f && (!d->paint || C) && !g_precip;
        nt_car = C != NULL;
        if (nt){ const float *T = C ? C : g_nt_rgb; for (int j = 0; j < 3; j++) u[44 + j] = L[j] + (T[j] - L[j]) * g_nt_k; }
        if (g_mist > 0.0f && !g_cap_sun && d->blend != 1){
            if (d->zcmp == 7){                       /* the sky: f = the fog scale at any depth (density 64) */
                u[4] = g_mist_rgb[0]; u[5] = g_mist_rgb[1]; u[6] = g_mist_rgb[2]; u[7] = 1.0f;
                u[8] = 64.0f; u[9] = 0.3f * g_mist / 0.002f;
                if (u[9] > 0.6f) u[9] = 0.6f;
                if (g_mist_sky > 0.0f){ u[9] = g_mist_sky; u[4] = g_mist_sky_rgb[0]; u[5] = g_mist_sky_rgb[1]; u[6] = g_mist_sky_rgb[2]; }
            } else {
                const float game = d->fogon ? g_fogdensity : 0.0f, dens = game + g_mist, k = g_mist / dens;
                const float c0[3] = { u[4], u[5], u[6] };
                for (int j = 0; j < 3; j++) u[4 + j] = (d->fogon ? c0[j] : g_mist_rgb[j]) * (1.0f - k) + g_mist_rgb[j] * k;
                const float dd = 1.0f - expf(-dens * 262144.0f / 5.0f);
                u[7] = 1.0f; u[8] = dens; u[9] = dd > 1e-6f ? 1.0f / dd : 1.0f;
            }
        }
    }
    /* NIGHT1: the shader tints the fog by the draw's light (renderer.ts fog: fogColor x dayl), which NIGHT1 raised toward 1 for
     * the track's draws; the fog keeps the light of the hour (user 2026-12-15, Durham Road at night: the fog glowed grey) */
    if (g_dl_on && g_race && !g_hud_w0 && !g_cap_sun && d->zcmp != 7 && d->blend != 1 && g_nt_k > 0.0f && (!d->paint || nt_car))
        for (int j = 0; j < 3; j++) u[4 + j] *= g_dl_world[j] / (u[44 + j] > 1e-3f ? u[44 + j] : 1e-3f);
    if (g_race && !g_hud_w0) look_apply(u, d, nt_car);
    /* NIGHT3: the windows' k (x0.y) and gain (x0.z); NIGHT4: a night track's day texture by 1 - k (x0.w); renderer.ts shade_ */
    if (!d->paint && (d->paint_tex & 0x40000000)){
        if (d->nwmode == 1) u[43] = 1.0f - g_nt_k;
        else { u[41] = g_nt_k; u[42] = g_nw_gain; }
    }
    int sc[4] = { 0, 0, g_lw, g_lh };
    if (g_clipvalid) memcpy(sc, g_clip, sizeof sc);
    int ch = pipe != g_s_pipe || sam != g_s_sampler || (uint32_t)d->tex != g_s_tex || (uint32_t)d->paint_tex != g_s_paint || !g_s_uni_ok || memcmp(u, g_s_uni, sizeof u) ||
             !g_s_scissor_ok || memcmp(sc, g_s_scissor, sizeof sc) || !g_s_video;
    if (!ch) return;
    close_draw();
    cmd_room(80);
    if (!g_s_video){ g_cmd[g_ncmd++] = C_VIDEO; g_cmd[g_ncmd++] = (uint32_t)g_lw; g_cmd[g_ncmd++] = (uint32_t)g_lh; g_s_video = 1; }
    if (pipe != g_s_pipe){ g_cmd[g_ncmd++] = C_PIPE; g_cmd[g_ncmd++] = pipe; g_s_pipe = pipe; }
    if (sam != g_s_sampler || (uint32_t)d->tex != g_s_tex || (uint32_t)d->paint_tex != g_s_paint){
        g_cmd[g_ncmd++] = C_BIND; g_cmd[g_ncmd++] = (uint32_t)d->tex; g_cmd[g_ncmd++] = sam; g_cmd[g_ncmd++] = (uint32_t)d->paint_tex;
        g_s_sampler = sam; g_s_tex = (uint32_t)d->tex; g_s_paint = (uint32_t)d->paint_tex;
        if (d->tex > 0 && d->tex <= MAX_TEX) g_tex[d->tex - 1].seg = g_seg_serial;
    }
    if (!g_s_uni_ok || memcmp(u, g_s_uni, sizeof u)){ g_cmd[g_ncmd++] = C_UNIFORM; memcpy(g_cmd + g_ncmd, u, sizeof u); g_ncmd += UNI; memcpy(g_s_uni, u, sizeof u); g_s_uni_ok = 1; }
    if (!g_s_scissor_ok || memcmp(sc, g_s_scissor, sizeof sc)){
        g_cmd[g_ncmd++] = C_SCISSOR; for (int i = 0; i < 4; i++) g_cmd[g_ncmd++] = (uint32_t)sc[i];
        memcpy(g_s_scissor, sc, sizeof sc); g_s_scissor_ok = 1;
    }
}

/* WHEEL1: each corner of a rim draw back in the world (through the paint shader's camera: depth 1/w) takes the spin of the hub nearest
 * to it (within 0.7 m) in rect = (spin, 0, 0, 8): fs_wheel reads it (one draw may hold several wheels) */
/* WHEEL1: a rim corner's turn. The corner back in the world (the paint camera), then in each car's drawn frame: the car whose box
 * holds it; the wheel by its side (left / right) and by the axle it is nearer (front / rear). Within 0.55 m of the middle it is the
 * car's inside (the steering wheel shares the rim image): no turn. */
static long g_wheel_kinds[3], g_wheel_percar[16];   /* WHEELLOG */
static void wheel_corners(DV *v, int n){
    static float cars[CARS_MAX * 16], spins[CARS_MAX * 4];
    const int nc = pu_wheel_cars(cars, spins, CARS_MAX);
    float u[UNI]; memset(u, 0, sizeof u);
    paint_uniform(u);
    const uint32_t engine = MR32(0x00628130u), view = engine ? MR32(engine + 0x10) : 0;
    const int ok = nc > 0 && view && fabsf(u[28]) > 1e-6f && fabsf(u[29]) > 1e-6f && fabsf(u[34]) > 1e-6f && fabsf(u[35]) > 1e-6f;
    float cam[3] = { 0, 0, 0 };
    if (ok) memcpy(cam, g_mem + view + 0x10C, 12);
    for (int i = 0; i < n; i++){
        float spin = 0.0f;
        if (ok && v[i].w > 1e-6f){
            const float depth = 1.0f / v[i].w;
            const float su = (v[i].x - u[32]) / u[34], sv = (v[i].y - u[33]) / u[35];
            const float rx = (su - u[30]) / u[28] * depth, ry = -(sv - u[31]) / u[29] * depth;
            float p[3]; for (int a = 0; a < 3; a++) p[a] = cam[a] + u[16 + a] * rx + u[20 + a] * ry + u[24 + a] * depth;
            float best = 1e9f; int kind = 0;
            for (int c = 0; c < nc; c++){
                const float *k = cars + 16 * c;
                const float d[3] = { p[0] - k[0], p[1] - k[1], p[2] - k[2] };
                const float lx = d[0] * k[3] + d[1] * k[4] + d[2] * k[5], ly = d[0] * k[6] + d[1] * k[7] + d[2] * k[8], lz = d[0] * k[9] + d[1] * k[10] + d[2] * k[11];
                if (fabsf(lx) > 1.4f || ly < -1.4f || ly > 0.6f || lz < k[13] - 0.8f || lz > k[12] + 0.8f) continue;
                const float r = lx * lx + ly * ly + lz * lz;
                if (r >= best) continue;
                best = r;
                if (fabsf(lx) < 0.55f){ spin = 0.0f; kind = 1; continue; }
                kind = 2; if (c < 16) g_wheel_percar[c]++;
                const int w = (lz > 0.5f * (k[12] + k[13]) ? 0 : 2) + (lx < 0.0f ? 0 : 1);
                spin = spins[4 * c + w];
            }
            if (depth < 15.0f) g_wheel_kinds[kind]++;
        }
        v[i].rect[0] = spin; v[i].rect[1] = 0.0f; v[i].rect[2] = 0.0f; v[i].rect[3] = 8.0f;
    }
    { static int lg = -1; if (lg < 0){ const char *e = getenv("WHEELLOG"); lg = e && *e == '1'; }
      static long last; if (lg && g_frames - last >= 300){ last = g_frames;
          fprintf(stderr, "[wheel] rim corners within 15 m: no car %ld, a car's inside %ld, a wheel %ld\n", g_wheel_kinds[0], g_wheel_kinds[1], g_wheel_kinds[2]);
          fprintf(stderr, "[wheel] per car (cars list order): %ld %ld %ld %ld %ld %ld %ld %ld\n", g_wheel_percar[0], g_wheel_percar[1], g_wheel_percar[2],
                  g_wheel_percar[3], g_wheel_percar[4], g_wheel_percar[5], g_wheel_percar[6], g_wheel_percar[7]);
          memset(g_wheel_kinds, 0, sizeof g_wheel_kinds); memset(g_wheel_percar, 0, sizeof g_wheel_percar); } }
}
/* NIGHT2: the car whose box holds every corner of a draw (back in the world through the paint camera u, as wheel_corners: the
 * car's drawn frame, 1.5 m to each side, 1.5 m down and 1.6 up, 3 m ahead and behind; of two such cars the one nearer the
 * corners' middle): its number in cars (16 floats each: place, rows); -1 for any other draw */
static int car_box_of(const DV *v, int n, const float *u, const float *cars, int nc){
    const uint32_t engine = MR32(0x00628130u), view = engine ? MR32(engine + 0x10) : 0;
    if (!view || fabsf(u[28]) < 1e-6f || fabsf(u[29]) < 1e-6f || fabsf(u[34]) < 1e-6f || fabsf(u[35]) < 1e-6f) return -1;
    float cam[3]; memcpy(cam, g_mem + view + 0x10C, 12);
    uint32_t in = 0xFFFFFFFFu;
    float mid[3] = { 0, 0, 0 };
    for (int i = 0; i < n && in; i++){
        if (!(v[i].w > 1e-6f)) return -1;
        const float depth = 1.0f / v[i].w;
        const float su = (v[i].x - u[32]) / u[34], sv = (v[i].y - u[33]) / u[35];
        const float rx = (su - u[30]) / u[28] * depth, ry = -(sv - u[31]) / u[29] * depth;
        float p[3]; for (int a = 0; a < 3; a++){ p[a] = cam[a] + u[16 + a] * rx + u[20 + a] * ry + u[24 + a] * depth; mid[a] += p[a]; }
        uint32_t here = 0;
        for (int c = 0; c < nc; c++){
            if (!(in >> c & 1u)) continue;
            const float *k = cars + 16 * c;
            const float d[3] = { p[0] - k[0], p[1] - k[1], p[2] - k[2] };
            const float lx = d[0] * k[3] + d[1] * k[4] + d[2] * k[5], ly = d[0] * k[6] + d[1] * k[7] + d[2] * k[8], lz = d[0] * k[9] + d[1] * k[10] + d[2] * k[11];
            if (fabsf(lx) <= 1.5f && ly >= -1.5f && ly <= 1.6f && fabsf(lz) <= 3.0f) here |= 1u << c;
        }
        in &= here;
    }
    if (!in) return -1;
    int best = -1; float bd = 3.4e38f;
    for (int c = 0; c < nc; c++){
        if (!(in >> c & 1u)) continue;
        const float *k = cars + 16 * c;
        const float dx = mid[0] / n - k[0], dy = mid[1] / n - k[1], dz = mid[2] / n - k[2], d2 = dx * dx + dy * dy + dz * dz;
        if (d2 < bd){ bd = d2; best = c; }
    }
    return best;
}
/* NIGHT2: that car's light; NULL for a draw that is no car's */
int pu_night_cars(float *out, int max, int light) __attribute__((weak));
static const float *night_car_of(const DV *v, int n){
    static float cars[CARS_MAX * 16];
    static int nc;
    static long frame = -1;
    if (!pu_night_cars || n <= 0) return NULL;
    if (frame != g_frames){ frame = g_frames; nc = pu_night_cars(cars, CARS_MAX, 1); }
    if (!nc || pu_night_cars(cars, nc, 0) != nc) return NULL;
    float u[UNI]; memset(u, 0, sizeof u);
    paint_uniform(u);
    const int c = car_box_of(v, n, u, cars, nc);
    return c < 0 ? NULL : cars + 16 * c + 12;
}
/* MODS1: the original headlights (head_cam) are not for the sky, the HUD and, as in the game, the cars (their pages that are no
 * paint: wheels, cabins; everything with the new paint off too) */
int pu_head_cars(float *out, int max);
static int old_head_skip(const DV *v, int n, const DrawState *d){
    static float cars[CARS_MAX * 16]; static int nc; static long frame = -1;
    static int off = -1; if (off < 0){ const char *e = getenv("HEADLIGHTS"); off = e && *e == '0'; }
    if (!off || !g_race || g_cap || d->paint || d->blend || d->topo || !head_cam() || !g_hc_old) return 0;
    if (g_hud_w0 || d->zcmp == 7 || g_nt_car) return 1;
    if (frame != g_frames){ frame = g_frames; nc = pu_head_cars(cars, CARS_MAX); }
    return nc && car_box_of(v, n, g_hc, cars, nc) >= 0;
}
static void submit(const DV *v, int n, const DrawState *d){
    if (n <= 0) return;
    if (g_nvtx + (uint32_t)n * VSIZE > VTX_BYTES){ seg_publish(0); }
    g_nt_car = g_nt_k > 0.0f && g_race && !g_cap && !g_hud_w0 ? night_car_of(v, n) : NULL;   /* NIGHT2 */
    g_oh_skip = old_head_skip(v, n, d);
    { static int lg = -1; static long cnt[3], last; if (lg < 0){ const char *e = getenv("NIGHTCAR_LOG"); lg = e && *e && *e != '0'; }
      if (lg && g_nt_k > 0.0f && g_race){ cnt[g_nt_car ? d->paint ? 0 : 1 : 2]++;
          if (g_frames - last >= 120){ last = g_frames; fprintf(stderr, "[night] renderer frame %ld: car draws %ld on car pages, %ld others; %ld other draws\n", g_frames, cnt[0], cnt[1], cnt[2]); memset(cnt, 0, sizeof cnt); } } }
    emit_state(d);
    if ((uint32_t)n * VSIZE > VTX_BYTES) return;
    if (!g_draw_open){ g_draw_first = g_nvtx / VSIZE; g_draw_open = 1; g_draw_count = 0; }
    memcpy(g_vtx + g_nvtx, v, (size_t)n * VSIZE);
    if (d->paint == 4) wheel_corners((DV *)(g_vtx + g_nvtx), n);
    g_nvtx += (uint32_t)n * VSIZE; g_draw_count += (uint32_t)n;
}

/* ---- GLASS1: the intact car glass's reflection pass ----
 * A glass page's draw goes as the game draws it (its tint and alpha test: the race's windows are mostly the clear intglass page,
 * alpha 0, which draws nothing and writes no depth), then once more with the glass shader (fs_glass), premultiplied, depth tested,
 * no depth write: the R1 cube's reflection by Fresnel over whatever ends up behind the window. That pass waits for the end of the
 * view (the next clear, clip, target change, HUD pass, 2D draw or the frame's end): the car draws its interior after some of its
 * windows, and drawn at once the pass would lie under it. */
#define GOV_VERTS 8192
#define GOV_DRAWS 128
typedef struct { DrawState d; int first, n, clip[4], clipvalid; float pu[UNI]; } GlassPass;
static DV g_gov_v[GOV_VERTS]; static int g_gov_nv, g_gov_n;
static GlassPass g_gov[GOV_DRAWS];
static void glass_flush(void){
    if (!g_gov_n) return;
    const int n = g_gov_n;
    g_gov_n = 0;
    int clip[4]; memcpy(clip, g_clip, sizeof clip);
    const int cv = g_clipvalid;
    { static long gd = -2; if (gd == -2){ const char *e = getenv("GDUMP"); gd = e ? atol(e) : -1; }
      if (gd == g_frames) for (int i = 0; i < n; i++){
          const GlassPass *q = &g_gov[i]; const DV *v = g_gov_v + q->first;
          fprintf(stderr, "[gdump] glass pass %d/%d: tex %d n %d zcmp %d cull %d hard %d clip %d %d,%d..%d,%d xy %.0f,%.0f z %.4f w %.4f cube %.0f\n", i, n, q->d.tex, q->n,
                  q->d.zcmp, q->d.cull, q->d.hard, q->clipvalid, q->clip[0], q->clip[1], q->clip[2], q->clip[3], v[0].x, v[0].y, v[0].z, v[0].w, q->pu[19]);
      } }
    for (int i = 0; i < n; i++){
        memcpy(g_clip, g_gov[i].clip, sizeof clip); g_clipvalid = g_gov[i].clipvalid;
        g_pu_frozen = g_gov[i].pu;
        submit(g_gov_v + g_gov[i].first, g_gov[i].n, &g_gov[i].d);
    }
    g_pu_frozen = NULL;
    memcpy(g_clip, clip, sizeof clip); g_clipvalid = cv;
    g_gov_nv = 0;
}
static void glass_defer(const DV *v, int n, const DrawState *d){
    if (n <= 0 || n > GOV_VERTS) return;
    if (g_gov_n >= GOV_DRAWS || g_gov_nv + n > GOV_VERTS) glass_flush();
    GlassPass *q = &g_gov[g_gov_n++];
    q->d = *d;
    q->d.zwrite = 0;
    if (q->d.zcmp == 1) q->d.zcmp = 3;                 /* over the game's own glass at the same depth */
    q->first = g_gov_nv; q->n = n;
    memcpy(q->clip, g_clip, sizeof q->clip); q->clipvalid = g_clipvalid;
    memset(q->pu, 0, sizeof q->pu);
    paint_uniform(q->pu);
    if (g_race && !g_cap) head_fill(q->pu, 0);
    memcpy(g_gov_v + g_gov_nv, v, (size_t)n * sizeof(DV));
    g_gov_nv += n;
}

/* ---- draws (dx11_draw.cpp) ---- */
#define MAX_VERTS 65536
static DV g_scratch[MAX_VERTS];
static inline DV conv(const uint8_t *p){
    TV s; memcpy(&s, p, sizeof s);
    DV d; d.x = s.x; d.y = s.y; d.z = s.z; d.w = s.rhw; d.u = s.u; d.v = s.v; d.color = s.color; d.specular = s.specular;
    d.rect[0] = d.rect[1] = d.rect[2] = d.rect[3] = 0.0f;
    return d;
}
static inline int in_band(const DV *v, float x0, float x1, float y0, float y1){
    if (v->x != v->x || v->y != v->y || v->w != v->w) return 0;
    return !(v->x < x0 || v->x > x1 || v->y < y0 || v->y > y1);
}
static int guard_filter(DV *v, int n){
    const float S = 3.0f, w = (float)g_lw, h = (float)g_lh;
    const float x0 = -(S - 1) * w, x1 = S * w, y0 = -(S - 1) * h, y1 = S * h;
    int out = 0;
    for (int t = 0; t + 2 < n; t += 3){
        if (in_band(v + t, x0, x1, y0, y1) && in_band(v + t + 1, x0, x1, y0, y1) && in_band(v + t + 2, x0, x1, y0, y1) &&
            v[t].w >= 0.0f && v[t + 1].w >= 0.0f && v[t + 2].w >= 0.0f){
            if (out != t) memmove(v + out, v + t, 3 * sizeof(DV));
            out += 3;
        }
    }
    return out;
}
static void ui_rects(DV *verts, int n){
    if (g_race || !g_bound) return;
    for (int t = 0; t + 2 < n; t += 3){
        DV *v = verts + t;
        if ((v[0].w != 1.0f && v[0].w != 0.0f) || (v[1].w != 1.0f && v[1].w != 0.0f) || (v[2].w != 1.0f && v[2].w != 0.0f)) continue;
        float lo0 = v[0].u, hi0 = v[0].u, lo1 = v[0].v, hi1 = v[0].v;
        for (int i = 1; i < 3; i++){
            lo0 = v[i].u < lo0 ? v[i].u : lo0; hi0 = v[i].u > hi0 ? v[i].u : hi0;
            lo1 = v[i].v < lo1 ? v[i].v : lo1; hi1 = v[i].v > hi1 ? v[i].v : hi1;
        }
        if (hi0 <= lo0 || hi1 <= lo1 || lo0 < -1.0f || hi0 > 2.0f || lo1 < -1.0f || hi1 > 2.0f) continue;
        for (int i = 0; i < 3; i++){ v[i].rect[0] = lo0; v[i].rect[1] = lo1; v[i].rect[2] = hi0; v[i].rect[3] = hi1; }
    }
}
static int tan_substitute(int bound);
static float tan_voffset(int bound);
static void glass_log(int bound, const DV *o, int nv, int refl);
static int g_paint_on = -1, g_mask_slot;
/* MODS1 (the page's "Live reflections" off, CUBE=0): no cube to mirror, so the cars keep the game's own reflection layer over the
 * whole body, and their glass its own look */
static int cube_off(void){ static int v = -1; if (v < 0){ const char *e = getenv("CUBE"); v = e && *e == '0'; } return v; }
static void game_state(DrawState *d, int topo){
    if (g_paint_on < 0){ const char *e = getenv("PAINT"); g_paint_on = !(e && *e == '0'); }
    d->blend = g_blend; d->zcmp = g_zcmp; d->zwrite = g_zwrite; d->cull = g_cull; d->topo = topo; d->colorwrite = 1;
    if (g_sky_flash > 0.0f && g_sky_kind == 1) d->blend = 1;
    d->tex = tan_substitute(g_bound); d->filter = g_filter; d->cs = g_clamp_s; d->ct = g_clamp_t; d->mips = g_race ? 1 : 0;
    d->alpharef = g_alpharef; d->fogon = g_fogon ? 1.0f : 0.0f; d->depthbias = g_depthbias;
    if (d->filter == 0 && !g_race) d->filter = 1;            /* point_filter=2: honoured only in the race (G7) */
    d->hard = hard_wanted();
    if (d->hard && !g_cap && g_bound && g_tex[g_bound - 1].lane) d->hard = 2;     /* LANE1 */
    d->bias = d->mips ? g_lodbias : 0.0f;
    if (!(d->bias > -16.0f && d->bias < 16.0f)) d->bias = 0.0f;
    d->paint = 0; d->paint_tex = 0; d->nwmode = 0;
    if ((g_race || MR32(0x0065B928u)) && !g_cap && g_paint_on && topo == 0){
        if (d->tex > 0 && g_tex[d->tex - 1].paint){ const int k = g_tex[d->tex - 1].paint; d->paint = k == 2 ? 3 : k == 4 ? 4 : 1; d->paint_tex = d->tex; }   /* 3: a glass page, 4: the rim's (WHEEL1) */
        else if (g_mask_slot){ d->paint = 2; d->paint_tex = g_mask_slot; }
    }
    /* NIGHT3: a converted NFS4 track's lit windows: the wall's window map (bit 30: renderer.ts binds that texture itself) while
     * the night k is above 0; NIGHT4: a night track's day texture while k is below 1 */
    if (!d->paint && g_race && !g_cap && !g_hud_w0 && topo == 0 && d->tex > 0 && g_nnw){
        int mode = 0;
        const int w = night_win_bind(d->tex, &mode);
        if (w && (mode == 1 ? g_nt_k < 1.0f : g_nt_k > 0.0f)){ d->paint_tex = w | 0x40000000; d->nwmode = mode; }
    }
}
/* The frontend's loading screen comes after the race's video mode (pu_hooks.c) and is laid out in 640x480 around the screen's
 * centre: scaled to the screen until the race's first 3D draw. */
/* the race HUD's passes (pu_ext.c sub_00425950): laid out on a screen g_hud_w0 wide, its pixels stay those of that screen after a
 * live resize; each draw moves by the side it sits on, so no piece stays where the old edges were */
static int g_hud_collect, g_hud_xform;
static float g_hud_lo, g_hud_hi, g_hud_dx;
/* one draw's primitives (triangles, lines, points) in the order they come: their x span, then the shift of the group each is in */
#define HUD_PRIMS 8192
static float g_hp_lo[HUD_PRIMS], g_hp_hi[HUD_PRIMS], g_hp_dx[HUD_PRIMS];
static int g_hp_n, g_hp_at;
void r_hud_draw(int w0){ glass_flush(); g_hud_w0 = w0; }
static float hud_side_dx(float lo, float hi){
    const float c = (lo + hi) * 0.5f / (float)g_hud_w0;
    const float side = c < 1.0f / 3.0f ? 0.0f : c > 2.0f / 3.0f ? 1.0f : 0.5f;
    return (float)(g_lw - g_hud_w0) * side;
}
/* pieces close side by side (a word's letters, a dial and its marks) move together, each group by the side it sits on: one draw can
 * hold pieces of several places (the racers' marks next to the names) */
static void hud_groups(void){
    static int order[HUD_PRIMS];
    const int n = g_hp_n;
    for (int i = 0; i < n; i++) order[i] = i;
    for (int i = 1; i < n; i++){          /* insertion sort by the left edge: draws are short */
        const int k = order[i]; int j = i - 1;
        while (j >= 0 && g_hp_lo[order[j]] > g_hp_lo[k]){ order[j + 1] = order[j]; j--; }
        order[j + 1] = k;
    }
    for (int a = 0; a < n;){
        float lo = g_hp_lo[order[a]], hi = g_hp_hi[order[a]];
        int b = a + 1;
        while (b < n && g_hp_lo[order[b]] <= hi + 6.0f){ if (g_hp_hi[order[b]] > hi) hi = g_hp_hi[order[b]]; b++; }
        /* a piece across the screen (a fade, a flash) keeps its place */
        const float dx = hi - lo < 0.9f * (float)g_hud_w0 ? hud_side_dx(lo, hi) : 0.0f;
        for (int i = a; i < b; i++) g_hp_dx[order[i]] = dx;
        a = b;
    }
}
/* TOD2 (user 2026-12-26: "can we add stars too, with a slider"): a fixed sky of stars, 0 = none (the default). A dome comes in pieces, each its
 * own colours and then its clouds, so the stars lying in a piece's triangles are drawn right after its colours: its clouds, the backdrop
 * and the track cover them. Many faint ones and few bright ones, some along a band (the Milky Way), fading into the haze above the
 * horizon; a higher value makes them brighter and lifts more of the faint ones out of the dark. A star is four triangles, bright in
 * the middle and nothing at the corners: additive, no fog, at the far depth, as r_fx_streaks. Not in a cube face. */
#define STARS 3000
static struct { float d[3], f; uint8_t c[3]; } g_star[STARS];
static struct { float x, y, r; uint32_t color; } g_star_at[STARS];
static float star_rnd(uint32_t *s){ *s = *s * 1664525u + 1013904223u; return (float)(*s >> 8) / 16777216.0f; }
static void stars_make(void){
    uint32_t s = 19990307u;
    static const uint8_t tint[5][3] = { { 255, 255, 255 }, { 205, 222, 255 }, { 226, 236, 255 }, { 255, 244, 224 }, { 255, 222, 186 } };
    for (int i = 0; i < STARS; ){
        const float a = 6.2831853f * star_rnd(&s);
        float d[3];
        if (i > 150 && star_rnd(&s) < 0.35f){                /* the band: a great circle leaning over the sky, 8 degrees wide */
            const float h = 0.14f * (star_rnd(&s) + star_rnd(&s) + star_rnd(&s) - 1.5f) * 2.0f, ca = cosf(a), sa = sinf(a);
            const float A[3] = { 0.80f, 0.0f, 0.60f }, B[3] = { -0.42f, 0.714f, 0.56f }, N[3] = { -0.4284f, -0.70f, 0.5712f };
            for (int k = 0; k < 3; k++) d[k] = A[k] * ca + B[k] * sa + N[k] * h;
            const float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            for (int k = 0; k < 3; k++) d[k] /= l;
        } else {
            const float y = star_rnd(&s), q = sqrtf(1.0f - y * y);
            d[0] = q * cosf(a); d[1] = y; d[2] = q * sinf(a);
        }
        const int t = (int)(star_rnd(&s) * 5.0f);
        if (d[1] < 0.03f) continue;
        memcpy(g_star[i].d, d, sizeof d);
        g_star[i].f = powf((float)(i + 6) / 14.0f, -0.36f);  /* 1.36 the brightest, 0.49 the 100th, 0.21 the 1000th, 0.14 the last */
        const float haze = d[1] < 0.30f ? (d[1] - 0.03f) / 0.27f : 1.0f;
        g_star[i].f *= haze * (2.0f - haze);
        memcpy(g_star[i].c, tint[t > 4 ? 4 : t], 3);
        i++;
    }
}
static void sky_stars(const DV *v, int n){
    static long frame = -1; static uint8_t key[0x30]; static int count; static float had;
    const float k = pu_look(NL_STARS);
    if (!(k > 0.0f) || n < 3) return;
    const uint32_t engine = MR32(0x00628130u), view = engine ? MR32(engine + 0x10) : 0;
    if (!view) return;
    if (frame != g_frames || had != k || memcmp(key, g_mem + view + 0xE8, sizeof key)){       /* this view's stars on the screen */
        frame = g_frames; had = k; memcpy(key, g_mem + view + 0xE8, sizeof key); count = 0;
        if (g_star[0].f == 0.0f) stars_make();
        float u[UNI]; memset(u, 0, sizeof u);
        paint_uniform(u);
        if (fabsf(u[28]) < 1e-6f || fabsf(u[29]) < 1e-6f || fabsf(u[34]) < 1e-6f || fabsf(u[35]) < 1e-6f) return;
        const float px = (float)g_lh / 1080.0f < 0.6f ? 0.6f : (float)g_lh / 1080.0f;
        for (int i = 0; i < STARS; i++){
            const float *d = g_star[i].d, z = u[24] * d[0] + u[25] * d[1] + u[26] * d[2];
            if (z < 0.1f) continue;
            float a = k * g_star[i].f * 1.6f - 0.16f;
            if (a < 0.03f) continue;
            const float x = ((u[16] * d[0] + u[17] * d[1] + u[18] * d[2]) / z * u[28] + u[30]) * u[34] + u[32];
            const float y = (u[31] - (u[20] * d[0] + u[21] * d[1] + u[22] * d[2]) / z * u[29]) * u[35] + u[33];
            if (x < -8.0f || y < -8.0f || x > (float)g_lw + 8.0f || y > (float)g_lh + 8.0f) continue;
            const float big = a > 1.0f ? a - 1.0f : 0.0f;
            if (a > 1.0f) a = 1.0f;
            g_star_at[count].x = x; g_star_at[count].y = y;
            g_star_at[count].r = px * (1.35f + 0.45f * a + 0.55f * (big > 3.0f ? 3.0f : big));
            g_star_at[count++].color = (uint32_t)(a * 255.0f) << 24 | (uint32_t)g_star[i].c[0] << 16 | (uint32_t)g_star[i].c[1] << 8 | g_star[i].c[2];
        }
    }
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    for (int i = 0; i < n; i++){ if (v[i].x < x0) x0 = v[i].x; if (v[i].x > x1) x1 = v[i].x; if (v[i].y < y0) y0 = v[i].y; if (v[i].y > y1) y1 = v[i].y; }
    DrawState d; memset(&d, 0, sizeof d);
    d.blend = 1; d.zcmp = 3; d.colorwrite = 1; d.filter = 1;
    DV o[12 * 24]; int m = 0, drawn = 0;
    g_star_draw = 1;
    for (int i = 0; i < count; i++){
        const float x = g_star_at[i].x, y = g_star_at[i].y, r = g_star_at[i].r;
        if (x < x0 || x > x1 || y < y0 || y > y1) continue;
        int in = 0;
        for (int t = 0; t + 2 < n && !in; t += 3){
            const DV *q = v + t;
            const float a = (q[1].x - q[0].x) * (y - q[0].y) - (q[1].y - q[0].y) * (x - q[0].x);
            const float b = (q[2].x - q[1].x) * (y - q[1].y) - (q[2].y - q[1].y) * (x - q[1].x);
            const float c = (q[0].x - q[2].x) * (y - q[2].y) - (q[0].y - q[2].y) * (x - q[2].x);
            in = (a >= 0.0f && b >= 0.0f && c >= 0.0f) || (a <= 0.0f && b <= 0.0f && c <= 0.0f);
        }
        if (!in) continue;
        static const float cx[4] = { 0.0f, 1.0f, 0.0f, -1.0f }, cy[4] = { -1.0f, 0.0f, 1.0f, 0.0f };
        for (int j = 0; j < 4; j++, m += 3){
            memset(o + m, 0, 3 * sizeof o[0]);
            for (int e = 0; e < 3; e++){ DV *p = o + m + e; p->x = x; p->y = y; p->z = 0.99999f; p->w = 0.001f; p->color = g_star_at[i].color; }
            o[m + 1].x += r * cx[j]; o[m + 1].y += r * cy[j]; o[m + 2].x += r * cx[(j + 1) & 3]; o[m + 2].y += r * cy[(j + 1) & 3];
            o[m + 1].color &= 0xFFFFFFu; o[m + 2].color &= 0xFFFFFFu;
        }
        drawn++;
        if (m == 12 * 24){ submit(o, m, &d); m = 0; }
    }
    if (m) submit(o, m, &d);
    g_star_draw = 0;
    { static int lg = -1; if (lg < 0) lg = getenv("LOOKLOG") != NULL;
      if (lg && g_frames % 240 < 1) fprintf(stderr, "[look] stars x%.2f: %d on the screen, %d in this piece of the sky (%d triangles)\n", (double)k, count, drawn, n / 3); }
}
static void flush_verts(DV *v, int n, int topo){
    if (n <= 0) return;
    const int per = topo == 0 ? 3 : topo == 1 ? 2 : 1;
    if (g_hud_collect){
        for (int t = 0; t + per <= n; t += per){
            float lo = v[t].x, hi = v[t].x;
            for (int i = 1; i < per; i++){ lo = v[t + i].x < lo ? v[t + i].x : lo; hi = v[t + i].x > hi ? v[t + i].x : hi; }
            g_hud_lo = lo < g_hud_lo ? lo : g_hud_lo; g_hud_hi = hi > g_hud_hi ? hi : g_hud_hi;
            if (g_hp_n < HUD_PRIMS){ g_hp_lo[g_hp_n] = lo; g_hp_hi[g_hp_n] = hi; g_hp_n++; }
        }
        return;
    }
    if (g_hud_xform)
        for (int t = 0; t + per <= n; t += per, g_hp_at++){
            const float dx = g_hp_at < g_hp_n ? g_hp_dx[g_hp_at] : g_hud_dx;
            for (int i = 0; i < per; i++) v[t + i].x += dx;
        }
    { const float dv = tan_voffset(g_bound); if (dv != 0.0f) for (int i = 0; i < n; i++) v[i].v += dv; }
    if (topo == 0){
        n = guard_filter(v, n);
        if (n <= 0) return;
        ui_rects(v, n);
    }
    if (g_gov_n && v[0].w == 1.0f && (n < 2 || v[1].w == 1.0f) && (n < 3 || v[2].w == 1.0f)) glass_flush();   /* 2D: the view is over */
    DrawState d; game_state(&d, topo);
    /* the intglass page is a global texture: the showroom's wall windows are drawn with it too (a band across the screen; the
     * reflection darkened them at grazing angles). A car's vertices carry its normals in the specular dword (pu_paint.c), a
     * room's do not. */
    if (d.paint == 3){
        int car = 0;     /* any vertex: a clipped corner can lack its normal */
        for (int i = 0; i < n && !car; i++) car = (v[i].specular & 0xFFu) != 0;
        if (!car || cube_off()){ d.paint = 0; d.paint_tex = 0; }
    }
    { static int lg = -1; if (lg < 0){ const char *e = getenv("GOVLOG"); lg = e && *e && *e != '0'; }
      if (lg && g_frames % 60 == 30 && (g_gov_n || d.paint == 3)){
          float y0 = v[0].y, y1 = v[0].y, x0 = v[0].x, x1 = v[0].x; for (int i = 1; i < n; i++){ y0 = v[i].y < y0 ? v[i].y : y0; y1 = v[i].y > y1 ? v[i].y : y1; x0 = v[i].x < x0 ? v[i].x : x0; x1 = v[i].x > x1 ? v[i].x : x1; }
          fprintf(stderr, "[govlog] frame %ld %s tex %d paint %d blend %d zw %d zcmp %d cull %d n %d x %.0f..%.0f y %.0f..%.0f w %.3f pending %d va %02x sp %08x\n", g_frames,
                  d.paint == 3 ? "GLASS" : "after", d.tex, d.paint, g_blend, g_zwrite, d.zcmp, d.cull, n, x0, x1, y0, y1, v[0].w, g_gov_n, v[0].color >> 24, v[0].specular); } }
    /* the glass pass waits only for the car's own interior (drawn with depth writes after some windows); a draw without depth
     * writes (the menus' see-through arcs and panels, smoke, decals) comes after it, or the reflection covered them where a
     * window passed behind (the quick race screen's side panels blinked as the car turned) */
    if (g_gov_n && !g_zwrite && d.paint != 3) glass_flush();
    /* HZ6: a keyed cutout in the sorted queue goes hard only while every vertex is opaque */
    if (d.hard && !g_zwrite)
        for (int i = 0; i < n; i++) if ((v[i].color >> 24) < 0xF8){ d.hard = 0; break; }
    /* the hard path clamps its sampler, unless the triangle's UVs tile (bar5) */
    if (d.hard){
        int tile = 0;
        if (topo == 0) for (int i = 0; i < n && !tile; i++) tile = v[i].u < -0.01f || v[i].u > 1.01f || v[i].v < -0.01f || v[i].v > 1.01f;
        if (!tile){ d.cs = d.ct = 0; }
        else for (int t = 0; t + 2 < n; t += 3){      /* the shader's inset stays inside the UV box */
            DV *q = v + t;
            float lo0 = q[0].u, hi0 = q[0].u, lo1 = q[0].v, hi1 = q[0].v;
            for (int i = 1; i < 3; i++){
                lo0 = q[i].u < lo0 ? q[i].u : lo0; hi0 = q[i].u > hi0 ? q[i].u : hi0;
                lo1 = q[i].v < lo1 ? q[i].v : lo1; hi1 = q[i].v > hi1 ? q[i].v : hi1;
            }
            for (int i = 0; i < 3; i++){ q[i].rect[0] = lo0; q[i].rect[1] = lo1; q[i].rect[2] = hi0; q[i].rect[3] = hi1; }
        }
    }
    if (d.paint == 3){                                  /* a glass page: the game's draw now, the reflection pass later */
        DrawState o = d;
        d.paint = 0; d.paint_tex = 0;
        submit(v, n, &d);
        glass_defer(v, n, &o);
        return;
    }
    submit(v, n, &d);
    if (g_sky_kind == 1 && d.zcmp == 7 && topo == 0 && g_race && !g_cap && !g_hud_w0 && d.tex == g_sky_base && !(g_sky_flash > 0.0f)) sky_stars(v, n);
}
static inline uint32_t idx_at(const uint8_t *ib, int i){
    uint16_t x; memcpy(&x, ib + i * g_istride, 2); return x;
}
#define VI(vb, ib, i) ((vb) + idx_at((ib), (i)) * g_vstride)
#define GP(a) ((a) ? g_mem + (a) : (uint8_t *)0)

static void quad(const uint8_t *a, const uint8_t *b, const uint8_t *c, const uint8_t *e){
    DV v[6]; v[0] = conv(a); v[1] = conv(b); v[2] = conv(c); v[3] = v[0]; v[4] = v[2]; v[5] = conv(e);
    flush_verts(v, 6, 0);
}
static void line(const uint8_t *a, const uint8_t *b){ DV v[2]; v[0] = conv(a); v[1] = conv(b); flush_verts(v, 2, 1); }
static void point(const uint8_t *a){ DV v = conv(a); flush_verts(&v, 1, 2); }
static void sprite(const uint8_t *p0, const uint8_t *p1){
    TV a, b; memcpy(&a, p0, sizeof a); memcpy(&b, p1, sizeof b);
    TV tl = a, tr = a, bl = a, br = b;
    tr.x = b.x; tr.u = b.u; bl.y = b.y; bl.v = b.v;
    quad((uint8_t *)&tl, (uint8_t *)&tr, (uint8_t *)&br, (uint8_t *)&bl);
}
/* CP1 (PC dx11_draw.cpp ResolveClipCodes, FillMissingCarNormals): the game's clipper appends the corners of the polygons it cuts to
 * the EAGL vertex array after the model's own vertices (index >= E+4) with position, colour and UV, never the specular dword that
 * carries the car normal (runtime/pu_paint.c): those slots keep the codes of an earlier, larger batch, the cut polygons near the
 * camera shade wrong. A copy of a model corner takes that corner's code; a corner made on the cut, or any corner without a code,
 * takes the nearest one's on screen. */
static void car_clip_normals(uint32_t vba, const uint8_t *vb, const uint8_t *ib, DV *o, int nv){
    const uint32_t eagl = MR32(0x0069E0D4u);
    if (eagl && vba == eagl + 0x434u){
        const int orig = (int)MR32(eagl + 4);
        if (orig > 0 && orig <= 8192){
            int cut = 0;
            for (int i = 0; i < nv; i++){
                const int idx = (int)idx_at(ib, i);
                if (idx < orig) continue;
                float p[3]; memcpy(p, vb + idx * g_vstride, 12);
                o[i].specular = 0;
                for (int j = 0; j < orig; j++){
                    float q[3]; memcpy(q, vb + j * g_vstride, 12);
                    if (q[0] == p[0] && q[1] == p[1] && q[2] == p[2]){ memcpy(&o[i].specular, vb + j * g_vstride + 20, 4); break; }
                }
                cut++;
            }
            static int logs = 3;
            if (cut && logs > 0){ logs--; fprintf(stderr, "[paint] clipped car batch: %d of %d corners past the %d model vertices\n", cut, nv, orig); }
        }
    }
    int valid = 0, missing = 0;
    for (int i = 0; i < nv; i++){ if (o[i].specular & 0xFFu) valid++; else missing++; }
    if (!missing || !valid) return;
    for (int i = 0; i < nv; i++){
        if (o[i].specular & 0xFFu) continue;
        float best = 3.4e38f; int bi = -1;
        for (int j = 0; j < nv; j++){
            if (!(o[j].specular & 0xFFu) || j == i) continue;
            const float dx = o[j].x - o[i].x, dy = o[j].y - o[i].y, d2 = dx * dx + dy * dy;
            if (d2 < best){ best = d2; bi = j; }
        }
        if (bi >= 0) o[i].specular = o[bi].specular & 0x00FFFFFFu;
    }
}
static uint32_t g_pv_vb, g_pv_ib; static int g_pv_count, g_pv_slot;
static float g_pv_uv[MAX_VERTS * 2], g_pv_xy[MAX_VERTS * 2]; static int g_pv_nv;
/* the game's reflection pass over a car page draws the same vertices again. Same buffers and triangle count are not enough: the
 * game's projected layers (tree shadows, lamps) and car shadows draw the same vertices too, and taken for the reflection they
 * were masked off the paint, so they darkened only the glass and the lamp boxes. The reflection layer's apply (00445520, pu_ext.c)
 * arms the next draw. */
static int g_refl_armed;
void r_reflection_next(void){ g_refl_armed = 1; }
/* The game's projected tree shadow (a dark texture drawn over the car's paint-page meshes only) left the grilles, lamps and wheels
 * lit and laid its pattern on the glass as soot. Instead each car's shadow cover is measured from the layer (its texture's alpha
 * and darkness at the vertices) over all its paint-page vertices, and the next frame darkens the whole car by it: the paint-page
 * draws by their page, the car's other draws by screen box and depth. The light goes, the sky's reflection stays. */
typedef struct { int slot; float x0, y0, x1, y1, z0, z1; double n, dark; } CarShade;
#define CAR_SHADES 96   /* paint-page slots drawn in a frame: two a car, up to 32 cars (TRAFFIC2) */
static CarShade g_cs_cur[CAR_SHADES], g_cs_prev[CAR_SHADES]; static int g_ncs_cur, g_ncs_prev;
static int g_cs_dark;     /* PERF2: a record of the last frame darkens (cs_factor < 0.995): else cs_apply has nothing to do */
static CarShade *cs_get(int slot){
    for (int i = 0; i < g_ncs_cur; i++) if (g_cs_cur[i].slot == slot) return &g_cs_cur[i];
    if (g_ncs_cur >= CAR_SHADES) return NULL;
    CarShade *r = &g_cs_cur[g_ncs_cur++]; memset(r, 0, sizeof *r); r->slot = slot;
    r->x0 = r->y0 = r->z0 = 1e30f; r->x1 = r->y1 = r->z1 = -1e30f;
    return r;
}
static float cs_factor(const CarShade *r){
    if (r->n <= 0.0) return 1.0f;
    const float f = 1.0f - (float)(r->dark / r->n);
    return f < 0.45f ? 0.45f : f > 1.0f ? 1.0f : f;
}
static void cs_scale(DV *o, int nv, float f){
    if (f >= 0.995f) return;
    for (int i = 0; i < nv; i++){
        const uint32_t c = o[i].color;
        o[i].color = (c & 0xFF000000u) | (uint32_t)(((c >> 16) & 255) * f) << 16 | (uint32_t)(((c >> 8) & 255) * f) << 8 | (uint32_t)((c & 255) * f);
    }
}
static unsigned g_cs_other;    /* CSLOG: non-paint draws darkened this second */
static void cs_flip(void){
    static int lg = -1; if (lg < 0) lg = getenv("CSLOG") != NULL;
    if (lg && g_frames % 60 == 0){
        float mn = 1.0f; int k = -1;
        for (int i = 0; i < g_ncs_cur; i++){ const float f = cs_factor(&g_cs_cur[i]); if (f < mn){ mn = f; k = i; } }
        fprintf(stderr, "[carshade] frame %ld: %d cars, darkest %.2f (page %d), %u other draws darkened\n", g_frames, g_ncs_cur, mn, k >= 0 ? g_cs_cur[k].slot : 0, g_cs_other);
        g_cs_other = 0;
    }
    memcpy(g_cs_prev, g_cs_cur, sizeof g_cs_cur); g_ncs_prev = g_ncs_cur; g_ncs_cur = 0;
    g_cs_dark = 0; for (int i = 0; i < g_ncs_prev; i++) if (cs_factor(&g_cs_prev[i]) < 0.995f) g_cs_dark = 1;
}
static void cs_box(const DV *o, int nv, float *b){
    for (int i = 0; i < nv; i++){
        if (o[i].x < b[0]) b[0] = o[i].x;
        if (o[i].x > b[1]) b[1] = o[i].x;
        if (o[i].y < b[2]) b[2] = o[i].y;
        if (o[i].y > b[3]) b[3] = o[i].y;
        if (o[i].z < b[4]) b[4] = o[i].z;
        if (o[i].z > b[5]) b[5] = o[i].z;
    }
}
/* a car's own draw: its page's record, or a non-paint draw inside a shaded car's box and depth */
static void cs_apply(DV *o, int nv, int page){
    if (!g_ncs_prev || !g_cs_dark || nv <= 0) return;
    if (page){
        for (int i = 0; i < g_ncs_prev; i++) if (g_cs_prev[i].slot == page){ cs_scale(o, nv, cs_factor(&g_cs_prev[i])); return; }
        return;
    }
    /* car batches only: the car light layer (pu_paint.c, 00446530) puts each vertex's normal into its specular dword */
    for (int i = 0; i < nv; i += 3) if (!(o[i].specular & 0x00FFFFFFu)) return;
    float b[6] = { 1e30f, -1e30f, 1e30f, -1e30f, 1e30f, -1e30f };
    cs_box(o, nv, b);
    for (int i = 0; i < g_ncs_prev; i++){
        const CarShade *r = &g_cs_prev[i];
        const float f = cs_factor(r);
        if (f >= 0.995f) continue;
        const float mx = (r->x1 - r->x0) * 0.15f + 4.0f, my = (r->y1 - r->y0) * 0.15f + 4.0f, mz = (r->z1 - r->z0) * 0.5f + 1e-4f;
        if (b[0] >= r->x0 - mx && b[1] <= r->x1 + mx && b[2] >= r->y0 - my && b[3] <= r->y1 + my && b[4] >= r->z0 - mz && b[5] <= r->z1 + mz){
            cs_scale(o, nv, f); g_cs_other++; return;
        }
    }
}
static void cs_page(const DV *o, int nv, int page){
    CarShade *r = cs_get(page);
    if (!r) return;
    float b[6] = { r->x0, r->x1, r->y0, r->y1, r->z0, r->z1 };
    cs_box(o, nv, b);
    r->x0 = b[0]; r->x1 = b[1]; r->y0 = b[2]; r->y1 = b[3]; r->z0 = b[4]; r->z1 = b[5];
    r->n += nv;
}
/* a texture coordinate's cell under the draw's addressing (0 clamp, 1 repeat, 2 mirror): a car beside the projector reads the
 * clamped edge, not the wrapped-round middle (the shadow came on metres before the car reached it) */
static int shade_cell(float t, int mode){
    if (mode == 0) t = t < 0.0f ? 0.0f : t > 0.9999f ? 0.9999f : t;
    else if (mode == 2){ t = fmodf(fabsf(t), 2.0f); if (t >= 1.0f) t = 1.9999f - t; }
    else t -= floorf(t);
    int k = (int)(t * SHADE_N);
    return k < 0 ? 0 : k >= SHADE_N ? SHADE_N - 1 : k;
}
/* the shadow layer over a page's vertices: how much light it takes, as the game's blend would (alpha over, colour tex x vertex) */
static int cs_shadow(const DV *o, int nv, int bound, int page){
    const uint8_t *g = bound ? g_tex_shade[bound - 1] : NULL;
    if (!g || g_blend != 0) return 0;
    CarShade *r = cs_get(page);
    if (!r) return 1;
    static int lg = -1; if (lg < 0) lg = getenv("CSLOG") != NULL;
    if (lg){ static int n; if (n < 4){ n++; fprintf(stderr, "[carshade] shadow layer tex %d clamp %d %d\n", bound, g_clamp_s, g_clamp_t); } }
    for (int i = 0; i < nv; i++){
        const int cx = shade_cell(o[i].u, g_clamp_s), cy = shade_cell(o[i].v, g_clamp_t);
        const uint32_t c = o[i].color;
        const float va = (float)(c >> 24) / 255.0f, vl = (float)(((c >> 16) & 255) + ((c >> 8) & 255) + (c & 255)) / 765.0f;
        const float ta = g[(cy * SHADE_N + cx) * 2] / 255.0f, tl = g[(cy * SHADE_N + cx) * 2 + 1] / 255.0f;
        r->dark += ta * va * (1.0f - tl * vl);
    }
    return 1;
}
static int pv_same(const DV *o, int nv){
    if (nv != g_pv_nv) return 0;
    for (int i = 0; i < nv; i++)
        if (fabsf(o[i].x - g_pv_xy[i * 2]) > 0.01f || fabsf(o[i].y - g_pv_xy[i * 2 + 1]) > 0.01f) return 0;
    return 1;
}
static void draw_any(const char *n, const uint32_t *a);
void r_draw(const char *n, const uint32_t *a){
    if (g_hud_w0 > 0 && g_race && g_lw != g_hud_w0){
        g_hud_collect = 1; g_hud_lo = 1e30f; g_hud_hi = -1e30f; g_hp_n = 0;
        draw_any(n, a);
        g_hud_collect = 0;
        if (g_hud_hi > g_hud_lo){
            hud_groups();
            g_hud_dx = g_hud_hi - g_hud_lo < 0.9f * (float)g_hud_w0 ? hud_side_dx(g_hud_lo, g_hud_hi) : 0.0f;
            g_hud_xform = 1; g_hp_at = 0;
        }
        /* the HUD clips to the old screen, or to a piece of it (the map): the clip goes along with the piece, the screen's grows */
        const int keep[4] = { g_clip[0], g_clip[1], g_clip[2], g_clip[3] }, keepvalid = g_clipvalid;
        if (g_clipvalid){
            if (g_clip[0] <= 0 && g_clip[2] >= g_hud_w0 - 1){ g_clip[0] = 0; g_clip[2] = g_lw; }
            else if (g_hud_xform){ const int dx = (int)lroundf(hud_side_dx((float)g_clip[0], (float)g_clip[2])); g_clip[0] += dx; g_clip[2] += dx; }
            g_s_scissor_ok = 0;
        }
        draw_any(n, a);
        g_hud_xform = 0;
        if (keepvalid){ memcpy(g_clip, keep, sizeof keep); g_s_scissor_ok = 0; }
        return;
    }
    draw_any(n, a);
}
static void draw_any(const char *n, const uint32_t *a){
    const int count = (int)a[0];
    const int tm = n[4] == 't' && n[7] == 'm';     /* PERF2: drawtrimesh@12, most draws, skips the chain above it */
    if (!tm && !strcmp(n, "drawtri@12")){ DV v[3]; v[0] = conv(GP(a[0])); v[1] = conv(GP(a[1])); v[2] = conv(GP(a[2])); flush_verts(v, 3, 0); return; }
    if (!tm && !strcmp(n, "drawquad@16")){ quad(GP(a[0]), GP(a[1]), GP(a[2]), GP(a[3])); return; }
    if (!tm && !strcmp(n, "drawline@8")){ line(GP(a[0]), GP(a[1])); return; }
    if (!tm && !strcmp(n, "drawpoint@4")){ point(GP(a[0])); return; }
    if (!tm && !strcmp(n, "drawsprite@8")){ sprite(GP(a[0]), GP(a[1])); return; }
    const uint8_t *vb = GP(a[1]);
    if (!vb || count <= 0) return;
    const int vs = g_vstride;
    DV *o = g_scratch; int k = 0;
    if (!tm && !strcmp(n, "drawtrifan@8")){
        for (int i = 1; i < count - 1 && k + 3 <= MAX_VERTS; i++){ o[k++] = conv(vb); o[k++] = conv(vb + i * vs); o[k++] = conv(vb + (i + 1) * vs); }
        flush_verts(o, k, 0); return; }
    if (!tm && !strcmp(n, "drawtristrip@8")){
        for (int i = 0; i < count - 2 && k + 3 <= MAX_VERTS; i++){
            const uint8_t *p0 = vb + i * vs, *p1 = vb + (i + 1) * vs, *p2 = vb + (i + 2) * vs;
            if (i & 1){ o[k++] = conv(p1); o[k++] = conv(p0); } else { o[k++] = conv(p0); o[k++] = conv(p1); }
            o[k++] = conv(p2);
        }
        flush_verts(o, k, 0); return; }
    if (!tm && !strcmp(n, "drawlinestrip@8")){ for (int i = 0; i < count - 1; i++) line(vb + i * vs, vb + (i + 1) * vs); return; }
    if (!tm && !strcmp(n, "drawpointstrip@8")){ for (int i = 0; i < count; i++) point(vb + i * vs); return; }
    const uint8_t *ib = GP(a[2]);
    if (!ib) return;
    { static long gd = -2; if (gd == -2){ const char *e = getenv("GDUMP"); gd = e ? atol(e) : -1; }
      if (gd == g_frames && !strncmp(n, "draw", 4)){
          const int bd = g_bound; const uint32_t m = bd ? g_tex_mean[bd - 1] : 0;
          const DV v0 = conv(VI(vb, GP(a[2]), 0));
          fprintf(stderr, "[gdump] %s tex %d %dx%d paint %d mean %06x a%02x blend %d aref %.2f n %d xy %.0f,%.0f uv %.3f,%.3f col %08x spec %08x\n", n, bd,
                  bd ? g_tex[bd - 1].w : 0, bd ? g_tex[bd - 1].h : 0, bd ? g_tex[bd - 1].paint : 0, m & 0xFFFFFF, m >> 24, g_blend, g_alpharef, count, v0.x, v0.y, v0.u, v0.v, v0.color, v0.specular);
      } }
    if (!strcmp(n, "drawtrimesh@12")){
        int nv = count * 3; if (nv > MAX_VERTS) nv = MAX_VERTS;
        for (int i = 0; i < nv; i++) o[i] = conv(VI(vb, ib, i));
        const int bound = tan_substitute(g_bound);
        const int paintable = (g_race || MR32(0x0065B928u)) && !g_cap;
        const int armed = g_refl_armed; g_refl_armed = 0;
        const int bp = bound && g_tex[bound - 1].paint != 4 ? g_tex[bound - 1].paint : 0;   /* the rim's page (4) is no paint page */
        const int again = armed && paintable && bound && !bp && g_pv_slot && g_pv_vb == a[1] && g_pv_ib == a[2] && g_pv_count == count && pv_same(o, nv);
        if (paintable && bound && (bp || again)) car_clip_normals(a[1], vb, ib, o, nv);
        if (paintable && bound && bp == 2) glass_log(bound, o, nv, 2);
        if (paintable && bound && bp){
            g_pv_vb = a[1]; g_pv_ib = a[2]; g_pv_count = count; g_pv_slot = bound; g_pv_nv = nv;
            if (g_race){ cs_page(o, nv, bound); cs_apply(o, nv, bound); }
            for (int i = 0; i < nv; i++){ g_pv_uv[i * 2] = o[i].u; g_pv_uv[i * 2 + 1] = o[i].v; g_pv_xy[i * 2] = o[i].x; g_pv_xy[i * 2 + 1] = o[i].y; }
        }
        else if (again){
            if (!cube_off()){
                for (int i = 0; i < nv; i++){ o[i].rect[0] = g_pv_uv[i * 2]; o[i].rect[1] = g_pv_uv[i * 2 + 1]; o[i].rect[2] = 0.0f; o[i].rect[3] = 7.0f; }
                g_mask_slot = g_pv_slot;
            }
            glass_log(bound, o, nv, 1);
            if (g_race) cs_apply(o, nv, g_pv_slot);
            flush_verts(o, nv, 0);
            g_mask_slot = 0;
            return;
        }
        else {
            /* another layer over the same vertices keeps the record: the reflection may come after it */
            if (paintable && g_pv_slot && g_pv_vb == a[1] && g_pv_ib == a[2] && g_pv_count == count && pv_same(o, nv)){
                glass_log(bound, o, nv, 0);
                if (g_race && cs_shadow(o, nv, bound, g_pv_slot)) return;     /* the car's shadow layer: measured, not drawn */
            }
            else {
                g_pv_vb = 0;
                if (g_race && paintable) cs_apply(o, nv, 0);
            }
        }
        flush_verts(o, nv, 0); return; }
    if (!strcmp(n, "drawtrifan@12")){
        if (count < 3) return;
        DV c = conv(VI(vb, ib, 0));
        for (int i = 0; i < count - 2 && k + 3 <= MAX_VERTS; i++){ o[k++] = c; o[k++] = conv(VI(vb, ib, i + 1)); o[k++] = conv(VI(vb, ib, i + 2)); }
        flush_verts(o, k, 0); return; }
    if (!strcmp(n, "drawtristrip@12")){
        for (int i = 0; i < count - 2 && k + 3 <= MAX_VERTS; i++){
            if (i & 1){ o[k++] = conv(VI(vb, ib, i + 1)); o[k++] = conv(VI(vb, ib, i)); }
            else { o[k++] = conv(VI(vb, ib, i)); o[k++] = conv(VI(vb, ib, i + 1)); }
            o[k++] = conv(VI(vb, ib, i + 2));
        }
        flush_verts(o, k, 0); return; }
    if (!strcmp(n, "drawquadmesh@12")){ for (int i = 0; i < count; i++) quad(VI(vb, ib, i * 4), VI(vb, ib, i * 4 + 1), VI(vb, ib, i * 4 + 2), VI(vb, ib, i * 4 + 3)); return; }
    if (!strcmp(n, "drawlinemesh@12")){ for (int i = 0; i < count; i++) line(VI(vb, ib, i * 2), VI(vb, ib, i * 2 + 1)); return; }
    if (!strcmp(n, "drawlinestrip@12")){ for (int i = 0; i < count - 1; i++) line(VI(vb, ib, i), VI(vb, ib, i + 1)); return; }
    if (!strcmp(n, "drawpointmesh@12")){ for (int i = 0; i < count; i++) point(VI(vb, ib, i)); return; }
    if (!strcmp(n, "drawspritemesh@12")){ for (int i = 0; i < count; i++) sprite(VI(vb, ib, i * 2), VI(vb, ib, i * 2 + 1)); return; }
}

/* ---- textures (dx11_texture.cpp) ---- */
static int mip_count(int w, int h){ int n = 1; while (w > 1 || h > 1){ w = w > 1 ? w / 2 : 1; h = h > 1 ? h / 2 : 1; n++; } return n; }
uint32_t r_talloc(int w, int h, int fmt, int flags, int mips){
    (void)flags; (void)mips;
    int slot = -1;
    for (int i = 0; i < LFB_SLOT; i++) if (!g_tex[i].used){ slot = i; break; }
    if (slot < 0 || w <= 0 || h <= 0) return 0;
    Tex *t = &g_tex[slot];
    memset(t, 0, sizeof *t);
    t->used = 1; t->w = w; t->h = h; t->fmt = fmt; t->levels = mip_count(w, h); t->seg = -1;
    cmd_room(6);
    uint32_t *c = g_cmd + g_ncmd; g_ncmd += 5;
    c[0] = C_TEX_CREATE; c[1] = (uint32_t)slot + 1; c[2] = (uint32_t)w; c[3] = (uint32_t)h; c[4] = (uint32_t)t->levels;
    return (uint32_t)slot + 1;
}
static void tan_free(int slot);
static void tan_reset(void);
static void night_win_free(int slot);
static void night_win_reset(void);
static void tex_destroy(int slot){
    if (!g_tex[slot].used) return;
    g_tex[slot].used = 0;
    /* the page frees it after this segment's draws */
    cmd_room(3);
    g_cmd[g_ncmd++] = C_TEX_DESTROY; g_cmd[g_ncmd++] = (uint32_t)slot + 1;
}
void r_tfree(uint32_t t){
    if (!t || t >= LFB_SLOT + 1u) return;
    if ((int)t == g_bound) g_bound = 0;
    glass_flush();
    close_draw();
    tan_free((int)t - 1);
    night_win_free((int)t - 1);
    tex_destroy((int)t - 1);
}
void pu_text_reset(int free_handles);
void r_treset(void){
    glass_flush();
    close_draw();
    pu_text_reset(0);
    for (int i = 0; i < LFB_SLOT; i++) tex_destroy(i);
    g_bound = 0;
    tan_reset();
    night_win_reset();
}
void r_settexture(uint32_t t){ g_bound = (t && t < LFB_SLOT + 1u && g_tex[t - 1].used) ? (int)t : 0; }

static void to_rgba(const void *src, uint32_t *dst, int w, int h, int fmt){
    const int n = w * h;
    switch (fmt){
    case 3: case 11: case 0: case 10:
        for (int i = 0; i < n; i++){
            uint16_t c = ((const uint16_t *)src)[i];
            uint32_t a = (fmt == 11) ? 0xFF : ((c & 0x8000) ? 0xFF : 0);
            uint32_t r = ((c >> 10) & 0x1F) * 255 / 31, g = ((c >> 5) & 0x1F) * 255 / 31, b = (c & 0x1F) * 255 / 31;
            dst[i] = a << 24 | b << 16 | g << 8 | r;
        }
        break;
    case 4: case 1: case 9:
        for (int i = 0; i < n; i++){
            uint16_t c = ((const uint16_t *)src)[i];
            uint32_t r = ((c >> 11) & 0x1F) * 255 / 31, g = ((c >> 5) & 0x3F) * 255 / 63, b = (c & 0x1F) * 255 / 31;
            dst[i] = 0xFF000000u | b << 16 | g << 8 | r;
        }
        break;
    case 7: case 2:
        for (int i = 0; i < n; i++){
            uint16_t c = ((const uint16_t *)src)[i];
            uint32_t a = ((c >> 12) & 0xF) * 17, r = ((c >> 8) & 0xF) * 17, g = ((c >> 4) & 0xF) * 17, b = (c & 0xF) * 17;
            dst[i] = a << 24 | b << 16 | g << 8 | r;
        }
        break;
    case 8:
        for (int i = 0; i < n; i++){
            uint8_t c = ((const uint8_t *)src)[i];
            uint32_t a = ((c >> 4) & 0xF) * 17, l = (c & 0xF) * 17;
            dst[i] = a << 24 | l << 16 | l << 8 | l;
        }
        break;
    case 5:
        for (int i = 0; i < n; i++){
            const uint8_t *p = (const uint8_t *)src + i * 3;
            dst[i] = 0xFF000000u | (uint32_t)p[2] | (uint32_t)p[1] << 8 | (uint32_t)p[0] << 16;
        }
        break;
    default:
        for (int i = 0; i < n; i++){
            uint32_t c = ((const uint32_t *)src)[i];
            dst[i] = (c & 0xFF00FF00u) | ((c & 0x00FF0000u) >> 16) | ((c & 0xFFu) << 16);
        }
        break;
    }
}
static void classify(const uint32_t *px, int n, int *cutout, int *clear_, int *mid_, int *solid_){
    int clear = 0, solid = 0, mid = 0;
    for (int i = 0; i < n; i++){
        unsigned a = px[i] >> 24;
        if (a < 8) clear++; else if (a >= 128) solid++; else mid++;
    }
    *clear_ = clear; *mid_ = mid; *solid_ = solid;
    *cutout = !(!clear || !solid || mid * 20 > n || clear * 12 < n);
}
static int edge_opaque(const uint32_t *px, int w, int h, int e){
    int n = 0;
    if (e < 2){ const uint32_t *row = px + (e ? (h - 1) * w : 0); for (int x = 0; x < w; x++) n += (row[x] >> 24) >= 8; }
    else { const int x = e == 2 ? 0 : w - 1; for (int y = 0; y < h; y++) n += (px[y * w + x] >> 24) >= 8; }
    return n;
}
static void clear_border(uint32_t *px, int w, int h){
    if (w < 4 || h < 4) return;
    const int top = edge_opaque(px, w, h, 0), bot = edge_opaque(px, w, h, 1), l = edge_opaque(px, w, h, 2), r = edge_opaque(px, w, h, 3);
    if (top * 8 < w) for (int x = 0; x < w; x++) px[x] &= 0x00FFFFFFu;
    if (bot * 8 < w) for (int x = 0; x < w; x++) px[(h - 1) * w + x] &= 0x00FFFFFFu;
    if (l * 8 < h) for (int y = 0; y < h; y++) px[y * w] &= 0x00FFFFFFu;
    if (r * 8 < h) for (int y = 0; y < h; y++) px[y * w + w - 1] &= 0x00FFFFFFu;
}
/* flood the nearest opaque RGB into the A=0 texels, frontier by frontier */
static void dilate(uint32_t *px, int w, int h){
    const int n = w * h;
    int any_clear = 0, any_solid = 0;
    for (int i = 0; i < n && !(any_clear && any_solid); i++){ if (px[i] >> 24) any_solid = 1; else any_clear = 1; }
    if (!any_clear || !any_solid) return;
    uint8_t *has = malloc((size_t)n), *queued = calloc((size_t)n, 1);
    int *fr = malloc((size_t)n * sizeof(int)), *nx = malloc((size_t)n * sizeof(int));
    uint32_t *val = malloc((size_t)n * 4);
    for (int i = 0; i < n; i++) has[i] = (px[i] >> 24) != 0;
    static const int dx[8] = { -1, -1, -1, 0, 0, 1, 1, 1 }, dy[8] = { -1, 0, 1, -1, 1, -1, 0, 1 };
    int nf = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++){
        const int i = y * w + x;
        if (has[i]) continue;
        for (int k = 0; k < 8; k++){
            const int xx = x + dx[k], yy = y + dy[k];
            if (xx >= 0 && yy >= 0 && xx < w && yy < h && has[yy * w + xx]){ fr[nf++] = i; queued[i] = 1; break; }
        }
    }
    const int limit = w > h ? w : h;
    for (int pass = 0; pass < limit && nf; pass++){
        for (int f = 0; f < nf; f++){
            const int i = fr[f], x = i % w, y = i / w;
            unsigned r = 0, g = 0, b = 0, c = 0;
            for (int k = 0; k < 8; k++){
                const int xx = x + dx[k], yy = y + dy[k];
                if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                const int j = yy * w + xx;
                if (!has[j]) continue;
                const uint32_t p = px[j];
                r += p & 255; g += (p >> 8) & 255; b += (p >> 16) & 255; c++;
            }
            val[f] = (px[i] & 0xFF000000u) | (b / c) << 16 | (g / c) << 8 | (r / c);
        }
        for (int f = 0; f < nf; f++){ px[fr[f]] = val[f]; has[fr[f]] = 1; }
        int nn = 0;
        for (int f = 0; f < nf; f++){
            const int i = fr[f], x = i % w, y = i / w;
            for (int k = 0; k < 8; k++){
                const int xx = x + dx[k], yy = y + dy[k];
                if (xx < 0 || yy < 0 || xx >= w || yy >= h) continue;
                const int j = yy * w + xx;
                if (has[j] || queued[j]) continue;
                queued[j] = 1; nx[nn++] = j;
            }
        }
        int *t = fr; fr = nx; nx = t; nf = nn;
    }
    free(has); free(queued); free(fr); free(nx); free(val);
}
static void downsample(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh){
    for (int y = 0; y < dh; y++){
        const int y0 = (2 * y) * sw, y1 = (sh > 1) ? (2 * y + 1) * sw : y0;
        for (int x = 0; x < dw; x++){
            const int x0 = 2 * x, x1 = (sw > 1) ? x0 + 1 : x0;
            unsigned aR = 0, aG = 0, aB = 0, aA = 0, sR = 0, sG = 0, sB = 0;
            const int idx[4] = { y0 + x0, y0 + x1, y1 + x0, y1 + x1 };
            for (int i = 0; i < 4; i++){
                const uint32_t p = src[idx[i]];
                const unsigned r = p & 255, g = (p >> 8) & 255, b = (p >> 16) & 255, a = p >> 24;
                aR += r * a; aG += g * a; aB += b * a; sR += r; sG += g; sB += b; aA += a;
            }
            const unsigned r = aA ? aR / aA : sR / 4, g = aA ? aG / aA : sG / 4, b = aA ? aB / aA : sB / 4;
            dst[y * dw + x] = (aA / 4) << 24 | b << 16 | g << 8 | r;
        }
    }
}
/* one level's pixels into the segment; a texture this segment drew with waits for the next */
static void tex_write(int slot, int level, int x, int y, int w, int h, const uint32_t *px){
    const uint32_t bytes = (uint32_t)w * (uint32_t)h * 4u;
    if (bytes > UP_BYTES){
        /* a picture over the upload area (the loading screen of a 3584x2064 window: 30 MB) goes in strips of rows (PERF-MAC1: it was left out) */
        const int rows = (int)(UP_BYTES / 2u / ((uint32_t)w * 4u));
        if (rows < 1){ fprintf(stderr, "[gpu] upload of %ux%u is too big\n", w, h); return; }
        for (int r = 0; r < h; r += rows) tex_write(slot, level, x, y + r, w, h - r < rows ? h - r : rows, px + (size_t)r * (size_t)w);
        return;
    }
    if (g_tex[slot].seg == g_seg_serial || g_nup + bytes > UP_BYTES) seg_publish(0);
    cmd_room(9);
    memcpy(g_up + g_nup, px, bytes);
    uint32_t *c = g_cmd + g_ncmd; g_ncmd += 8;
    c[0] = C_TEX_WRITE; c[1] = (uint32_t)slot + 1; c[2] = (uint32_t)level; c[3] = (uint32_t)x; c[4] = (uint32_t)y; c[5] = (uint32_t)w; c[6] = (uint32_t)h; c[7] = g_nup;
    g_nup += bytes;
}
/* UP1 (docs/tasks/UP1-texture-uploads.md): the menus give the driver the same pictures again and again, up to 2000 levels a second. A picture
 * its texture already holds is not sent: sum is that of the last whole one, 0 = not known (new, or a part of it was written).
 * TEXSAME=0: all of them are sent */
static uint64_t pixel_sum(const void *px, size_t bytes){
    static int on = -1; if (on < 0){ const char *e = getenv("TEXSAME"); on = !(e && *e == '0'); }
    if (!on) return 0;
    const uint8_t *p = px; uint64_t s = 0x9E3779B97F4A7C15ull ^ bytes, v;
    for (; bytes >= 8; p += 8, bytes -= 8){ memcpy(&v, p, 8); s = (s ^ v) * 0xD6E8FEB86659FD93ull; s ^= s >> 32; }
    if (bytes){ v = 0; memcpy(&v, p, bytes); s = (s ^ v) * 0xD6E8FEB86659FD93ull; s ^= s >> 32; }
    return s ? s : 1;
}
static void upload_chain(int slot, uint32_t *mip0){
    int w = g_tex[slot].w, h = g_tex[slot].h;
    const uint64_t sum = pixel_sum(mip0, (size_t)w * (size_t)h * 4u);
    if (sum && sum == g_tex[slot].sum) return;
    g_tex[slot].sum = sum;
    const int levels = g_tex[slot].levels;
    tex_write(slot, 0, 0, 0, w, h, mip0);
    if (levels <= 1) return;
    uint32_t *src = mip0; int free_src = 0;
    for (int l = 1; l < levels; l++){
        const int dw = w > 1 ? w / 2 : 1, dh = h > 1 ? h / 2 : 1;
        uint32_t *dst = malloc((size_t)dw * dh * 4);
        downsample(src, w, h, dst, dw, dh);
        tex_write(slot, l, 0, 0, dw, dh, dst);
        if (free_src) free(src);
        src = dst; free_src = 1; w = dw; h = dh;
    }
    if (free_src) free(src);
}
/* ---- HZ4: the NFS4 animated textures of a converted track, GameData/Track/<track>.tan (PC wrapper tex_anim.cpp).
 * "TAN1", count, then per entry: tag[4], kind (1 frames, 2 scroll), frames, delay (1/64 s), float scroll (v per 1/64 s),
 * w, h, then BGRA of frames 1..n-1. An upload of the base texture brings its other frames along as extra slots. ---- */
#define TAN_FRAMES 8
typedef struct { char tag[4]; int kind, frames, delay; float scroll; int w, h; uint8_t *px; } TanEntry;
static TanEntry *g_tan; static int g_ntan, g_tan_loaded;
static char g_tan_track[64], g_tex_name[12];
static short g_tan_of[MAX_TEX], g_tan_slot[MAX_TEX][TAN_FRAMES];    /* entry + 1; frame slot + 1 */
int fileio_resolve_game(const char *win, char *out, size_t outsz);
void r_tex_name(const char *name){ snprintf(g_tex_name, sizeof g_tex_name, "%s", name); }
static uint32_t tan_ticks(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint32_t)(t.tv_sec * 64 + t.tv_nsec / 15625000); }
static void tan_load(void){
    const char *track = (const char *)(g_mem + 0x00657444u);
    if (g_tan_loaded && !strncmp(track, g_tan_track, sizeof g_tan_track - 1)) return;
    for (int i = 0; i < g_ntan; i++) free(g_tan[i].px);
    free(g_tan); g_tan = NULL; g_ntan = 0;
    snprintf(g_tan_track, sizeof g_tan_track, "%s", track);
    g_tan_loaded = 1;
    char win[128], path[1024];
    snprintf(win, sizeof win, "GameData\\Track\\%s.tan", g_tan_track);
    FILE *f = fileio_resolve_game(win, path, sizeof path) ? fopen(path, "rb") : NULL;
    if (!f) return;
    char magic[4]; uint32_t count = 0;
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "TAN1", 4) && fread(&count, 4, 1, f) == 1 && count < 1024){
        g_tan = calloc(count ? count : 1, sizeof *g_tan);
        for (uint32_t i = 0; i < count; i++){
            TanEntry *e = &g_tan[g_ntan];
            uint8_t kind, frames; uint16_t delay, w, h;
            if (fread(e->tag, 1, 4, f) != 4 || fread(&kind, 1, 1, f) != 1 || fread(&frames, 1, 1, f) != 1 || fread(&delay, 2, 1, f) != 1 ||
                fread(&e->scroll, 4, 1, f) != 1 || fread(&w, 2, 1, f) != 1 || fread(&h, 2, 1, f) != 1 ||
                frames < 1 || frames > TAN_FRAMES || !w || !h || w > 1024 || h > 1024) break;
            e->kind = kind; e->frames = frames; e->delay = delay ? delay : 1; e->w = w; e->h = h;
            const size_t bytes = (size_t)(frames - 1) * w * h * 4;
            e->px = malloc(bytes ? bytes : 1);
            if (bytes && fread(e->px, 1, bytes, f) != bytes){ free(e->px); e->px = NULL; break; }
            g_ntan++;
        }
    }
    fclose(f);
    fprintf(stderr, "[hs] %s: %d animated textures\n", win, g_ntan);
}
static void tan_free(int slot){
    for (int k = 0; k < TAN_FRAMES; k++){
        if (g_tan_slot[slot][k]) tex_destroy(g_tan_slot[slot][k] - 1);
        g_tan_slot[slot][k] = 0;
    }
    g_tan_of[slot] = 0;
}
static void tan_upload(int slot){
    if (g_tan_of[slot]) tan_free(slot);
    if (!g_tex_name[0] || g_tex_name[0] == '?') return;
    tan_load();
    const int w = g_tex[slot].w, h = g_tex[slot].h;
    for (int i = 0; i < g_ntan; i++){
        const TanEntry *e = &g_tan[i];
        if (memcmp(e->tag, g_tex_name, 4)) continue;
        if (w > e->w || h > e->h || e->w % w || e->h % h) return;
        g_tan_of[slot] = (short)(i + 1);
        const int fx = e->w / w, fy = e->h / h;
        for (int k = 1; k < e->frames; k++){
            const uint8_t *src = e->px + (size_t)(k - 1) * e->w * e->h * 4;
            const uint32_t t = r_talloc(w, h, g_tex[slot].fmt, 0, 0);
            if (!t) return;
            uint32_t *px = malloc((size_t)w * h * 4);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++){       /* box filter down to the uploaded size; BGRA -> RGBA */
                uint32_t acc[4] = { 0, 0, 0, 0 };
                for (int j = 0; j < fy; j++) for (int m = 0; m < fx; m++){
                    const uint8_t *p = src + ((size_t)(y * fy + j) * e->w + x * fx + m) * 4;
                    for (int c = 0; c < 4; c++) acc[c] += p[c];
                }
                const uint32_t d = (uint32_t)(fx * fy);
                px[y * w + x] = (acc[2] / d) | (acc[1] / d) << 8 | (acc[0] / d) << 16 | (acc[3] / d) << 24;
            }
            g_tex[t - 1].cutout = g_tex[slot].cutout; g_tex[t - 1].keyed = g_tex[slot].keyed;
            upload_chain((int)t - 1, px);
            free(px);
            g_tan_slot[slot][k] = (short)t;
        }
        return;
    }
}
static void tan_reset(void){ memset(g_tan_of, 0, sizeof g_tan_of); memset(g_tan_slot, 0, sizeof g_tan_slot); g_tan_loaded = 0; }
static int tan_substitute(int bound){
    if (!bound || !g_tan_of[bound - 1]) return bound;
    const TanEntry *e = &g_tan[g_tan_of[bound - 1] - 1];
    if (e->kind != 1 || e->frames < 2) return bound;
    const int k = (int)((tan_ticks() / (uint32_t)e->delay) % (uint32_t)e->frames);
    const int t = k ? g_tan_slot[bound - 1][k] : 0;
    return t ? t : bound;
}
static float tan_voffset(int bound){
    if (!bound || !g_tan_of[bound - 1]) return 0.0f;
    const TanEntry *e = &g_tan[g_tan_of[bound - 1] - 1];
    return e->kind == 2 ? (float)(tan_ticks() & 0x3FF) * e->scroll : 0.0f;     /* whole repeats at the wrap */
}
/* ---- NIGHT3: the lit windows of a converted NFS4 track (runtime/pu_night.c windows_parse, tools/night_colours.py window_maps).
 * Per wall texture (its DTEX name: the FSH tag) a window map: the lit window's colour, alpha on the panes that NFS4's night
 * textures cut open. One texture slot per map (mips as every texture), made when its wall is uploaded; bound as the wall
 * draws' second texture while the track's night k is above 0 (game_state), renderer.ts shade_ lays it over the lit wall by k
 * (emissive, before the fog). By day nothing is bound and nothing changes.
 * NIGHT4 (mode 1, r_night_daymaps): a night track's day texture, the same way under its name; bound while k is below 1,
 * shade_ takes its colour for the texture's by 1 - k (lit like the texture; the texture's own alpha stays). ---- */
typedef struct { char tag[4]; int w, h, slot, mode; uint32_t *rgba; } NightWin;
static NightWin *g_nw;
static char g_nw_tag[MAX_TEX][4];          /* each slot's DTEX name, as uploaded */
static short g_nw_of[MAX_TEX];             /* its window map + 1 */
static int night_win_find(const char *tag){
    for (int i = 0; i < g_nnw; i++) if (!memcmp(g_nw[i].tag, tag, 4)) return i + 1;
    return 0;
}
static int night_win_make(NightWin *e){
    if (e->slot && g_tex[e->slot - 1].used) return e->slot;
    const uint32_t t = r_talloc(e->w, e->h, 6, 0, 0);
    if (!t) return 0;
    memset(g_nw_tag[t - 1], 0, 4); g_nw_of[t - 1] = 0;
    upload_chain((int)t - 1, e->rgba);
    e->slot = (int)t;
    return e->slot;
}
/* a wall of the map's shape under its name: the map (a stale name on another picture keeps none) */
static int night_win_match(int slot){
    const int i = g_nnw && g_nw_tag[slot][0] ? night_win_find(g_nw_tag[slot]) : 0;
    if (!i) return 0;
    NightWin *e = &g_nw[i - 1];
    if (g_tex[slot].w * e->h != g_tex[slot].h * e->w || !night_win_make(e)) return 0;
    return i;
}
/* NIGHT4: the day backdrop of tools/day_sky.py (the sky's textures come without a DTEX name): the lowest blue bit of row 0's
 * first 32 texels (transparent sky) spells NHZ4 */
static int g_horz_mark;
static int horz_marked(const uint32_t *rgba, int w, int h){
    if (w < 32 || h < 2) return 0;
    uint32_t m = 0; for (int k = 0; k < 32; k++) m |= ((rgba[k] >> 16) & 1u) << k;
    return m == 0x4E485A34u;
}
static void night_win_upload(int slot){
    memset(g_nw_tag[slot], 0, 4);
    if (g_horz_mark) memcpy(g_nw_tag[slot], "horz", 4);
    else if (g_tex_name[0] && g_tex_name[0] != '?') memcpy(g_nw_tag[slot], g_tex_name, 4);
    const int had = g_nw_of[slot];
    g_nw_of[slot] = (short)night_win_match(slot);
    if (g_nw_of[slot] && !had){ static int lg = -1; if (lg < 0){ const char *e = getenv("NIGHTWIN_LOG"); lg = e && *e && *e != '0'; }
        if (lg) fprintf(stderr, "[night] window map %.4s on texture %d (%dx%d)\n", g_nw_tag[slot], slot + 1, g_tex[slot].w, g_tex[slot].h); }
}
static void night_win_free(int slot){ g_nw_of[slot] = 0; memset(g_nw_tag[slot], 0, 4); }
static void night_win_reset(void){
    memset(g_nw_of, 0, sizeof g_nw_of); memset(g_nw_tag, 0, sizeof g_nw_tag);
    for (int i = 0; i < g_nnw; i++) g_nw[i].slot = 0;             /* r_treset destroyed them with the rest */
}
static int night_win_bind(int tex, int *mode){
    const int i = g_nw_of[tex - 1];
    if (!(i && g_nw[i - 1].slot && g_tex[g_nw[i - 1].slot - 1].used)) return 0;
    *mode = g_nw[i - 1].mode;
    return g_nw[i - 1].slot;
}
/* n maps { char tag[4], u16 w, u16 h, w x h BGRA } added to the list as mode `mode`; the count added */
static int night_maps_add(int n, const uint8_t *maps, int mode){
    NightWin *nw = realloc(g_nw, (size_t)(g_nnw + n) * sizeof *g_nw);
    if (!nw) return 0;
    g_nw = nw;
    const uint8_t *p = maps;
    int added = 0;
    for (int i = 0; i < n; i++){
        NightWin *e = &g_nw[g_nnw];
        memset(e, 0, sizeof *e);
        memcpy(e->tag, p, 4); e->w = p[4] | p[5] << 8; e->h = p[6] | p[7] << 8; e->mode = mode; p += 8;
        const int px = e->w * e->h;
        if ((e->rgba = malloc((size_t)px * 4))){
            for (int k = 0; k < px; k++){ const uint8_t *q = p + k * 4; e->rgba[k] = (uint32_t)q[2] | (uint32_t)q[1] << 8 | (uint32_t)q[0] << 16 | (uint32_t)q[3] << 24; }
            g_nnw++; added++;
        }
        p += (size_t)px * 4;
    }
    return added;
}
static int night_maps_rematch(void){
    int early = 0;
    for (int s = 0; s < LFB_SLOT; s++) if (g_tex[s].used && (g_nw_of[s] = (short)night_win_match(s))) early++;
    return early;
}
/* from runtime/pu_night.c: n maps { char tag[4], u16 w, u16 h, w x h BGRA } (checked there), or none */
void r_night_windows(int n, const uint8_t *maps, float gain){
    if (g_nnw){ glass_flush(); close_draw(); }
    for (int i = 0; i < g_nnw; i++){
        if (g_nw[i].slot && g_tex[g_nw[i].slot - 1].used) tex_destroy(g_nw[i].slot - 1);
        free(g_nw[i].rgba);
    }
    free(g_nw); g_nw = NULL; g_nnw = 0;
    memset(g_nw_of, 0, sizeof g_nw_of);
    g_nw_gain = gain;
    if (n <= 0 || !maps) return;
    night_maps_add(n, maps, 0);
    /* walls uploaded before the track's CRP was read */
    const int early = night_maps_rematch();
    fprintf(stderr, "[night] window maps: %d (%d walls uploaded already)\n", g_nnw, early);
}
/* NIGHT4 (runtime/pu_night.c windows_parse): a night track's day textures, added to the maps (r_night_windows clears them) */
void r_night_daymaps(int n, const uint8_t *maps){
    if (n <= 0 || !maps) return;
    glass_flush(); close_draw();
    const int got = night_maps_add(n, maps, 1);
    const int early = night_maps_rematch();
    fprintf(stderr, "[night] day textures: %d (%d uploaded already)\n", got, early);
}
int paint_map(uint32_t data, int w, int h, int fmt, uint8_t *rg);
static long g_frames;
/* GLASSLOG=1 (debug): the car glass pages' draws and the game's reflection pass over the car pages, each new kind once: texture,
 * its mean colour, states, vertex colour, screen box */
static void glass_log(int bound, const DV *o, int nv, int refl){
    static int on = -1; static long last;
    if (on < 0){ const char *e = getenv("GLASSLOG"); on = e && *e && *e != '0'; }
    if (!on || !g_race) return;
    /* each new kind of pass once: texture, blend, alpha reference */
    static uint32_t seen[256]; static int nseen;
    const uint32_t key = (uint32_t)bound << 8 | (uint32_t)g_blend << 4 | (uint32_t)refl << 1 | (g_alpharef > 0.0f) | (refl == 2 ? (uint32_t)(g_frames / 600) << 20 : 0u);
    for (int i = 0; i < nseen; i++) if (seen[i] == key) return;
    if (nseen >= 256) return;
    seen[nseen++] = key; (void)last;
    double r = 0, g = 0, b = 0, a = 0;
    for (int i = 0; i < nv; i++){ const uint32_t cl = o[i].color; a += cl >> 24; r += (cl >> 16) & 255; g += (cl >> 8) & 255; b += cl & 255; }
    if (nv){ r /= nv; g /= nv; b /= nv; a /= nv; }
    const uint32_t m = bound ? g_tex_mean[bound - 1] : 0;
    float x0 = 1e30f, x1 = -1e30f, y0 = 1e30f, y1 = -1e30f;
    for (int i = 0; i < nv; i++){ x0 = fminf(x0, o[i].x); x1 = fmaxf(x1, o[i].x); y0 = fminf(y0, o[i].y); y1 = fmaxf(y1, o[i].y); }
    fprintf(stderr, "[glass] %s frame %ld tick %u: tex %d %dx%d keyed %d mean %02x%02x%02x a%02x | blend %d zw %d aref %.2f hard %d fog %d cube %d | verts %d argb %.0f %.0f %.0f %.0f | box %.0f..%.0f x %.0f..%.0f\n",
            refl == 2 ? "glass page" : refl ? "reflection" : "other", g_frames, MR32(0x00606AC4u), bound, bound ? g_tex[bound - 1].w : 0, bound ? g_tex[bound - 1].h : 0, bound ? g_tex[bound - 1].keyed : 0,
            (m >> 16) & 255, (m >> 8) & 255, m & 255, m >> 24, g_blend, g_zwrite, g_alpharef, hard_wanted(), g_fogon, g_cube_faces, nv, a, r, g, b, x0, x1, y0, y1);
}
/* LANE1: a redrawn road marking (_mod tools/track/lane_textures.py): the lowest blue bit of row 0's first 32 texels spells LANE.
 * Under MSAA its alpha becomes sample coverage (the renderer's pipe bit 19): soft edges whatever order the road and the lanes are
 * drawn in. Without MSAA it stays a hard cutout. LANESOFT=0 off. */
static int lane_marked(const uint32_t *rgba, int w, int h){
    static int on = -1; if (on < 0){ const char *e = getenv("LANESOFT"); on = !(e && *e == '0'); }
    if (!on || w != 128 || h != 128) return 0;
    uint32_t m = 0; for (int k = 0; k < 32; k++) m |= ((rgba[k] >> 16) & 1u) << k;
    return m == 0x4C414E45u;
}
void r_tupdate(uint32_t t, uint32_t data, int palette){
    (void)palette;
    if (!t || t > LFB_SLOT || !data || !g_tex[t - 1].used) return;
    const int slot = (int)t - 1, w = g_tex[slot].w, h = g_tex[slot].h, n = w * h;
    uint32_t *rgba = malloc((size_t)n * 4);
    to_rgba(g_mem + data, rgba, w, h, g_tex[slot].fmt);
    g_horz_mark = horz_marked(rgba, w, h);
    const int lane = lane_marked(rgba, w, h);
    if (!lane) dilate(rgba, w, h);
    int cutout, clear, mid, solid;
    classify(rgba, n, &cutout, &clear, &mid, &solid);
    g_tex[slot].lane = lane;
    if (lane) fprintf(stderr, "[lane] soft marking, slot %d\n", slot + 1);
    /* HZ6 keyed: car pages' rule needs the texture's name, which the mod's material system knows: not here yet */
    const int keyed = cutout || (solid && clear * 100 >= n && mid * 100 <= n);
    g_tex[slot].cutout = cutout; g_tex[slot].keyed = keyed;
    if (keyed && !lane) clear_border(rgba, w, h);
    { uint64_t sr = 0, sg = 0, sb = 0, sa = 0;
      for (int i = 0; i < n; i++){ const uint32_t px = rgba[i]; sr += px & 255; sg += (px >> 8) & 255; sb += (px >> 16) & 255; sa += px >> 24; }
      { uint32_t nb = 0;
        for (int i = 0; i < n; i++){ const uint32_t px = rgba[i], r = px & 255, g = (px >> 8) & 255, b = (px >> 16) & 255;
            const uint32_t m = r > g ? (r > b ? r : b) : (g > b ? g : b); if ((px >> 24) >= 128 && m > 217) nb++; }
        g_tex_bright[slot] = n ? (uint16_t)((uint64_t)nb * 1000 / (uint64_t)n) : 0; }
      if (n) g_tex_mean[slot] = (uint32_t)(sa / n) << 24 | (uint32_t)(sr / n) << 16 | (uint32_t)(sg / n) << 8 | (uint32_t)(sb / n);
      free(g_tex_shade[slot]); g_tex_shade[slot] = NULL;
      if (n && (sr + sg + sb) / 3 / (uint64_t)n < 0x40 && w >= SHADE_N && h >= SHADE_N && (g_tex_shade[slot] = calloc(SHADE_N * SHADE_N * 2, 1))){
          for (int cy = 0; cy < SHADE_N; cy++) for (int cx = 0; cx < SHADE_N; cx++){
              uint32_t ca = 0, cl = 0, cn = 0;
              for (int y = cy * h / SHADE_N; y < (cy + 1) * h / SHADE_N; y++) for (int x = cx * w / SHADE_N; x < (cx + 1) * w / SHADE_N; x++){
                  const uint32_t px = rgba[y * w + x]; ca += px >> 24; cl += ((px & 255) + ((px >> 8) & 255) + ((px >> 16) & 255)) / 3; cn++; }
              g_tex_shade[slot][(cy * SHADE_N + cx) * 2] = (uint8_t)(ca / cn); g_tex_shade[slot][(cy * SHADE_N + cx) * 2 + 1] = (uint8_t)(cl / cn);
          }
      } }
    upload_chain(slot, rgba);
    free(rgba);
    tan_upload(slot);
    night_win_upload(slot);
    /* runtime/pu_paint.c: a car page's paint map or a glass page's glass map, RG8 */
    const uint32_t bytes = (uint32_t)n * 2u;
    uint8_t *rg = malloc(bytes);
    const int had = g_tex[slot].paint;
    g_tex[slot].paint = rg && bytes <= UP_BYTES ? paint_map(data, w, h, g_tex[slot].fmt, rg) : 0;     /* 1 paint, 2 glass */
    { static int gl = -1; if (gl < 0){ const char *e = getenv("GLASSLOG"); gl = e && *e && *e != '0'; }
      if (gl && w <= 128 && w == h && (g_tex_mean[slot] >> 24) < 0xC0)
          fprintf(stderr, "[glass] slot %d tex %08x %dx%d fmt %d mean %06x a%02x: paint %d\n", slot + 1, data, w, h, g_tex[slot].fmt,
                  g_tex_mean[slot] & 0xFFFFFF, g_tex_mean[slot] >> 24, g_tex[slot].paint); }
    const uint64_t psum = g_tex[slot].paint ? pixel_sum(rg, bytes) : 0, pwas = g_tex[slot].paint_sum;
    g_tex[slot].paint_sum = psum;
    if ((g_tex[slot].paint || had) && !(psum && had && psum == pwas)){
        if (g_tex[slot].seg == g_seg_serial || g_nup + bytes > UP_BYTES) seg_publish(0);
        cmd_room(6);
        if (g_tex[slot].paint) memcpy(g_up + g_nup, rg, bytes);
        uint32_t *c = g_cmd + g_ncmd; g_ncmd += 5;
        c[0] = C_PAINT; c[1] = (uint32_t)slot + 1; c[2] = g_tex[slot].paint ? (uint32_t)w : 0u; c[3] = (uint32_t)h; c[4] = g_nup;
        if (g_tex[slot].paint) g_nup += bytes;
    }
    free(rg);
}
/* runtime/pu_text.c: a generated A8R8G8B8 image, its clear texels already coloured */
void r_tupload_argb(uint32_t t, const uint32_t *argb){
    if (!t || t > LFB_SLOT || !g_tex[t - 1].used) return;
    const int slot = (int)t - 1, w = g_tex[slot].w, h = g_tex[slot].h;
    uint32_t *rgba = malloc((size_t)w * h * 4);
    if (!rgba) return;
    to_rgba((const uint8_t *)argb, rgba, w, h, 6);
    upload_chain(slot, rgba);
    free(rgba);
}
/* the screen's pixels per pixel of the game's mode: the menus are 640x480 drawn at the window's size */
float r_display_factor(void){
    const int wh = __atomic_load_n(&g_ring.win_h, __ATOMIC_ACQUIRE);
    if (wh <= 0 || g_lh <= 0) return 1.0f;
    const float f = (float)wh / (float)g_lh;
    return f < 1.0f ? 1.0f : f;
}
void r_tupdaterect(uint32_t t, int mip, int x, int y, int rw, int rh, int pitch, uint32_t data, int fmt){
    if (!t || t > LFB_SLOT || !data || !g_tex[t - 1].used) return;
    const int slot = (int)t - 1;
    int tw = g_tex[slot].w, th = g_tex[slot].h, sf = fmt >= 0 ? fmt : g_tex[slot].fmt;
    if (mip < 0 || mip >= g_tex[slot].levels) return;
    for (int m = 0; m < mip; m++){ tw = tw > 1 ? tw / 2 : 1; th = th > 1 ? th / 2 : 1; }
    if (x + rw > tw) rw = tw - x;
    if (y + rh > th) rh = th - y;
    if (rw <= 0 || rh <= 0) return;
    uint32_t *rgba = malloc((size_t)rw * rh * 4);
    for (int r = 0; r < rh; r++) to_rgba(g_mem + data + (uint32_t)(r * pitch), rgba + r * rw, rw, 1, sf);
    g_tex[slot].sum = 0;
    tex_write(slot, mip, x, y, rw, rh, rgba);
    free(rgba);
    if (mip == 0 && g_tex[slot].levels > 1){ cmd_room(3); g_cmd[g_ncmd++] = C_TEX_GENMIPS; g_cmd[g_ncmd++] = (uint32_t)slot + 1; }
}

/* ---- driver calls (thrash_dx11.cpp) ---- */
void r_setstate(int id, int value){
    if (id < 0 || id >= NST) return;
    if ((id == THRASH_STATE_ZBUFFER_COMPARE && (value < 0 || value > 7)) || (id == THRASH_STATE_ZBUFFER_MODE && (value < 0 || value > 2))) return;
    g_st[id] = value;
    switch (id){
    case THRASH_STATE_CLEAR_COLOR: g_clearcolor = (uint32_t)value; break;
    case THRASH_STATE_ZBUFFER_MODE:
        g_zcmp = value ? g_st[THRASH_STATE_ZBUFFER_COMPARE] : 7;
        g_zwrite = value != 0;
        break;
    case THRASH_STATE_ZBUFFER_COMPARE: g_zcmp = value; break;
    case THRASH_STATE_ZBUFFER_WRITE: g_zwrite = value != 0; break;
    case THRASH_STATE_ALPHA_TEST_REF: g_alpharef = (float)(value & 0xFF) / 255.0f; break;
    case THRASH_STATE_BLEND_MODE: if (value >= 0 && value < 4) g_blend = value; break;
    case THRASH_STATE_CULL_MODE: if (value >= 0 && value <= 2) g_cull = value; break;
    case THRASH_STATE_DEPTH_BIAS:
        if (value < -1000000 || value > 1000000) value = 0;
        g_depthbias = (float)value / 4096.0f;
        break;
    case THRASH_STATE_TEXTURE_FILTER: if (value == 0 || value == 1) g_filter = value; break;
    case THRASH_STATE_TEXTURE_LOD_BIAS: memcpy(&g_lodbias, &value, 4); break;
    case THRASH_STATE_TEXTURE_CLAMP_S: if (value >= 0 && value <= 2) g_clamp_s = value; break;
    case THRASH_STATE_TEXTURE_CLAMP_T: if (value >= 0 && value <= 2) g_clamp_t = value; break;
    case THRASH_STATE_VERTEX_STRIDE: if (value >= 24 && value <= 128) g_vstride = value; break;
    case THRASH_STATE_INDEX_FORMAT:
        switch (value){ case 1: g_istride = 1; break; case 2: g_istride = 2; break; case 3: g_istride = 4; break; case 4: g_istride = 8; break; default: g_istride = 2; }
        break;
    case THRASH_STATE_FOG_MODE_GLIDE: if (value == 0 || value == 1) g_fogon = value != 0; break;
    case THRASH_STATE_FOG_DENSITY: {
        float d = 0.0f;
        if (value != 0 && (value & 0xFFFFF000) == 0) d = 1.0f / (float)value; else memcpy(&d, &value, 4);
        if (!(d >= 0.0f && d < 64.0f)) d = 0.0f;
        g_fogdensity = d; update_fogscale();
        break; }
    case THRASH_STATE_FOG_COLOR_GLIDE: g_fogcolor = (uint32_t)value; break;
    default: break;
    }
}
int r_getstate(int id){ return id >= 0 && id < NST ? g_st[id] : 0; }

static long g_frames;
static int g_curwin;
int r_init(int w, int h){
    if (w <= 0) w = 640;
    if (h <= 0) h = 480;
    g_lw = w; g_lh = h;
    if (!g_cur){
        g_ring.magic = 0x4E465335u; g_ring.seg_count = SEGS; g_ring.look = pu_look_block();
        for (int i = 0; i < SEGS; i++){
            g_ring.seg[i].cmd = (uint32_t)(uintptr_t)malloc(CMD_WORDS * 4);
            g_ring.seg[i].vtx = (uint32_t)(uintptr_t)malloc(VTX_BYTES);
            g_ring.seg[i].up = (uint32_t)(uintptr_t)malloc(UP_BYTES);
            if (!g_ring.seg[i].cmd || !g_ring.seg[i].vtx || !g_ring.seg[i].up){ fprintf(stderr, "[gpu] no memory for the frames\n"); return 0; }
        }
        seg_acquire();
        nfsu2_register(HOST_KIND_GPU, &g_ring, sizeof g_ring);
    }
    memset(g_st, 0, sizeof g_st);
    g_st[THRASH_STATE_CLEAR_COLOR] = (int)0xFF000000u;
    g_st[THRASH_STATE_ZBUFFER_COMPARE] = 3;
    g_st[0x1E] = 32; g_st[0x46] = 3; g_st[0x43] = 0x3F800000; g_st[0x2E] = 0x3F800000; g_st[0x17] = 0x3F800000; g_st[0x3E] = 1;
    g_st[THRASH_STATE_SCREEN_WIDTH] = w; g_st[THRASH_STATE_SCREEN_HEIGHT] = h;
    g_vstride = 32; g_istride = 4; g_clipvalid = 0;
    dirty_all();
    fprintf(stderr, "[gpu] renderer ready, %dx%d\n", w, h);
    return 1;
}
void r_restore(void){ close_draw(); seg_publish(0); }
void r_setvideomode(int w, int h, int bpp){
    glass_flush();
    pu_text_reset(1);
    g_race = bpp == 32 && w > 640;         /* the frontend is 640x480x32 too (patches), the race never (pu_hooks.c) */
    /* LM1: the light of the hour is the race HUD's (pu_lemans.c light_update); after a night race it stayed on into the next
     * race's loading screen (user 2026-12-15: a dim loading map), so every mode switch drops it until the HUD sets it again */
    g_dl_on = 0; g_mist = 0.0f; g_mist_sky = 0.0f; g_dome_on = 0; g_rain_lit_on = 0;
    g_st[THRASH_STATE_SCREEN_WIDTH] = w; g_st[THRASH_STATE_SCREEN_HEIGHT] = h;
    if (w > 0 && h > 0 && (w != g_lw || h != g_lh)){ close_draw(); g_lw = w; g_lh = h; g_cube_faces = 0; g_s_video = 0; g_clipvalid = 0; }   /* the old clip is the old mode's: the loading screen comes before the next THRASH_clip */
}
void r_window(int idx){ if (idx >= 0 && idx <= 7) g_curwin = idx; }
void r_clip(int x1, int y1, int x2, int y2){
    if (g_gov_n && (!g_clipvalid || g_clip[0] != x1 || g_clip[1] != y1 || g_clip[2] != x2 || g_clip[3] != y2)) glass_flush();
    g_clip[0] = x1; g_clip[1] = y1; g_clip[2] = x2; g_clip[3] = y2; g_clipvalid = 1; }
void r_flushwindow(void){ }
/* a quad at the far plane through the clip, with its own state: the depth-only window (3) keeps the colour */
void r_clearwindow(void){
    glass_flush();
    DrawState d; memset(&d, 0, sizeof d);
    d.blend = 4; d.zcmp = 7; d.zwrite = 1; d.colorwrite = g_curwin != 3; d.filter = 1; d.cs = d.ct = 0;
    const float W = (float)g_lw, H = (float)g_lh;
    const uint32_t c = g_clearcolor;
    DV v[6]; memset(v, 0, sizeof v);
    const float xs[6] = { 0, W, W, 0, W, 0 }, ys[6] = { 0, 0, H, 0, H, H };
    for (int i = 0; i < 6; i++){ v[i].x = xs[i]; v[i].y = ys[i]; v[i].z = 1.0f; v[i].w = 1.0f; v[i].color = c; }
    submit(v, 6, &d);
}
/* the software frame (loading screens): RGB565, one opaque full-screen quad */
void r_unlockwindow(uint32_t pixels, int w, int h, int pitch){
    if (!pixels || w <= 0 || h <= 0) return;
    Tex *t = &g_tex[LFB_SLOT];
    if (!t->used || t->w != w || t->h != h){
        close_draw();
        if (t->used){ cmd_room(3); g_cmd[g_ncmd++] = C_TEX_DESTROY; g_cmd[g_ncmd++] = LFB_SLOT + 1; }
        t->used = 1; t->w = w; t->h = h; t->levels = 1; t->seg = -1;
        cmd_room(6);
        uint32_t *c = g_cmd + g_ncmd; g_ncmd += 5;
        c[0] = C_TEX_CREATE; c[1] = LFB_SLOT + 1; c[2] = (uint32_t)w; c[3] = (uint32_t)h; c[4] = 1;
    }
    uint32_t *rgba = malloc((size_t)w * h * 4);
    for (int y = 0; y < h; y++) to_rgba(g_mem + pixels + (uint32_t)(y * pitch), rgba + y * w, w, 1, 4);
    tex_write(LFB_SLOT, 0, 0, 0, w, h, rgba);
    free(rgba);
    DrawState d; memset(&d, 0, sizeof d);
    d.blend = 4; d.zcmp = 7; d.colorwrite = 1; d.tex = LFB_SLOT + 1; d.filter = 1;
    const float W = (float)g_lw, H = (float)g_lh;
    DV v[6]; memset(v, 0, sizeof v);
    const float xs[6] = { 0, W, W, 0, W, 0 }, ys[6] = { 0, 0, H, 0, H, H }, us[6] = { 0, 1, 1, 0, 1, 0 }, vs[6] = { 0, 0, 1, 0, 1, 1 };
    /* a race mode's loading screen: the game lays its 640x480 picture out around the centre of the big frame; show that part */
    /* a wide race mode: the part of the frame with the window's shape, the 4:3 picture in its middle */
    const float aspect = (float)g_lw / (float)g_lh, half_w = 240.0f * (aspect > 4.0f / 3.0f ? aspect : 4.0f / 3.0f);
    float cu = w > 640 ? half_w / (float)w : 0.5f;
    if (cu > 0.5f) cu = 0.5f;
    const float cv = h > 480 ? 240.0f / (float)h : 0.5f;
    for (int i = 0; i < 6; i++){ v[i].x = xs[i]; v[i].y = ys[i]; v[i].w = 1.0f; v[i].u = 0.5f + (us[i] - 0.5f) * 2.0f * cu; v[i].v = 0.5f + (vs[i] - 0.5f) * 2.0f * cv; v[i].color = 0xFFFFFFFFu; }
    submit(v, 6, &d);
}
/* the screen's pixels are in the GPU, a frame away: the game's only use is the lens flares' sun test (G7);
 * WEB3: reads as black, which leaves the flare test without a change to see */
/* The lens flare's sun test (FUN_00460290 takes 4x4 pixels under the sun once as its reference, FUN_00460460 reads them again
 * every 200 ms and counts the equal ones). The picture lives on the GPU, on the page's side. A read stalls the game for up to
 * three queued frames, too much five times a second, so only the reference (the first read, or the first after a pause)
 * waits; the later ones ask for the pixels and return the answer to the previous question, 200 ms old. */
#define READ_MAX 64
static uint16_t g_read_px[READ_MAX * READ_MAX], g_read_last[READ_MAX * READ_MAX];
static volatile int32_t g_read_done;
static int32_t g_read_seq;
static int g_read_w, g_read_h;
static double g_read_time;
static double now_s(void){ struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec * 1e-9; }
int r_readrect(int x, int y, int w, int h, uint32_t buf){
    if (!buf || w <= 0 || h <= 0) return 0;
    if (w > READ_MAX || h > READ_MAX){ memset(g_mem + buf, 0, (size_t)w * h * 2); return 1; }
    const double now = now_s();
    const int wait = w != g_read_w || h != g_read_h || now - g_read_time > 1.0;
    int32_t done = __atomic_load_n(&g_read_done, __ATOMIC_ACQUIRE);
    if (done == g_read_seq && !wait) memcpy(g_read_last, g_read_px, (size_t)w * h * 2);
    if (done == g_read_seq || wait){
        g_read_seq++;
        close_draw();
        cmd_room(10);
        g_cmd[g_ncmd++] = C_READRECT; g_cmd[g_ncmd++] = (uint32_t)g_read_seq;
        g_cmd[g_ncmd++] = (uint32_t)x; g_cmd[g_ncmd++] = (uint32_t)y; g_cmd[g_ncmd++] = (uint32_t)w; g_cmd[g_ncmd++] = (uint32_t)h;
        g_cmd[g_ncmd++] = (uint32_t)(uintptr_t)g_read_px; g_cmd[g_ncmd++] = (uint32_t)(uintptr_t)&g_read_done;
        seg_publish(0);
    }
    if (wait){
        const double t0 = now;
        thrash_wait_begin();
        while ((done = __atomic_load_n(&g_read_done, __ATOMIC_ACQUIRE)) - g_read_seq < 0 && now_s() - t0 < 1.0)
            __builtin_wasm_memory_atomic_wait32((int32_t *)&g_read_done, done, 100000000LL);
        thrash_wait_end();
        if (done == g_read_seq) memcpy(g_read_last, g_read_px, (size_t)w * h * 2);
        else memset(g_read_last, 0, (size_t)w * h * 2);
        g_read_w = w; g_read_h = h;
        if (getenv("NFS5_READLOG")) fprintf(stderr, "[read] reference (%d,%d %dx%d) %04x %04x, %.1f ms\n", x, y, w, h, g_read_last[0], g_read_last[w + 1], (now_s() - t0) * 1e3);
    }
    else if (getenv("NFS5_READLOG")){
        static int n; if (n++ < 40) fprintf(stderr, "[read] (%d,%d) %04x %04x\n", x, y, g_read_last[0], g_read_last[w + 1]);
    }
    g_read_time = now;
    memcpy(g_mem + buf, g_read_last, (size_t)w * h * 2);
    return 1;
}
/* a window of another shape during a race: the game's screen takes the window's shape at the race's height (the page draws at the
 * window's pixels in any case). The width is asked for once it has held for 16 simulation steps; pu_ext.c moves the game's views over. */
int r_reshape_wanted(int *pw){
    static int want, stable;
    if (!g_race) return 0;
    const int ww = __atomic_load_n(&g_ring.win_w, __ATOMIC_ACQUIRE), wh = __atomic_load_n(&g_ring.win_h, __ATOMIC_ACQUIRE);
    if (ww <= 0 || wh <= 0) return 0;
    const int nw = ((int)lroundf((float)g_lh * (float)ww / (float)wh) + 4) & ~7;
    if (abs(nw - g_lw) < 8){ stable = 0; return 0; }
    if (nw != want){ want = nw; stable = 0; return 0; }
    if (++stable < 16) return 0;     /* about a quarter of a second: not every size a dragged edge passes */
    stable = 0;
    *pw = nw;
    return 1;
}
void thrash_screen_width(int w);
void r_reshape(int nw){
    glass_flush();
    fprintf(stderr, "[reshape] race screen %dx%d -> %dx%d\n", g_lw, g_lh, nw, g_lh);
    close_draw();
    g_st[THRASH_STATE_SCREEN_WIDTH] = nw;
    thrash_screen_width(nw);
    g_lw = nw; g_s_video = 0; g_clipvalid = 0;
}
/* The race's reflection cube: faces drawn a frame (runtime/pu_cube.c), by the game thread's spare time. One face a frame
 * refreshes the cube 7 times a second at 45 fps. A face is drawn on the game thread (the scene's traversal once more, into
 * 256x256), so its cost is the thread's time; the thread's spare time is its wait for the page's present (the display's rate
 * or the GPU at 4K). Every half second: one more face while the wait covers 1.5 faces for 2 s; a raise that costs over 10 % of
 * the frame rate goes back (no retry for 30 s); no wait (the thread is the limit) with the rate under the display's drops one.
 * Never under ~15 cubes a second (up to 3 faces for it) while the spare time holds those faces. The first 3 s of a race view are left alone, frames over 50 ms
 * left out; the count carries over to the next race.
 * PERF-MAC1 (2026-12-02, MacBook Pro 2019 on battery, 2.4 GHz): the game thread was the limit at 50 fps (20 ms a frame) and that floor still forced 2-3
 * faces (2.2 ms each) on it: the slower the frame, the more faces.  Now the floor needs spare time, and a thread that stays the limit at one face a
 * frame under 58 fps draws one every 2nd, 3rd, 4th frame (g_cube_skip); spare time steps back the same way.  Under 57 fps with no wait counts as the limit (was 54).
 * Each step down in a race waits twice as long before the next step up (15, 30, 60, 120 s): the track's light parts gave faces back that its heavy
 * parts could not pay for.  Once the draw distance went short (draw_adapt below) the cube stays at one face a frame at most.
 * On by default; ?env=CUBE_ADAPT=0 = one face a frame; ?env=CUBE_FACES=<1..6> fixes the count, CUBELOG=1 logs every 2 s. */
static int g_cube_n = 2, g_cube_fixed = -1, g_cube_seen, g_cube_skip = 1, g_cube_tick;
/* PERF-MAC1 (user 2026-12-02: "automatically"): the race's draw distance, x2 as on the PC (runtime/pu_ext.c draw_x), by the same windows. A race
 * whose game thread is the limit under 58 fps with the cube near its least (one face every 3rd-4th frame) gives the next races the game's own
 * distance: the far half cost ~3 ms of 15-20 a frame on a MacBook Pro 2019 on battery (2.4 GHz). Slow half-second windows add 1, others take 0.25
 * off, 6 decide: 3 s always slow, ~18 s one window in three. Room for two more faces at the display's rate for
 * 10 s in such a race (the charger back in: the cube is held at one face a frame then, so: 2.5 faces + 1 ms spare at the display's rate) gives x2 back. pu_ext.c takes it at a race's first frame only: nothing pops in a race. Not kept across
 * page loads. ?env=DRAW_X=<x> fixes the distance, DRAW_AUTO=0 keeps x2. */
static int g_draw_short;
int r_draw_short(void){ static int force = -1; if (force < 0){ const char *e = getenv("DRAW_SHORT"); force = e && *e == '1'; } return force || g_draw_short; }
static void draw_adapt(double t, double a, double w, int limit, double period, int seen, double settle, int cube_least, double face){
    static double slow; static int fast;
    if (!seen){ slow = 0; fast = 0; return; }
    if (t < settle){ fast = 0; return; }
    if (!g_draw_short){
        slow = limit && a > 1000.0 / 58.0 && a > period * 1.03 && cube_least ? slow + 1.0 : slow > 0.25 ? slow - 0.25 : 0.0;
        if (slow >= 6.0){ g_draw_short = 1; slow = 0;
                        fprintf(stderr, "[draw] the game thread is the limit at %.1f fps: the game's own draw distance from the next race (a converted track: 3/4 of it, a GT4 one: it, both now)\n", 1000.0 / a); }
    } else {
        fast = g_cube_skip == 1 && w > face * 2.5 + 1.0 && a < period * 1.02 ? fast + 1 : 0;
        if (fast >= 20){ g_draw_short = 0; fast = 0;
                         fprintf(stderr, "[draw] room to spare at %.1f fps: the long draw distance again from the next race\n", 1000.0 / a); }
    }
}
static double g_cube_face_ms, g_cube_wait_ms;
int r_cube_faces_per_frame(void){      /* the race only: pu_cube.c */
    g_cube_seen = 1;
    if (g_cube_skip > 1 && ++g_cube_tick % g_cube_skip) return 0;
    return g_cube_n;
}
void r_cube_face_cost(double ms){ g_cube_face_ms = g_cube_face_ms > 0.0 ? g_cube_face_ms * 0.9 + ms * 0.1 : ms; }
static void cube_adapt(void){
    if (g_cube_fixed < 0){
        const char *e = getenv("CUBE_FACES"); g_cube_fixed = e && *e ? atoi(e) : 0;
        if (g_cube_fixed < 0 || g_cube_fixed > 6) g_cube_fixed = 0;
        /* on again since PERF2 (2026-11-26: a 4K race frame ~4.5 ms of 6.9 at 144 Hz); ?env=CUBE_ADAPT=0 = one face a frame */
        if (!g_cube_fixed){ e = getenv("CUBE_ADAPT"); if (e && *e == '0') g_cube_fixed = 1; }
        e = getenv("CUBE_EVERY"); if (e && atoi(e) > 1) g_cube_fixed = 1;      /* the phones' light profile */
        if (g_cube_fixed) g_cube_n = g_cube_fixed;
    }
    static double last, win0, sum, wsum, ssum, period, settle, block, before, logt;
    static int cnt, race_frames, good, bad, raised, drops, lg = -1;
    if (lg < 0){ const char *e = getenv("CUBELOG"); lg = e && *e && *e != '0'; }
    const double t = pf_now(), dt = t - last, wait = g_cube_wait_ms;
    last = t;
    const int seen = g_cube_seen; g_cube_seen = 0;
    if (seen && race_frames == 0){ settle = t + 3000.0; drops = 0; }      /* a race view begins: shaders, uploads */
    race_frames = seen ? race_frames + 1 : 0;
    /* a load or a hitch; FPS1: frame after frame over 50 ms is a race under 20 fps, the one that needs the measures most */
    static int slow_run;
    slow_run = dt > 50.0 && dt < 250.0 ? slow_run + 1 : 0;
    if (dt <= 0.0 || (dt > 50.0 && slow_run < 4)) return;
    sum += dt; wsum += wait; ssum += g_seg_waited_ms; cnt++;
    if (t - win0 < 500.0) return;
    const double a = sum / cnt, w = wsum / cnt, sw = ssum / cnt;
    const int n = cnt;
    win0 = t; sum = 0; wsum = 0; ssum = 0; cnt = 0;
    if (n < 4) return;                                        /* (was 10: none of a window at 20 fps) */
    period = period > 0.0 ? period * 1.001 : a;              /* the display's rate: the best of late */
    if (a < period) period = a;
    /* FPS1: never over the display's own frame. In a race that never holds it, that best drifts to what the race does (12 % a minute),
     * and nothing looks late any more */
    { const double d = g_ring.display_us / 1000.0; if (d >= 4.0 && d <= 34.0 && period > d) period = d; }
    /* FPS1: the game thread is the limit. No wait at all says so on a fast display; on a 60 Hz one a thread that needs 15-25 ms still
     * waits after its shorter frames, 1-4 ms on average, and none of the measures here ever acted at 40 fps (three faces of 2.5 ms a
     * frame, the whole draw distance): under 58 fps its work over two thirds of the frame says it too. A slow GPU leaves it waiting */
    const int late = a > 1000.0 / 58.0 && a > period * 1.04, limit = w < 0.2 || (late && a - w - sw > a * 0.67);
    if (lg && seen && t - logt >= 2000.0){ logt = t; fprintf(stderr, "[cube] %d faces every %d frames: %.1f fps (display %.1f), wait %.2f ms a frame, a face %.2f ms\n", g_cube_n, g_cube_skip, 1000.0 / a, 1000.0 / period, w, g_cube_face_ms); }
    const double face = g_cube_face_ms > 0.0 ? g_cube_face_ms : 1.0;
    draw_adapt(t, a, w, limit, period, seen, settle, g_cube_fixed || (g_cube_n == 1 && g_cube_skip >= 3), face);
    if (g_cube_fixed || !seen || t < settle){ good = bad = raised = 0; return; }
    const int was = g_cube_n, was_skip = g_cube_skip, most = g_draw_short ? 1 : 6;
    good = w > face * 1.5 + 0.3 && !limit ? good + 1 : 0;
    bad = limit && a > period * 1.05 ? bad + 1 : 0;
    if (raised){
        raised = 0;
        if (a > before * 1.10){ g_cube_n--; block = t + 30000.0; good = 0; }
    }
    else if (bad >= 2 && (g_cube_n > 1 || (g_cube_skip < 4 && a > 1000.0 / 58.0))){      /* frames are skipped under 58 fps only */
        if (g_cube_n > 1) g_cube_n--; else g_cube_skip++;
        block = t + 15000.0 * (double)(1 << (drops < 3 ? drops : 3)); drops++; bad = good = 0;
    }
    else if (good >= 4 && g_cube_skip > 1 && t >= block){ g_cube_skip--; good = 0; }
    else if (good >= 4 && g_cube_n < most && t >= block){ g_cube_n++; raised = 1; good = 0; before = a; }
    /* at least ~15 whole cubes a second (90 faces), at most 3 faces for it, when the spare time holds them: a slow GPU's frame rate does not
     * freeze the reflection, and a slow game thread is not given more to do */
    int lo = (int)(a * 0.09 + 0.95); lo = lo < 1 ? 1 : lo > 3 ? 3 : lo;
    if (lo > most) lo = most;
    if (!limit && g_cube_skip == 1 && g_cube_n < lo && w > face * (lo - g_cube_n) + 0.3) g_cube_n = lo;
    if (g_cube_n > most) g_cube_n = most;
    if (lg && (g_cube_n != was || g_cube_skip != was_skip))
        fprintf(stderr, "[cube] -> %d faces every %d frames (%.1f fps, wait %.2f ms, a face %.2f ms)\n", g_cube_n, g_cube_skip, 1000.0 / a, w, face);
}
/* FPS1: the frame just finished, for the page (Ring perf_*). race: pu_cube.c asked for its faces, once in every frame of a race */
int pu_netrace_on(void); int pu_net_driving(void);
static void perf_publish(double now, int race){
    static double last; static uint32_t us;
    const double work = now - last - g_cube_wait_ms - g_seg_wait_ms;
    last = now; g_seg_waited_ms = g_seg_wait_ms; g_seg_wait_ms = 0.0;
    uint32_t f = 0;
    if (race){
        const int net = pu_netrace_on(), cars = (int)MR32(CARS_N_CARS);
        f = 1u | (net ? 2u : 0u) | (net && pu_net_driving() ? 4u : 0u) | (g_draw_short ? 8u : 0u) | (g_dl_on ? 16u : 0u) |
            (uint32_t)(g_cube_n & 15) << 8 | (uint32_t)(g_cube_skip & 15) << 12 | (uint32_t)(cars & 63) << 16;
        if (cube_off()) f &= ~0xF00u;
        if (work > 0.0 && work < 1000.0){ us += (uint32_t)(work * 1000.0); g_ring.perf_work_us = us; g_ring.perf_frames++; }
        if (!(g_ring.perf_flags & 1u)) memcpy(g_ring.perf_track, g_mem + 0x00628940u, 15);
    }
    __atomic_store_n(&g_ring.perf_flags, f, __ATOMIC_RELEASE);
}
void r_pageflip(void){
    glass_flush();
    g_frames++;
    cs_flip();
    close_draw();
    cmd_room(2);
    g_cmd[g_ncmd++] = C_PRESENT;
    seg_publish(1);
    /* one frame queued at most: the page's display rate paces the game */
    int pub = __atomic_load_n(&g_ring.presents_pub, __ATOMIC_ACQUIRE);
    int done = __atomic_load_n(&g_ring.presents_done, __ATOMIC_ACQUIRE);
    if (g_pf_on < 0){ const char *e = getenv("PERFSTAT"); g_pf_on = e && *e && *e != '0'; }
    const double w1 = pf_now(), w0 = w1;
    if (pub - done > 1){
        thrash_wait_begin();
        while (pub - (done = __atomic_load_n(&g_ring.presents_done, __ATOMIC_ACQUIRE)) > 1)
            __builtin_wasm_memory_atomic_wait32((int32_t *)&g_ring.presents_done, done, 100000000LL);
        thrash_wait_end();
    }
    { const double t1 = pf_now(); g_cube_wait_ms = t1 - w1; perf_publish(t1, g_cube_seen); }
    cube_adapt();
    if (g_pf_on > 0){
        const double t = pf_now(), wp = t - w0;
        g_pf_wait_present += wp;
        if (g_pf_last > 0){
            const double frame = t - g_pf_last;
            static double seg_before;
            const double work = frame - wp - (g_pf_wait_seg - seg_before);
            seg_before = g_pf_wait_seg;
            if (frame > g_pf_frame_max) g_pf_frame_max = frame;
            if (work > g_pf_work_max) g_pf_work_max = work;
            if (frame > 25.0) g_pf_slow++;
            g_pf_n++;
        } else g_pf_t0 = t;
        g_pf_last = t;
        if (t - g_pf_t0 >= 5000.0 && g_pf_n){
            const double span = t - g_pf_t0;
            fprintf(stderr, "[perf game] %.1f fps, per frame: work %.2f ms (max %.1f), wait segment %.2f ms, wait present %.2f ms; longest frame %.1f ms, frames over 25 ms %d\n",
                    g_pf_n * 1000.0 / span, (span - g_pf_wait_seg - g_pf_wait_present) / g_pf_n, g_pf_work_max, g_pf_wait_seg / g_pf_n, g_pf_wait_present / g_pf_n, g_pf_frame_max, g_pf_slow);
            g_pf_t0 = t; g_pf_n = 0; g_pf_slow = 0; g_pf_wait_seg = g_pf_wait_present = 0; g_pf_frame_max = g_pf_work_max = 0;
        }
    }
}
long r_frames(void){ return g_frames; }
void r_capture_target(int face){
    glass_flush();
    close_draw();
    cmd_room(4);
    g_cmd[g_ncmd++] = C_TARGET; g_cmd[g_ncmd++] = (uint32_t)face;
    g_cap = face >= 0;
    dirty_all();
}
void r_capture_mips(int face){
    g_cube_faces++;
    cmd_room(4);
    g_cmd[g_ncmd++] = C_CUBE_MIPS; g_cmd[g_ncmd++] = (uint32_t)face;
}
void r_cube_reset(void){ g_cube_faces = 0; }
void r_capture_phase(int clear_alpha, int opaque_gain){ g_cap_clear = clear_alpha; g_cap_opaque = opaque_gain; }
void r_capture_sun(int on){ g_cap_sun = on; }
/* FW1 (runtime/pu_fireworks.c, from the sky pass): world segments as NFS4 draws its fireworks' sparks, each a thin triangle (start,
 * end, end moved width pixels at 480 lines right and down), through the race camera (cam = the eye: the sky pass moved the view's to
 * the origin). Additive, no fog, at the far depth with no depth write: the world drawn after the sky covers them; the night leaves
 * additive draws alone. seg: n x (x0 y0 z0 x1 y1 z1); col: n x (start / end ARGB, the moved corner's ARGB). Not in a cube face. */
void r_fx_streaks(const float *seg, const uint32_t *col, int n, const float *cam, float width){
    if (!g_race || g_cap || g_hud_w0 || n <= 0) return;
    float u[UNI]; memset(u, 0, sizeof u);
    paint_uniform(u);
    if (fabsf(u[28]) < 1e-6f || fabsf(u[29]) < 1e-6f || fabsf(u[34]) < 1e-6f || fabsf(u[35]) < 1e-6f) return;
    DrawState d; memset(&d, 0, sizeof d);
    d.blend = 1; d.zcmp = 3; d.zwrite = 0; d.cull = 0; d.topo = 0; d.colorwrite = 1; d.tex = 0; d.filter = 1;
    const float wpx = width * (float)g_lh / 480.0f;
    DV v[3 * 96]; int k = 0;
    for (int i = 0; i < n; i++){
        DV p[2]; int ok = 1;
        for (int e = 0; e < 2 && ok; e++){
            const float *s = seg + 6 * i + 3 * e;
            const float r[3] = { s[0] - cam[0], s[1] - cam[1], s[2] - cam[2] };
            const float depth = u[24] * r[0] + u[25] * r[1] + u[26] * r[2];
            if (!(depth > 1.0f)){ ok = 0; break; }
            const float rx = u[16] * r[0] + u[17] * r[1] + u[18] * r[2], ry = u[20] * r[0] + u[21] * r[1] + u[22] * r[2];
            memset(&p[e], 0, sizeof p[e]);
            p[e].x = (rx / depth * u[28] + u[30]) * u[34] + u[32];
            p[e].y = (u[31] - ry / depth * u[29]) * u[35] + u[33];
            p[e].z = 0.99999f; p[e].w = 1.0f / depth; p[e].color = col[2 * i];
        }
        if (!ok) continue;
        v[k] = p[0]; v[k + 1] = p[1]; v[k + 2] = p[1];
        v[k + 2].x += wpx; v[k + 2].y += wpx; v[k + 2].color = col[2 * i + 1];
        if ((k += 3) == 3 * 96){ submit(v, k, &d); k = 0; }
    }
    if (k) submit(v, k, &d);
}
int r_window_mode(int *w, int *h){
    *w = __atomic_load_n(&g_ring.win_w, __ATOMIC_ACQUIRE); *h = __atomic_load_n(&g_ring.win_h, __ATOMIC_ACQUIRE);
    return *w > 640 && *h > 480;
}
