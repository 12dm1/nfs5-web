/* TOD2 (user 2026-12-26): the night's look as numbers, tuned live (docs/tasks/TOD2-night-tool.md).
 *
 * "A JS overlay tool to 1) point at the bad places of the light, 2) set the brightness of the track, the surroundings, the cars,
 * 3) set the night sky, the backdrops, the night's atmosphere: a thunderstorm, clouds as on the Autobahn and their speed."
 * One table of values, read by
 *   runtime/pu_night.c     the track's night colours (road, roadside, things, lamps, tunnels), the cars' light
 *   runtime/pu_lemans.c    the sky's light, the fog
 *   runtime/web/r_web.c    the backdrop and the clouds apart from the sky, the stars
 *   here                   the game's own weather: thunder, rain, snow, the clouds' wind
 * They count by night only (lm_night, or a track that is the game's own night); by day every one is its default.
 *
 * A track's values: GameData\Track\night.nlk (all tracks), then <track>.nlk: lines of "<key> <value>", what is not there is the
 * default. The page's tool (web/src/nighttool.ts) gets the block's address in the renderer's ring and writes the values. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <math.h>
#include "cpu.h"
#include "pu_cars.h"
#include "pu_nlook.h"

int fileio_resolve_game(const char *win, char *out, size_t outsz);
float lm_night(void);
double lm_race_seconds(void);
int r_look_camera(float *o) __attribute__((weak));     /* runtime/web/r_web.c: the race view's camera, 23 floats */

#define ARG(i) (MR32(c->esp + 4u + 4u * (uint32_t)(i)))

typedef struct { const char *key, *group, *label; float lo, hi, step, def; } LookDef;
/* below 0 = the track's own (thunder, rain, snow) */
static const LookDef k_def[NL_N] = {
    [NL_ROAD]       = { "road",       "Track",   "road",                 0.0f,  4.0f, 0.05f, 1.0f },
    [NL_GROUND]     = { "ground",     "Track",   "roadside, buildings",  0.0f,  4.0f, 0.05f, 1.0f },
    [NL_THINGS]     = { "things",     "Track",   "trees and things",     0.0f,  4.0f, 0.05f, 1.0f },
    [NL_HUE]        = { "hue",        "Track",   "colour (0 grey)",      0.0f,  2.0f, 0.05f, 1.0f },
    [NL_LAMPS]      = { "lamps",      "Lamps",   "light of the lamps",   0.0f,  4.0f, 0.05f, 1.0f },
    [NL_TUNNEL]     = { "tunnel",     "Lamps",   "tunnels with lamps",   0.0f,  2.0f, 0.05f, 1.0f },
    [NL_CAVE]       = { "cave",       "Lamps",   "tunnels without",      0.0f,  4.0f, 0.05f, 1.0f },
    [NL_CAR]        = { "car",        "Cars",    "away from lamps",      0.0f,  4.0f, 0.05f, 1.0f },
    [NL_CARLAMP]    = { "carlamp",    "Cars",    "under lamps",          0.0f,  6.0f, 0.05f, 1.0f },
    [NL_SKY]        = { "sky",        "Sky",     "sky",                  0.0f, 10.0f, 0.1f,  1.0f },
    [NL_SKYHUE]     = { "skyhue",     "Sky",     "sky: colour (0 grey)", 0.0f, 3.0f, 0.05f, 1.0f },
    [NL_STARS]      = { "stars",      "Sky",     "stars",                0.0f,  4.0f, 0.05f, 0.0f },
    [NL_HILLS]      = { "hills",      "Sky",     "backdrop",             0.0f, 10.0f, 0.1f,  1.0f },
    [NL_CLOUDS]     = { "clouds",     "Sky",     "clouds: how many",     0.0f,  2.0f, 0.05f, 1.0f },
    [NL_CLOUDLIGHT] = { "cloudlight", "Sky",     "clouds: brightness",   0.0f, 10.0f, 0.1f,  1.0f },
    [NL_WIND]       = { "wind",       "Sky",     "clouds: speed",        0.0f, 20.0f, 0.25f, 1.0f },
    [NL_STORM]      = { "storm",      "Weather", "thunderstorm",        -0.05f, 1.0f, 0.05f, -0.05f },
    [NL_BOLT]       = { "bolt",       "Weather", "lightning",            0.0f,  4.0f, 0.05f, 1.0f },
    [NL_RAIN]       = { "rain",       "Weather", "rain",                -0.05f, 1.0f, 0.05f, -0.05f },
    [NL_SNOW]       = { "snow",       "Weather", "snow",                -0.05f, 1.0f, 0.05f, -0.05f },
    [NL_FOG]        = { "fog",        "Weather", "fog",                  0.0f,  6.0f, 0.05f, 1.0f },
    [NL_FOGLIGHT]   = { "foglight",   "Weather", "fog: brightness",      0.0f,  6.0f, 0.05f, 1.0f },
};

#define LOOK_MAX 32
/* what the page sees (web/src/nighttool.ts reads it by these offsets) */
static struct {
    uint32_t magic, n, defs, defs_len;       /* +00 "NLK2", the values' count, their table as JSON */
    uint32_t seq;                            /* +10 the page counts it up after it wrote values */
    uint32_t frame, night, race;             /* +14 a race's frames; 1 = the values count now; a new number for every race */
    char track[32];                          /* +20 */
    float v[LOOK_MAX];                       /* +40 */
    float car[3], seconds;                   /* +C0 the player's car, the race's time */
    float cam[24];                           /* +D0 r_look_camera; [23] = 1 when it is there */
    char clouds[256];                        /* +130 the page: the tracks (folder names, commas) with the Autobahn's clouds */
} g_look = { .magic = 0x324B4C4Eu, .n = NL_N };
_Static_assert(sizeof g_look == 0x230, "the page knows the offsets");

static char g_defs[4096];
static unsigned g_changed = 1;
static float g_seen[LOOK_MAX];

static void init(void){
    if (g_defs[0]) return;
    int at = snprintf(g_defs, sizeof g_defs, "[");
    for (int i = 0; i < NL_N; i++){
        const LookDef *d = &k_def[i];
        at += snprintf(g_defs + at, sizeof g_defs - (size_t)at, "%s{\"key\":\"%s\",\"group\":\"%s\",\"label\":\"%s\",\"min\":%g,\"max\":%g,\"step\":%g,\"def\":%g}",
                       i ? "," : "", d->key, d->group, d->label, (double)d->lo, (double)d->hi, (double)d->step, (double)d->def);
        g_look.v[i] = d->def;
    }
    at += snprintf(g_defs + at, sizeof g_defs - (size_t)at, "]");
    g_look.defs = (uint32_t)(uintptr_t)g_defs; g_look.defs_len = (uint32_t)at;
    memcpy(g_seen, g_look.v, sizeof g_seen);
}
unsigned pu_look_block(void){ init(); return (unsigned)(uintptr_t)&g_look; }
unsigned pu_look_changed(void){ return g_changed; }

/* how much of the night there is: the made nights by the hour; the game's own night tracks (00628A28) all of it */
static float weight(void){
    if (MR32(0x0065B928u)) return 0.0f;                   /* the menus */
    const float k = lm_night();
    return k > 0.0f ? k : MR16(0x00628A28u) ? 1.0f : 0.0f;
}
float pu_look(int id){
    init();
    const float d = k_def[id].def, v = g_look.v[id];
    if (v == d || !(v >= k_def[id].lo && v <= k_def[id].hi)) return d;
    const float w = weight();
    if (d < 0.0f) return w > 0.5f ? v : d;                /* "the track's own" or a value: nothing in between */
    return d + (v - d) * w;
}

float pu_look_night(int id){
    init();
    const float v = g_look.v[id];
    return v >= k_def[id].lo && v <= k_def[id].hi ? v : k_def[id].def;
}

/* the lines "cloudset 1" of the files, or the page's list */
static int g_cloudset;
static int read_file(const char *name){
    char win[96], host[1024], line[128], key[32]; float v; int n = 0;
    snprintf(win, sizeof win, "GameData\\Track\\%s.nlk", name);
    if (!fileio_resolve_game(win, host, sizeof host)) return 0;
    FILE *f = fopen(host, "r");
    if (!f) return 0;
    while (fgets(line, sizeof line, f)){
        if (line[0] == '#' || sscanf(line, "%31s %f", key, &v) != 2) continue;
        if (!strcmp(key, "cloudset")) g_cloudset = v > 0.5f;
        for (int i = 0; i < NL_N; i++) if (!strcmp(key, k_def[i].key) && v >= k_def[i].lo && v <= k_def[i].hi){ g_look.v[i] = v; n++; }
    }
    fclose(f);
    fprintf(stderr, "[look] %s: %d values\n", win, n);
    return n;
}
static uint32_t g_burn[4];
void pu_look_load(const char *track){
    init();
    for (int i = 0; i < NL_N; i++) g_look.v[i] = k_def[i].def;
    snprintf(g_look.track, sizeof g_look.track, "%s", track);
    for (char *p = g_look.track; *p; p++) if (*p >= 'A' && *p <= 'Z') *p += 32;
    read_file("night"); read_file(g_look.track);
    /* tests: NLOOK="storm:0.5;clouds:2" */
    const char *e = getenv("NLOOK");
    while (e && *e){
        char key[32]; float v; int len = 0;
        if (sscanf(e, "%31[a-z]:%f%n", key, &v, &len) != 2) break;
        for (int i = 0; i < NL_N; i++) if (!strcmp(key, k_def[i].key)) g_look.v[i] = v;
        e += len; if (*e == ';') e++;
    }
    g_look.race++; g_look.frame = 0; g_changed++;
    memset(g_burn, 0, sizeof g_burn);
}

void pu_look_frame(void){
    init();
    g_look.frame++;
    g_look.night = weight() > 0.0f;
    g_look.seconds = (float)lm_race_seconds();
    const int pl = (int)MR32(0x0065741Cu);
    const uint32_t car = pl >= 0 && pl < 16 ? MR32(CARS_L_RACER + 4u * (uint32_t)pl) : 0u;
    if (car >= 0x10000u && car < GUEST_END - 0x10000u) memcpy(g_look.car, g_mem + car + 0x330, 12);
    g_look.cam[23] = r_look_camera && r_look_camera(g_look.cam) ? 1.0f : 0.0f;
    if (memcmp(g_seen, g_look.v, sizeof g_seen)){ memcpy(g_seen, g_look.v, sizeof g_seen); g_changed++; }
}

int pu_look_clouds(const char *track){
    init();
    const size_t n = strlen(track);
    g_look.clouds[sizeof g_look.clouds - 1] = 0;
    for (const char *p = g_look.clouds; *p; ){
        const size_t m = strcspn(p, ",");
        if (m == n && !strncasecmp(p, track, n)) return 1;
        p += m; if (*p) p++;
    }
    const char *e = getenv("NLOOK_CLOUDS");                    /* tests */
    if (e && *e) return *e != '0';
    float was[LOOK_MAX]; memcpy(was, g_look.v, sizeof was);    /* read again with the track itself (pu_look_load) */
    g_cloudset = 0; read_file(track); memcpy(g_look.v, was, sizeof was);
    return g_cloudset;
}

/* ---- the game's own weather, at the place of the track (docs of the sky file: _mod ATM1 in the PC mod's repo) ----
 * 0045A8E0 rain (pu_night.c), 0045A910 thunder, 0045A940 snow: each returns the file's value between two keys, on the x87 stack */
static void own_or(CPU *c, int id){ const float v = pu_look(id); if (v >= 0.0f) c->st[c->top & 7] = (double)v; }
void sub_0045a910_orig(CPU *); void sub_0045a940_orig(CPU *); void sub_0045ed40_orig(CPU *); void sub_0045d470_orig(CPU *);
/* the thunder's value picks one of three kinds (0045CCF0: from 0.04, 0.33, 0.66): how often (005CF0B0, a step's chance), how loud
 * (005CF104), how far from the zenith (005CF0C8 + a random part of 005CF0D4, of the dome's half: 0.4 .. 0.6 is 5 to 0 degrees over the
 * horizon) and how wide it flickers. The Autobahn's 0.135 is the first, far away; the other two flicker less and less (the third, which
 * no track has, in one spot). A value of ours is always the first kind, and comes nearer, more often and louder as it goes up */
void sub_0045a910(CPU *restrict c){
    static float often, far; static uint32_t loud;
    sub_0045a910_orig(c);
    if (!loud){ often = MRF32(0x005CF0B0u); loud = MR32(0x005CF104u); far = MRF32(0x005CF0C8u); }
    const float v = pu_look(NL_STORM);
    const int own = v < 0.0f;
    MRF32(0x005CF0B0u) = own ? often : 0.01f + 0.09f * v;
    MR32(0x005CF104u) = own ? loud : 40u + (uint32_t)(86.0f * v);
    MRF32(0x005CF0C8u) = own ? far : 0.4f - 0.08f * v;
    if (!own) c->st[c->top & 7] = v > 0.0f ? 0.135 : 0.0;
}
void sub_0045a940(CPU *restrict c){ sub_0045a940_orig(c); own_or(c, NL_SNOW); }

/* the clouds' wind (a layer's scroller in ecx: +20 its textures, +40 their places (two floats each), +70 which of them move,
 * +A4 their speeds for one tick, 6 floats apart; [esp+8] = the ticks): the step it made x the speed. The first texture is the sky's
 * own colours, never moved here. A cloud without a wind gets the Autobahn's when the speed is over 1 */
void sub_0045ed40(CPU *restrict c){
    const uint32_t o = c->ecx, ticks = ARG(1);
    const float k = pu_look(NL_WIND);
    float was[8]; int n = 0;
    if (k != 1.0f && o >= 0x10000u && o < GUEST_END - 0x200u && (n = (int)MR32(o + 0x20u)) > 0 && n <= 3){
        memcpy(was, g_mem + o + 0x40u, 8u * (uint32_t)n);
        for (int i = 1; i < n; i++) if (!MR8(o + 0x70u + (uint32_t)i) && k > 1.0f) MR8(o + 0x70u + (uint32_t)i) = 1;
    } else n = 0;
    sub_0045ed40_orig(c);
    static int lg = -1; if (lg < 0) lg = getenv("LOOKLOG") != NULL;
    if (lg){ static uint32_t t; static uint32_t said; t += ticks; if (t - said >= 256u){ said = t; fprintf(stderr, "[look] wind x%.2f: clouds at %.4f %.4f after %u ticks\n", (double)k, (double)MRF32(o + 0x48u), (double)MRF32(o + 0x4Cu), t); } }
    for (int i = 1; i < n; i++){
        float now[2], sp[2]; memcpy(now, g_mem + o + 0x40u + 8u * (uint32_t)i, 8); memcpy(sp, g_mem + o + 0xA4u + 24u * (uint32_t)i, 8);
        const int still = sp[0] == 0.0f && sp[1] == 0.0f;
        for (int j = 0; j < 2; j++){
            float d = still ? (float)(ticks & 0xFFu) * (j ? 0.766f : 0.643f) * (i == 1 ? 3.0e-6f : 1.0e-5f) * (k - 1.0f) : now[j] - was[2 * i + j];
            if (d > 0.5f) d -= 1.0f; else if (d < -0.5f) d += 1.0f;
            float p = was[2 * i + j] + (still ? d : d * k);
            p -= floorf(p);
            memcpy(g_mem + o + 0x40u + 8u * (uint32_t)i + 4u * (uint32_t)j, &p, 4);
        }
    }
}

/* ---- the lightning, the game's own (user 2026-12-26: "the whole track glows, make it as in the original") ----
 * It lights nothing but a patch of a dome's colours: a grid (+00 its sparks, their +1918 = 1 while they burn; +14 the colours now, +18
 * the same without the sparks, +20 its side), 0045DF50 every tick: the colours back, then every spark's cell a little brighter, up to
 * the colour the sky's lightning picture has there ([00627E3C]: 7 x 7 cells around the middle, 16 bytes each: alpha, r, g, b; the
 * Autobahn's is blue-white, a sky without one is all 255). By night the dome is dark and the patch went dark with it. So a night's
 * sparks burn on black: +14 is their light alone, and the dome is drawn twice, from +18 and then the patch, added (sub_0045d470). */
void r_sky_layer(int kind) __attribute__((weak));      /* runtime/web/r_web.c: 1 a dome, 2 the backdrop, 0 neither */
void r_sky_flash(float k) __attribute__((weak));       /* the dome's draws are the patch alone, by k; 0 = the dome itself */
void sub_0045df50_orig(CPU *);
#define GRID_CELLS (32u * 32u)
static uint32_t g_burn[4];                             /* the grids whose +14 is a patch alone */
static int burn_at(uint32_t p){ for (int i = 0; i < 4; i++) if (g_burn[i] == p) return i; return -1; }
static uint32_t grid_cells(uint32_t p){                /* 0 = no grid */
    if (p < 0x10000u || p >= GUEST_END - 0x40u) return 0;
    const uint32_t sp = MR32(p), a = MR32(p + 0x14u), b = MR32(p + 0x18u), side = MR32(p + 0x20u);
    if (sp < 0x10000u || sp >= GUEST_END - 0x2000u || !side || side > 32u) return 0;
    return a >= 0x10000u && a < GUEST_END - 4u * GRID_CELLS && b >= 0x10000u && b < GUEST_END - 4u * GRID_CELLS ? side * side : 0u;
}
static void grid_black(uint32_t at, uint32_t cells){ for (uint32_t i = 0; i < cells; i++) MR32(at + 4u * i) &= 0xFF000000u; }
/* a sky without a lightning picture: the Autobahn's kind of patch, bright and bluish in the middle, ragged and dim outside */
static void bolt_picture(void){
    const uint32_t t = MR32(0x00627E3Cu);
    if (t < 0x10000u || t >= GUEST_END - 0x400u) return;
    for (uint32_t i = 0; i < 49u * 4u; i++) if (MR32(t + 4u * i) != 255u) return;
    uint32_t r = 77u;
    for (int y = -3; y <= 3; y++) for (int x = -3; x <= 3; x++){
        r = r * 1664525u + 1013904223u;
        const float d = (float)(x * x + y * y), j = (float)(r >> 24) / 255.0f;
        const float f = d > 1.5f && j < 0.3f ? 0.0f : expf(-d / 4.5f) * (d > 0.5f ? 0.65f + 0.35f * j : 1.0f);
        const uint32_t at = t + 16u * (uint32_t)((y + 3) * 7 + x + 3);
        MR32(at + 4u) = (uint32_t)(210.0f * f); MR32(at + 8u) = (uint32_t)(228.0f * f); MR32(at + 12u) = (uint32_t)(255.0f * f);
    }
}
void sub_0045df50(CPU *restrict c){
    const uint32_t p = c->ecx, cells = grid_cells(p);
    /* by day as it is; the game's own night tracks too, until the value is changed */
    const int split = cells && r_sky_flash && (lm_night() > 0.0f || pu_look(NL_BOLT) != 1.0f);
    const int at = burn_at(p);
    if (split && MR8(MR32(p) + 0x1918u)){
        /* [esp+8] = the game's steps (32 a second) since the last frame. Without one the game draws no spark at all: at its 30 frames a
         * second that never came up, at 60 and more the patch was gone on most of them. Here it stays until the next step */
        if (at >= 0 && (int32_t)ARG(1) <= 0){ POP32(c->eip); c->esp += 8u; return; }
        static uint32_t base[GRID_CELLS];
        const uint32_t now = MR32(p + 0x14u), clean = MR32(p + 0x18u);
        memcpy(base, g_mem + clean, 4u * cells);
        grid_black(clean, cells);
        sub_0045df50_orig(c);
        memcpy(g_mem + clean, base, 4u * cells);
        if (!MR8(MR32(p) + 0x1918u)){ memcpy(g_mem + now, base, 4u * cells); if (at >= 0) g_burn[at] = 0; }       /* burnt out */
        else if (at < 0){ const int f = burn_at(0); g_burn[f < 0 ? 0 : f] = p; }
        return;
    }
    if (at >= 0) g_burn[at] = 0;
    sub_0045df50_orig(c);
    if (split && MR8(MR32(p) + 0x1918u)){              /* it starts: the colours are put by, no spark burns yet */
        bolt_picture();
        grid_black(MR32(p + 0x14u), cells);
        const int f = burn_at(0); g_burn[f < 0 ? 0 : f] = p;
    }
}

/* one layer of the sky is drawn (ecx = the sky: its layers' objects from +00; [esp+8] = which): the backdrop's ring (its draw is
 * 0045A1A0) or a dome with clouds, whose grids lie by its kind (the object's update: 0045B340 one, 0045BCE0 one for each of its +7C
 * textures, 0045C790 one) */
static int dome_grids(uint32_t o, uint32_t *g){
    const uint32_t vt = MR32(o), update = vt >= 0x5A0000u && vt < 0x5D0000u ? MR32(vt) : 0u;
    const uint32_t at = update == 0x0045B340u ? 0x30u : update == 0x0045BCE0u ? 0x34u : update == 0x0045C790u ? 0x70u : 0u;
    const uint32_t n = update == 0x0045BCE0u ? MR32(o + 0x7Cu) : 1u;
    int k = 0, burn = 0;
    for (uint32_t i = 0; at && i < n && i < 3u; i++){
        const uint32_t p = MR32(o + at + 4u * i);
        if (!grid_cells(p)) return 0;
        burn |= burn_at(p) >= 0; g[k++] = p;
    }
    return burn ? k : 0;
}
void lm_first(void);                                   /* runtime/pu_lemans.c */
void sub_0045d470(CPU *restrict c){
    lm_first();
    const uint32_t sky = c->ecx, i = ARG(1), o = i < 10u ? MR32(sky + 4u * i) : 0u, vt = o >= 0x10000u && o < GUEST_END - 4u ? MR32(o) : 0u;
    const int kind = vt >= 0x5A0000u && vt < 0x5D0000u && MR32(vt + 4u) == 0x0045A1A0u ? 2 : 1;
    if (!r_sky_layer || !r_sky_flash){ sub_0045d470_orig(c); return; }
    uint32_t g[3];
    const int n = kind == 1 && vt ? dome_grids(o, g) : 0;
    r_sky_layer(kind);
    if (!n){ sub_0045d470_orig(c); r_sky_layer(0); return; }
    static uint32_t now[3][GRID_CELLS];
    uint8_t args[0x40];
    const CPU was = *c;
    memcpy(args, g_mem + c->esp, sizeof args);
    for (int j = 0; j < n; j++){
        const uint32_t size = 4u * grid_cells(g[j]);
        memcpy(now[j], g_mem + MR32(g[j] + 0x14u), size);
        if (burn_at(g[j]) >= 0) memcpy(g_mem + MR32(g[j] + 0x14u), g_mem + MR32(g[j] + 0x18u), size);
    }
    sub_0045d470_orig(c);
    const float k = pu_look(NL_BOLT);
    if (k > 0.0f){
        for (int j = 0; j < n; j++){
            if (burn_at(g[j]) >= 0) memcpy(g_mem + MR32(g[j] + 0x14u), now[j], 4u * grid_cells(g[j]));
            else grid_black(MR32(g[j] + 0x14u), grid_cells(g[j]));
        }
        *c = was;
        memcpy(g_mem + c->esp, args, sizeof args);
        r_sky_flash(0.38f * k);                    /* the light of the day's patch over a grey sky; whole, it burns a black one white */
        sub_0045d470_orig(c);
        r_sky_flash(0.0f);
    }
    for (int j = 0; j < n; j++) memcpy(g_mem + MR32(g[j] + 0x14u), now[j], 4u * grid_cells(g[j]));
    r_sky_layer(0);
    static int lg = -1; if (lg < 0) lg = getenv("LOOKLOG") != NULL;
    if (lg){
        static int at; int top[3] = { 0, 0, 0 };
        for (int j = 0; j < n; j++) if (burn_at(g[j]) >= 0) for (uint32_t q = 0; q < grid_cells(g[j]); q++) if ((int)(now[j][q] & 255u) > top[j]) top[j] = (int)(now[j][q] & 255u);
        if (at++ % 60 == 0) fprintf(stderr, "[look] lightning x%.2f: %d grids, the brightest cells %d %d %d\n", (double)k, n, top[0], top[1], top[2]);
    }
}
