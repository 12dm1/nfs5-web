/* LM1: the endurance race (docs/tasks/LM1-le-mans-endurance.md).
 *
 * "24 hours of Le Mans" cut to 10 minutes of race time (user 2026-12-28; the laps row of the track screen shows it in the
 * "24 hours" mode, runtime/nettest.c duration_tick: laps 2; 1, 3 and 4 are the 3, 24 and 60 minutes of a room made by a page
 * from before that; LM_MINUTES overrides). Players read "10 min race (day-night cycle)". A race of the
 * "24 hours" mode (LM2: the Single Player
 * entry, runtime/ext/pur_hot_pursuit_menu.cpp pur_menu_endurance; online the race mode 4 of the MODE row) has no lap
 * target (99 laps; the lap times past the 8 the car holds are not kept, see lm_lap_slot); when the time is up every car still running finishes on the same tick, so the
 * finish order is the race order of that moment (the finish table 00416310 keeps is sorted by the progress +AF8, then the
 * finish tick +B14). The clock is the simulation tick (64 per second, stops in the pause): the green light is tick 0x1C0
 * (0040F0B0 starts every car's lap clock +B24 there).
 *
 * The time of day runs with it: 24 hours over the race, from LM_START_HOUR (default 16, the real start) back to it, the
 * night long and the dawn late (hours_since_start); lm_time_of_day() is what the renderer's day/night cycle reads.
 *
 *   LM_ENDURANCE=0   off
 *   LM_TRACKS=a,b    tests: every race on these tracks (directory names) is an endurance race (default none)
 *   LM_MINUTES=<m>   race length for every race, over the race time picked (a fraction is fine: 0.5 for tests)
 *   LM_START_HOUR=<h>
 *   LM_DAWN_AT=<0..1>   the dawn's share of the race (default 0.82; 0 = the clock runs evenly)
 *
 * Calls come from the overrides in runtime/pu_pur.c (the lap update 00416310 from 00416A14, the HUD text flush 0041A330
 * from 00425B1A). Wasm only: the HUD text is queued with a pointer into this module's data, which the guest can read
 * because the guest's memory starts at linear 0 (the native build keeps the stock race). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "cpu.h"
#include "pu_cars.h"
#include "pu_nlook.h"

uint32_t pur_call(uint32_t fn, uint32_t ecx, const uint32_t *args, int n);

#define SIMTICK     0x00606AC4u
#define GREEN_TICK  0x1C0u
#define RACE_MODE   0x006573E8u   /* 3 = network race */
#define RACE_TYPE   0x006573ECu
#define RACE_LAPS   0x006573F0u
#define TRACK_NAME  0x00657444u
#define COMM_MODE   0x00657404u   /* != 0: a network race (ON1 moved the race mode to 00657408, patches/exe_v35.txt) */
#define NET_RMODE   0x00657408u   /* the online race mode (the MODE row): 4 = 24 hours */
#define PLAYER_ID   0x0065741Cu
#define END_STATE   0x00606850u   /* the player's race-over countdown (00416310's finish) */
#define RACE_OBJ    0x00628C70u

#define HUD_W       0x006C1F00u   /* the HUD's virtual size (runtime/pu_ext.c) */
#define HUD_H       0x006C1F04u
#define WRONG_WAY   0x0060CA0Cu   /* HWrongWay: +10 text visual, +14 its font */
#define HUD_TIME    0x0060CA1Cu   /* HTime: label / value visuals +C4 / +C8 (font +14, colour +24) */
#define HUD_TIME_VT 0x005B31A0u
#define QUEUE_TEXT  0x00419E10u
#define TRAY_QUAD   0x00419F90u
#define TEXT_BOX    0x0053ECE0u           /* cdecl(font, text, &x, &y, &w, &h): a font's text box */
#define SCHEME_COL  0x004204F0u

static int g_cfg = -1;
static char g_tracks[256] = "";
static double g_minutes = 10.0, g_start_hour = 16.0;
static double g_env_minutes;      /* LM_MINUTES, 0 = the race time picked in the menu */
static const double k_race_minutes[4] = { 3.0, 10.0, 24.0, 60.0 };   /* laps 1..4 (strings 30107..30110); the menus give 2 */
static double g_dawn_at = 0.82;     /* the dawn's share of the race (hours_since_start) */

static uint32_t g_last_tick;      /* a smaller tick = a new race */
static int g_race = -1;           /* this race: -1 unknown, 0 normal, 1 endurance */
static double g_hour = -1.0;      /* TOD1 (runtime/pu_daytime.c): a race whose clock stands still at this hour, -1 = none */
/* out of a race: from a video mode set (pu_night_left, thrash_hle.c) to the next race's first HUD frame. The hour stayed with the last
 * race, and the menus' cars, lit by the game's same light layer (lm_ambient_push), kept the night (user 2026-12-26) */
static int g_out = 1;
#define LIT (!g_out && (g_race == 1 || g_hour >= 0.0))      /* the light of the hour is on */
double pu_daytime_hour(const char *dir);
static char g_gt4_tracks[256] = "lemans,nurburg";   /* LM_GT4_TRACKS (as runtime/ext/hs_ai.cpp): the morning mist's tracks */
static int g_gt4;                 /* this race is on one of them */
static float g_mist_d = 0.002f;   /* LM_MIST: the mist's fog density at its thickest (1/m: 26 % at 150 m, 55 % at 400 m); 0 = off */
/* NIGHT4 rainy day (see light_update): the sky and its backdrop under the mist up to, the mist, the light dimmed by, the
 * mist colour */
#define RAIN_SKY 0.95f
static float g_rain_fog = 0.005f, g_rain_dim = 0.22f;
static const float g_rain_rgb[3] = { 0.47f, 0.51f, 0.57f };
/* ... by night: about the track's own night sky (Monaco's top 0.13 .. 0.15; the mist x the night's light went near black, so it
 * showed only with the dawn's light: user 2026-12-19 "20 % before the dawn, 100 % a few minutes later"), and the rain's
 * streaks lit by the town's lamps (the world's 0.11 hid them) */
static const float g_rain_night_rgb[3] = { 0.14f, 0.16f, 0.17f };
static const float g_rain_lit[3] = { 0.45f, 0.45f, 0.45f };
static int g_frozen;
static uint32_t g_freeze_tick;
static uint32_t g_best[32];       /* each racer's best lap in ticks (by its id +520), 0 = no lap finished (lm_lap_done) */
static int g_lamps;               /* the lamps were switched on at dusk */
static int g_lamps_logged;        /* the start's lamps were logged (once a race) */

static void config(void){
    if (g_cfg >= 0) return;
    const char *e = getenv("LM_ENDURANCE");
    g_cfg = !(e && *e == '0');
    if ((e = getenv("LM_TRACKS")) && *e) snprintf(g_tracks, sizeof g_tracks, "%s", e);
    if ((e = getenv("LM_MINUTES")) && *e && atof(e) > 0) g_minutes = g_env_minutes = atof(e);
    if ((e = getenv("LM_START_HOUR")) && *e) g_start_hour = atof(e);
    if ((e = getenv("LM_DAWN_AT")) && *e) g_dawn_at = atof(e);
    if ((e = getenv("LM_GT4_TRACKS")) && *e) snprintf(g_gt4_tracks, sizeof g_gt4_tracks, "%s", e);
    if ((e = getenv("LM_MIST")) && *e) g_mist_d = (float)atof(e);
    if ((e = getenv("NIGHT4_FOG")) && *e) g_rain_fog = (float)atof(e);
    if ((e = getenv("NIGHT4_DIM")) && *e) g_rain_dim = (float)atof(e);
    fprintf(stderr, "[lm] LM1 endurance %s: tracks '%s', %.2f min, start %.1f h, dawn at %.0f %%\n", g_cfg ? "on" : "off",
            g_tracks, g_minutes, g_start_hour, g_dawn_at * 100.0);
}

static int in_list(const char *csv, const char *name){
    char list[256]; snprintf(list, sizeof list, "%s", csv);
    for (char *t = strtok(list, ","); t; t = strtok(NULL, ","))
        if (!strcasecmp(t, name)) return 1;
    return 0;
}

static uint32_t limit_ticks(void){ return (uint32_t)(g_minutes * 60.0 * 64.0 + 0.5); }

/* is this race an endurance race? (decided once per race, at its first lap update) */
int lm_race_on(void){
#ifndef __wasm__
    return 0;
#else
    config();
    if (!g_cfg) return 0;
    const uint32_t tick = MR32(SIMTICK);
    if (tick < g_last_tick || g_race < 0){
        char name[32]; memcpy(name, g_mem + TRACK_NAME, 31); name[31] = 0;
        int pur_menu_endurance(void);
        const int net = MR32(COMM_MODE) != 0u && MR32(RACE_MODE) == 3u;
        const int mode = net ? MR32(NET_RMODE) == 4u : pur_menu_endurance();
        g_race = (mode || (g_tracks[0] && in_list(g_tracks, name))) && MR32(RACE_TYPE) != 3u;   /* not a knockout */
        g_gt4 = in_list(g_gt4_tracks, name);
        g_hour = g_race ? -1.0 : pu_daytime_hour(name);
        if (g_hour >= 0.0) fprintf(stderr, "[lm] TOD1 race on '%s' at %.1f h\n", name, g_hour);
        g_frozen = 0; g_lamps = 0; g_lamps_logged = 0;
        memset(g_best, 0, sizeof g_best);
        if (g_race){
            /* the race time: the laps of the menu's race time row (1..4; online the creator's, as the laps go to everyone) */
            const uint32_t laps = MR32(RACE_LAPS);
            g_minutes = g_env_minutes > 0 ? g_env_minutes : !mode ? 10.0 : k_race_minutes[laps < 1u ? 1 : laps > 4u ? 3 : laps - 1u];
            MR32(RACE_LAPS) = 99u;   /* no lap target: the time decides */
            fprintf(stderr, "[lm] LM1 race on '%s': endurance %.2f min (%s, mode %u, type %u, laps %u -> %u, racers %u)\n", name,
                    g_minutes, net ? "online 24 hours" : mode ? "24 hours" : "LM_TRACKS", MR32(RACE_MODE), MR32(RACE_TYPE),
                    laps, MR32(RACE_LAPS), MR32(CARS_N_RACERS));
        }
    }
    g_last_tick = tick;
    return g_race;
#endif
}

/* will the race being set up be an endurance race? (as lm_race_on decides, without touching its state: the track's load,
 * runtime/pu_night.c pu_file_redirect) */
int lm_endurance_pending(void){
#ifndef __wasm__
    return 0;
#else
    config();
    if (!g_cfg) return 0;
    char name[32]; memcpy(name, g_mem + TRACK_NAME, 31); name[31] = 0;
    int pur_menu_endurance(void);
    const int net = MR32(COMM_MODE) != 0u && MR32(RACE_MODE) == 3u;
    const int mode = net ? MR32(NET_RMODE) == 4u : pur_menu_endurance();
    return (mode || (g_tracks[0] && in_list(g_tracks, name))) && MR32(RACE_TYPE) != 3u;
#endif
}

/* will the light of an hour be on in the race being set up (24 hours, or a time of day that is not the track's own)? */
int lm_light_pending(void){
#ifndef __wasm__
    return 0;
#else
    if (lm_endurance_pending()) return 1;
    char name[32]; memcpy(name, g_mem + TRACK_NAME, 31); name[31] = 0;
    return pu_daytime_hour(name) >= 0.0;
#endif
}

/* seconds of race time (0 before the green light) */
double lm_race_seconds(void){
    const uint32_t tick = g_frozen ? g_freeze_tick : MR32(SIMTICK);
    return tick > GREEN_TICK ? (tick - GREEN_TICK) / 64.0 : 0.0;
}

/* The clock does not run evenly: the night is long and the dawn comes late, so the race ends a little after sunrise
 * (user 2026-12-15). Keys: (time of day, share of the race); between them linear. With the defaults: start 16:00, sunset
 * 21:30 at 30 % (3:00 of 10 minutes), dawn 05:30 at 82 % (8:12), full day 09:00 at 90 %, finish 16:00.
 *   LM_DAWN_AT=<0..1>  the dawn's share (09:00 follows 8 % later); 0 = the clock runs evenly */
static double hours_since_start(double f){
    const double sh = g_start_hour;
    #define SINCE(h) ((h) - sh + ((h) < sh ? 24.0 : 0.0))
    const double k[5][2] = { { 0.0, 0.0 }, { SINCE(21.5), 0.30 }, { SINCE(5.5), g_dawn_at }, { SINCE(9.0), g_dawn_at + 0.08 },
                             { 24.0, 1.0 } };
    #undef SINCE
    int ok = g_dawn_at > 0.30 && g_dawn_at + 0.08 < 1.0;
    for (int i = 1; i < 5 && ok; i++) ok = k[i][0] > k[i - 1][0] && k[i][1] > k[i - 1][1];
    if (!ok) return 24.0 * f;                      /* an odd start hour: evenly */
    int i = 1;
    while (i < 4 && f > k[i][1]) i++;
    return k[i - 1][0] + (k[i][0] - k[i - 1][0]) * (f - k[i - 1][1]) / (k[i][1] - k[i - 1][1]);
}

/* hours, 0..24: the race's time of day (the renderer's day/night); -1 = the track's own light */
double lm_time_of_day(void){
    if (g_race != 1) return g_hour;
    double f = lm_race_seconds() / (g_minutes * 60.0);
    if (f > 1.0) f = 1.0;
    double h = g_start_hour + hours_since_start(f);
    while (h >= 24.0) h -= 24.0;
    return h;
}

/* ---- the day and the night: the light of the hour (June at Le Mans: sunset ~22:00, sunrise ~6:00) ----
 * keys: hour, the world's light (rgb, x the game's colours), the sky's; between them linear, around midnight too.
 * LM_NIGHT=<k>: the night's world light x k (tests; 1 = as below) */
static const float k_light[][7] = {
    {  4.50f, 0.14f, 0.16f, 0.26f, 0.03f, 0.04f, 0.10f },   /* night */
    {  5.50f, 0.30f, 0.30f, 0.42f, 0.20f, 0.22f, 0.40f },   /* dawn */
    {  6.25f, 0.75f, 0.58f, 0.50f, 0.85f, 0.55f, 0.45f },   /* sunrise */
    {  7.50f, 0.95f, 0.90f, 0.85f, 0.95f, 0.90f, 0.88f },
    {  9.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f },   /* day */
    { 18.50f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f, 1.00f },
    { 20.25f, 1.00f, 0.82f, 0.62f, 1.00f, 0.80f, 0.60f },   /* golden hour */
    { 21.50f, 0.70f, 0.45f, 0.35f, 0.90f, 0.45f, 0.30f },   /* sunset */
    { 22.25f, 0.30f, 0.28f, 0.40f, 0.18f, 0.16f, 0.32f },   /* dusk */
    { 23.00f, 0.14f, 0.16f, 0.26f, 0.03f, 0.04f, 0.10f },   /* night */
};
#define N_LIGHT ((int)(sizeof k_light / sizeof k_light[0]))
static float g_dark;              /* 0 day .. 1 night: the headlights' strength (pu_paint.c), the lamps */

static void light_at(double h, float *world, float *sky){
    int i = 0;
    while (i < N_LIGHT && k_light[i][0] <= h) i++;
    const float *a = k_light[(i + N_LIGHT - 1) % N_LIGHT], *b = k_light[i % N_LIGHT];
    double ha = a[0], hb = b[0];
    if (i == 0) ha -= 24.0;                     /* before the first key: from the last one, yesterday */
    if (i == N_LIGHT) hb += 24.0;               /* after the last key: to the first one, tomorrow */
    const float t = hb > ha ? (float)((h - ha) / (hb - ha)) : 0.0f;
    for (int k = 0; k < 3; k++){ world[k] = a[1 + k] + (b[1 + k] - a[1 + k]) * t; sky[k] = a[4 + k] + (b[4 + k] - a[4 + k]) * t; }
}

float lm_night(void){ return LIT ? g_dark : 0.0f; }

void r_daylight(int on, const float *world, const float *sky) __attribute__((weak));   /* runtime/web/r_web.c */
void r_mist(float density, const float *rgb) __attribute__((weak));                    /* runtime/web/r_web.c */
void r_mist_sky(float amount, const float *rgb) __attribute__((weak));                  /* runtime/web/r_web.c */
void r_sky_dome(int on, const float *rgb) __attribute__((weak));                        /* runtime/web/r_web.c */
void r_rain_light(const float *rgb) __attribute__((weak));                              /* runtime/web/r_web.c */
int pu_night_rain(void);                                                                /* runtime/pu_night.c */

/* NIGHT4 rainy day (user 2026-12-18: "a rainy day: heavy fog, no hills to see, the track darker"; then "the night's
 * atmosphere is the original's: fog the sky, the backdrop and the track"): on a night track whose day is rainy
 * (pu_night_rain) the track's own sky stays (its night gradient and backdrop, by the stock's light: 1 at night) and the day
 * is a rain-grey mist over all of it (the track g_rain_fog: 52 % at 150 m; the sky and backdrop RAIN_SKY), the light
 * g_rain_dim darker, the rain (pu_night.c 0045A8E0) and darker track colours, all by the weather of the hour (rain_at: in
 * from 00:30, the second half of the night before the dawn, full 05:00 .. 19:30, gone at 23:00; user: "the rain came and went
 * at once with the light", then "it still comes in a few minutes at the dawn": the dawn's hours run 3 times faster than the
 * night's, lm_time_of_day, so the rain is all in by the dawn). NIGHT4_FOG, NIGHT4_DIM override. */
static float rain_at(double h){
    float t;
    if (h < 0.5 || h >= 23.0) return 0.0f;
    if (h < 5.0) t = (float)((h - 0.5) / 4.5);
    else if (h < 19.5) return 1.0f;
    else t = (float)((23.0 - h) / 3.5);
    return t * t * (3.0f - 2.0f * t);
}
float lm_rain(void){ return LIT && pu_night_rain() ? rain_at(lm_time_of_day()) : 0.0f; }

/* LM2 morning mist (user 2026-12-15: "a little morning fog at dawn, on the GT4 tracks only"): from 04:30 it thickens to
 * 05:45, holds to 06:45 and is gone by 09:00 (with the race's clock about 7:32 .. 8:59 of 10 minutes); a pale blue-grey that
 * the light of the hour tints */
static float mist_at(double h){
    if (h < 4.5 || h >= 9.0) return 0.0f;
    if (h < 5.75) return (float)((h - 4.5) / 1.25);
    if (h < 6.75) return 1.0f;
    return (float)((9.0 - h) / 2.25);
}

/* LM2 the sun's course (user 2026-12-15: "the sun should go down for the night"). The game places the sun once, when the
 * track loads (00460780: the sky .bin's sun on its dome, into the sun object +0x11C), and its draw 00460290 projects +0x11C
 * every frame. Before that draw (pu_hooks.c 45D6F6 / 45D25C, ecx = the sun object 00627E5C) an endurance race moves it: at
 * the start hour where the track has it, then along an arc that sets at 21:36 and rises at 05:36 (the light keys' sunset and
 * sunrise), turning 15 degrees an hour; under the horizon it goes straight down, out of every view. The track's own place is
 * read back from the object (any value there that is not ours is the game's: a new load), not recomputed from the .bin: the
 * rotation by the sky's angle did not match on Le Mans (loaded -354, 56, 15, the ATM1 formula 353, 56, -31). Other races
 * are left as loaded (written back if an endurance race moved this object). */
static double sun_arc(double h){   /* + over the day arc (sin, 1 at its middle), - over the night arc */
    const double rise = 5.6, set = 21.6, day = set - rise;
    h = fmod(h + 24.0, 24.0);
    if (h >= rise && h <= set) return sin(M_PI * (h - rise) / day);
    const double n = h > set ? h - set : h + 24.0 - set;
    return -sin(M_PI * n / (24.0 - day));
}
void lm_sun(uint32_t sun){
#ifdef __wasm__
    static uint32_t obj;
    static float base[3], ours[3];
    if (!sun) return;
    float cur[3] = { MRF32(sun + 0x11Cu), MRF32(sun + 0x120u), MRF32(sun + 0x124u) };
    if (sun != obj || memcmp(cur, ours, sizeof cur)){   /* the game's own place (a new object, or loaded again) */
        obj = sun; memcpy(base, cur, sizeof base); memset(ours, 0, sizeof ours);
    }
    /* NIGHT4 rainy day: the track's own sun (Monaco's night one is at the top of the sky: the light the cars' paint takes,
     * renderer.ts sunVisibility; moved down, the cars went dull at night: user 2026-12-19); the rain's sky hides it by day */
    if (!LIT || pu_night_rain()){
        if (memcmp(cur, base, sizeof cur)){ MRF32(sun + 0x11Cu) = base[0]; MRF32(sun + 0x120u) = base[1]; MRF32(sun + 0x124u) = base[2]; }
        memset(ours, 0, sizeof ours);
        return;
    }
    const double hz = sqrt((double)base[0] * base[0] + (double)base[2] * base[2]), dist = sqrt(hz * hz + (double)base[1] * base[1]);
    if (dist < 1e-3) return;
    const double e0 = atan2((double)base[1], hz), a0 = atan2((double)base[2], (double)base[0]);
    const double h = lm_time_of_day(), s0 = sun_arc(g_start_hour);
    /* the arc's top: the start hour's height where the track has it (12 .. 70 degrees: a low track sun still climbs) */
    double top = s0 > 0.2 ? e0 / s0 : e0 / 0.2;
    if (top < 12.0 * M_PI / 180.0) top = 12.0 * M_PI / 180.0;
    if (top > 70.0 * M_PI / 180.0) top = 70.0 * M_PI / 180.0;
    const double sa = sun_arc(h), e = sa >= 0.0 ? top * sa : 25.0 * M_PI / 180.0 * sa;
    const double a = a0 + (h - g_start_hour + (h < g_start_hour ? 24.0 : 0.0)) * (15.0 * M_PI / 180.0);
    float p[3];
    if (e < 0.5 * M_PI / 180.0){ p[0] = 0.0f; p[1] = (float)-dist; p[2] = 0.0f; }   /* set: straight down */
    else { p[0] = (float)(dist * cos(e) * cos(a)); p[1] = (float)(dist * sin(e)); p[2] = (float)(dist * cos(e) * sin(a)); }
    MRF32(sun + 0x11Cu) = p[0]; MRF32(sun + 0x120u) = p[1]; MRF32(sun + 0x124u) = p[2];
    ours[0] = MRF32(sun + 0x11Cu); ours[1] = MRF32(sun + 0x120u); ours[2] = MRF32(sun + 0x124u);
    static double last_h = -1.0;
    if (last_h < 0.0 || fabs(h - last_h) >= 1.0){ last_h = h;
        fprintf(stderr, "[lm] LM2 sun at %05.2f h: elevation %.1f deg (track %.1f at %.1f %.1f %.1f), azimuth %+.0f deg\n", h,
                e * 180.0 / M_PI, e0 * 180.0 / M_PI, (double)base[0], (double)base[1], (double)base[2], (a - a0) * 180.0 / M_PI); }
#else
    (void)sun;
#endif
}

/* every frame (the HUD flush): the renderer's light, the lamps at dusk and dawn */
/* TOD1 (user 2026-12-26, "the car is very dark in places, Pyrenees"): the light the game's car light layer (00446530,
 * runtime/pu_paint.c) takes from [006115CC]: the ambient +1Ch and the sun's colour +90h (rgb floats).  The game sets them
 * every frame for the place on the track: .13 .. .37 ambient on the stock day tracks with trees and rocks, 1 and more on the
 * NFS4 tracks.  At night the light of the road under the car (pu_night.c) came on top and a car's shaded side went black.  The
 * sun goes with the day: for the layer's run the ambient is raised to 1 by the night and the sun halved. */
static float g_amb[6]; static uint32_t g_amb_s;
void lm_ambient_push(void){
    g_amb_s = 0;
    if (!LIT || g_dark <= 0.0f || MR16(0x00628A28u)) return;           /* the game's own night tracks light their cars themselves */
    const uint32_t S = MR32(0x006115CCu);
    if (S < 0x10000u || S >= GUEST_END - 0x100u) return;
    memcpy(g_amb, g_mem + S + 0x1Cu, 12); memcpy(g_amb + 3, g_mem + S + 0x90u, 12);
    const float amb = 0.299f * g_amb[0] + 0.587f * g_amb[1] + 0.114f * g_amb[2];
    if (!(amb >= 0.0f && amb < 1.0f)) return;
    const float w = g_dark * (amb < 0.3f ? 1.0f : (1.0f - amb) / 0.7f);
    float put[6];
    for (int j = 0; j < 3; j++){ put[j] = g_amb[j] < 1.0f ? g_amb[j] + (1.0f - g_amb[j]) * g_dark : g_amb[j]; put[3 + j] = g_amb[3 + j] * (1.0f - 0.5f * w); }
    memcpy(g_mem + S + 0x1Cu, put, 12); memcpy(g_mem + S + 0x90u, put + 3, 12);
    g_amb_s = S;
    static int said; if (!said){ said = 1; fprintf(stderr, "[lm] TOD1 a car's ambient %.2f -> %.2f, sun %.2f -> %.2f (night %.2f)\n",
                                                   (double)g_amb[1], (double)put[1], (double)g_amb[4], (double)put[4], (double)g_dark); }
}
void lm_ambient_pop(void){
    if (!g_amb_s) return;
    memcpy(g_mem + g_amb_s + 0x1Cu, g_amb, 12); memcpy(g_mem + g_amb_s + 0x90u, g_amb + 3, 12); g_amb_s = 0;
}

static void light_update(void){
    if (!r_daylight) return;
    if (!LIT){ r_daylight(0, NULL, NULL); if (r_mist) r_mist(0.0f, NULL); if (r_mist_sky) r_mist_sky(0.0f, NULL);
                      if (r_sky_dome) r_sky_dome(0, NULL); if (r_rain_light) r_rain_light(NULL); g_dark = 0.0f; return; }
    float world[3], sky[3];
    light_at(lm_time_of_day(), world, sky);
    static float night_k = -1.0f;
    if (night_k < 0.0f){ const char *e = getenv("LM_NIGHT"); night_k = e && *e ? (float)atof(e) : 1.0f; }
    const float lum = 0.299f * world[0] + 0.587f * world[1] + 0.114f * world[2];
    if (night_k != 1.0f && lum < 0.999f){ const float k = 1.0f + (night_k - 1.0f) * (1.0f - lum); for (int j = 0; j < 3; j++) world[j] *= k; }
    float dk = (0.65f - lum) / 0.45f;
    g_dark = dk < 0.0f ? 0.0f : dk > 1.0f ? 1.0f : dk;
    const int rain = pu_night_rain();
    const float w = rain ? rain_at(lm_time_of_day()) : 0.0f;
    if (rain){ const float d = 1.0f - g_rain_dim * w; for (int j = 0; j < 3; j++){ world[j] *= d; sky[j] *= d; } }
    r_daylight(1, world, sky);
    /* the track's own (night) sky and backdrop: the hour's sky light by day, the stock's 1 by night */
    float dome[3];
    for (int j = 0; j < 3; j++) dome[j] = sky[j] + (1.0f - sky[j]) * g_dark;
    if (r_sky_dome) r_sky_dome(rain, dome);
    if (r_rain_light){
        float lit[3];
        for (int j = 0; j < 3; j++) lit[j] = world[j] + (g_rain_lit[j] - world[j]) * g_dark;
        r_rain_light(rain || pu_look(NL_RAIN) > 0.0f ? lit : NULL);      /* TOD2: the night tool's rain too (in the world's light it is not to be seen) */
    }
    if (r_mist){
        static const float rgb[3] = { 0.80f, 0.83f, 0.87f };
        const float m = g_gt4 && g_mist_d > 0.0f ? mist_at(lm_time_of_day()) : 0.0f;
        /* the rain's mist as seen: grey in the light of the hour by day, the night sky's by night; the shader tints a mist's
         * colour by the draw's light (the track's: the world's, the sky's: the dome's), so each gets it divided by that */
        float fog[3], trgb[3], srgb[3];
        for (int j = 0; j < 3; j++){
            const float day = g_rain_rgb[j] * world[j];
            fog[j] = day + (g_rain_night_rgb[j] - day) * g_dark;
            trgb[j] = fog[j] / (world[j] > 1e-3f ? world[j] : 1e-3f);
            srgb[j] = fog[j] / (dome[j] > 1e-3f ? dome[j] : 1e-3f);
        }
        if (rain) r_mist(g_rain_fog * w, trgb);
        else r_mist(m * g_mist_d, rgb);
        if (r_mist_sky) r_mist_sky(rain ? RAIN_SKY * w : 0.0f, srgb);
        static int said;
        if (rain && !said){ said = 1; fprintf(stderr, "[lm] NIGHT4 rainy day: mist %.4f, light x%.2f, the weather %.2f now (at %.2f h)\n",
                                                (double)g_rain_fog, (double)(1.0f - g_rain_dim), (double)w, lm_time_of_day()); }
        if (!rain) said = 0;
        static int hour = -1;   /* once a game hour: the weather (the same on every machine online) */
        const int hh = (int)lm_time_of_day();
        if (rain && hh != hour){ hour = hh; float lm_rain(void);
            fprintf(stderr, "[lm] NIGHT4 at %05.2f h (%.1f s of race): the weather %.2f, night %.2f, rain %.2f\n", lm_time_of_day(),
                    lm_race_seconds(), (double)w, (double)g_dark, (double)lm_rain()); }
        if (!rain) hour = -1;
    }
    /* the lamps (car+D87 bits 0..1, synced online by pu_net.c): on for every racer from the start (the user's default on
     * this track; forced through the countdown and the first second, which the race setup may clear), again at dusk for a
     * racer who switched them off; never off at dawn (a human may still switch his off) */
    const int start = MR32(SIMTICK) < GREEN_TICK + 64u, dusk = g_dark > 0.5f;
    if (g_dark < 0.2f) g_lamps = 0;               /* daylight: the next dusk switches them on again */
    if (start || (dusk && !g_lamps)){
        const int n = (int)MR32(CARS_N_RACERS);
        int set = 0;
        for (int i = 0; i < n && i < CARS_MAX; i++){
            const uint32_t car = MR32(CARS_L_RACER + 4u * (uint32_t)i);
            if (!car) continue;
            if ((MR8(car + 0xD87u) & 3u) != 3u){ MR8(car + 0xD87u) |= 3u; set++; }
        }
        if (dusk && !g_lamps){
            g_lamps = 1;
            fprintf(stderr, "[lm] LM1 %02d:%02d lamps on at dusk (light %.2f, %d switched)\n", (int)lm_time_of_day(),
                    (int)((lm_time_of_day() - (int)lm_time_of_day()) * 60.0), (double)lum, set);
        } else if (set && !g_lamps_logged){
            g_lamps_logged = 1;
            fprintf(stderr, "[lm] LM1 lamps on at the start (%d switched, tick %u)\n", set, MR32(SIMTICK));
        }
    }
}

/* A car holds 8 lap times; past lap 8 they are not kept (lm_lap_slot), lm_lap_done keeps the best of all. At the time up
 * the slots get that best alone, so the race end's smallest slot is the best lap of the race. A car that finished no lap
 * keeps 0 (the summary shows 00:00.00, no lap record): its first slot could hold a stale time (28:02.48 on a 3-minute
 * race, 2026-12-15) */
static void best_into_slots(uint32_t car){
    for (uint32_t k = 0; k < 8u; k++) MR32(car + 0xB28u + 4u * k) = 0;
    MR32(car + 0xB28u) = g_best[MR32(car + 0x520u) & 31u];
}

/* the time is up: every racer still running finishes now, in the order of the race */
static void freeze(uint32_t tick){
    g_frozen = 1; g_freeze_tick = tick;
    const int n = (int)MR32(CARS_N_RACERS);
    const uint32_t player = MR32(PLAYER_ID);
    char order[512]; int o = 0;
    for (int i = 0; i < n && i < CARS_MAX; i++){
        const uint32_t car = MR32(CARS_L_RACER + 4u * (uint32_t)i);
        if (!car || MR32(car + 0xB50u)) continue;
        MR32(car + 0xB50u) = 2u;           /* finished */
        MR32(car + 0xB14u) = tick;         /* all on one tick: the progress +AF8 orders them */
        MR32(car + 0xB24u) = tick - GREEN_TICK;   /* as the stock finish leaves it: the race time the board shows */
        if (MR32(car + 0x520u) == player){
            uint32_t end = 0x14u;
            const uint32_t r = MR32(RACE_OBJ);
            if (r && MR32(r + 8u) && !MR8(r + 0xBFu) && MR32(COMM_MODE)) end = 10u;
            MR32(END_STATE) = end;
        }
        best_into_slots(car);
        o += snprintf(order + o, sizeof order - o, " %u:lap%d+%.2f/p%d/best%.2f", MR32(car + 0x520u), (int)MR32(car + 0xB20u),
                      (double)*(float *)(g_mem + car + 0xAF8u), (int)MR32(car + 0xB48u), g_best[MR32(car + 0x520u) & 31u] / 64.0);
        if (o > (int)sizeof order - 48) break;
    }
    /* The race end (00416AC0) copies the lap times of 006573F0 laps from +B28 to +CDC and takes the smallest that is not 0
     * as the best lap (+CFC: the summary's BEST LAP, the lap records). With 99 laps it read 91 dwords past the 8 slots (the
     * position, the state...) and wrote them over +CFC..+E68: every racer's best lap became 00:00.01 (a 1 there) and went
     * into the lap records (user 2026-12-15). Every car has finished now, so the lap update (00416310) leaves them alone and
     * the race can have the 8 laps the slots hold again. */
    MR32(RACE_LAPS) = 8u;
    fprintf(stderr, "[lm] LM1 time up at %.1f s: finish%s\n", (tick - GREEN_TICK) / 64.0, order);
}

/* The lap update stores the lap time at car +B28 + 4 x lap unchecked; the car holds 8 (+B48 is its race position, which a
 * 9th lap overwrote: the position board read past its rows, PUR-W). Past lap 8 the dword there is kept: the address to keep
 * (runtime/pu_pur.c restores it after the stock body), or 0 */
uint32_t lm_lap_slot(uint32_t car){
    if (g_race != 1 || !car) return 0;
    const int32_t lap = (int32_t)MR32(car + 0xB20u);
    return lap >= 8 && lap < 100 ? car + 0xB28u + 4u * (uint32_t)lap : 0;
}

/* after the stock lap update (before runtime/pu_pur.c puts a kept dword back): a lap just finished, lap0 = +B20 before.
 * The stock wrote its time at +B28 + 4 x lap0 (past the 8 slots too: the dword lm_lap_slot keeps is still the time here) */
void lm_lap_done(uint32_t car, int32_t lap0){
    if (getenv("LM_LAPLOG") && car && (int32_t)MR32(car + 0xB20u) != lap0)
        fprintf(stderr, "[lm] lap: car %u lap %d -> %d, slots %u %u %u, B24 %u, tick %u, race %d frozen %d\n", MR32(car + 0x520u), lap0,
                (int)MR32(car + 0xB20u), MR32(car + 0xB28u), MR32(car + 0xB2Cu), MR32(car + 0xB30u), MR32(car + 0xB24u), MR32(SIMTICK), g_race, g_frozen);
    if (g_race != 1 || !car || g_frozen || lap0 < 0 || lap0 >= 100 || (int32_t)MR32(car + 0xB20u) <= lap0) return;
    const uint32_t t = MR32(car + 0xB28u + 4u * (uint32_t)lap0), id = MR32(car + 0x520u) & 31u;
    if (t && (!g_best[id] || t < g_best[id])) g_best[id] = t;
}

/* from the lap update 00416310(car), before the stock body: the clock */
void lm_lap(uint32_t car){
    if (g_race != 1 || g_frozen) return;
    const uint32_t tick = MR32(SIMTICK);
    {   /* LM_LAPSKIP=n (test): every car starts n laps on (+530 the line count, +B20 the laps), to reach the lap slots
         * past 8 in a short race */
        static uint32_t done; static int n = -1;
        if (n < 0) n = getenv("LM_LAPSKIP") ? atoi(getenv("LM_LAPSKIP")) : 0;
        if (tick < GREEN_TICK) done = 0;
        const uint32_t bit = 1u << (MR32(car + 0x520u) & 31u);
        if (n > 0 && car && tick >= GREEN_TICK && !(done & bit)){
            done |= bit;
            MR32(car + 0x530u) += (uint32_t)n; MR32(car + 0xB20u) += (uint32_t)n;
            fprintf(stderr, "[lm] LM_LAPSKIP: car %u starts on lap %d\n", MR32(car + 0x520u), (int)MR32(car + 0xB20u));
        }
    }
    if (tick >= GREEN_TICK + limit_ticks()) freeze(tick);
}

/* ---- HUD: a tray like the game's panels, bottom centre: TIME LEFT m:ss and the clock of the day ---- */
static uint32_t fbits(float f){ uint32_t u; memcpy(&u, &f, 4); return u; }

static void quad(float x, float y, float w, float h, uint32_t c0, uint32_t c1, uint32_t c2, uint32_t c3){
    static float v[16]; static uint32_t col[4];
    const float p[16] = { x, y, 0, 1, x + w, y, 0, 1, x + w, y + h, 0, 1, x, y + h, 0, 1 };
    memcpy(v, p, sizeof v);
    col[0] = c0; col[1] = c1; col[2] = c2; col[3] = c3;
    const uint32_t a[2] = { (uint32_t)(uintptr_t)v, (uint32_t)(uintptr_t)col };
    pur_call(TRAY_QUAD, 0, a, 2);
}

static void text(const char *s, uint32_t argb, float x, float y, int font){
    const uint32_t a[9] = { (uint32_t)(uintptr_t)s, argb, fbits(x), fbits(y), 0, fbits(1.0f), (uint32_t)font,
                            fbits(1.0f), fbits(1.0f) };
    pur_call(QUEUE_TEXT, 0, a, 9);
}

/* its width in HUD units; a queue's font is a visual's: +4 the drawer, that one's +4 the font (as pur_pursuit_fx.cpp TextWidth) */
static float text_width(const char *s, int font){
    const uint32_t drawer = font ? MR32((uint32_t)font + 4u) : 0, f = drawer ? MR32(drawer + 4u) : 0;
    static float box[4];
    box[2] = 0.0f;
    if (f && *s){
        const uint32_t a[6] = { f, (uint32_t)(uintptr_t)s, (uint32_t)(uintptr_t)&box[0], (uint32_t)(uintptr_t)&box[1],
                                (uint32_t)(uintptr_t)&box[2], (uint32_t)(uintptr_t)&box[3] };
        pur_call(TEXT_BOX, 0, a, 6);
    }
    return box[2] > 0.0f && box[2] < 640.0f ? box[2] : 7.0f * (float)strlen(s);
}

/* ... and the next race is a new one whatever its tick (one left before its clock started: 0 is not below 0, the next race kept its hour) */
void lm_left(void){ g_out = 1; g_dark = 0.0f; g_last_tick = 0xFFFFFFFFu; }
/* the race's first picture, before its first draw (the sky: pu_nlook.c 0045D470): the light was set by the HUD, the picture's last, and a
 * night began with one picture of the day */
void lm_first(void){
#ifdef __wasm__
    void pu_night_frame(void);
    if (!g_out) return;
    if (getenv("NIGHTLOG")) fprintf(stderr, "[lm] the race's first picture, tick %u, screens %u\n", MR32(SIMTICK), MR32(0x0065B928u));
    lm_race_on();
    g_out = 0;
    light_update();
    pu_night_frame();
#endif
}
void lm_hud(void){
#ifdef __wasm__
    g_out = 0;
    light_update();
    if (g_race != 1) return;
    const uint32_t ww = MR32(WRONG_WAY), tv = ww ? MR32(ww + 0x10u) : 0, font = tv ? MR32(tv + 0x14u) : 0;
    /* not in the replay (the race loop's mode 005E99F4, copied from 00657424 by 00413CF0: 2 = a replay; pu_ext.c LOOP_MODE).
     * The HUD objects' +8 bit 1 was the first test: it is not set in every HUD layout (no tray at 1280 x 960, 2026-12-15) */
    if (MR32(0x005E99F4u) == 2u || !font) return;
    /* nor under the replay's bar, which online comes with the mouse after the own race (HReplay +0C: 0 = not on the screen) */
    if (MR32(0x0060CA58u) && MR32(MR32(0x0060CA58u) + 0x0Cu)) return;
    int lfont = (int)font, vfont = (int)font;
    uint32_t lcol = 0xFFB4B4B4u, vcol = 0xFFFAB400u;
    const uint32_t ht = MR32(HUD_TIME);
    if (ht && MR32(ht) == HUD_TIME_VT){
        const uint32_t lab = MR32(ht + 0xC4u), val = MR32(ht + 0xC8u);
        if (lab && MR32(lab + 0x14u) && (MR32(lab + 0x24u) & 0xFFFFFFu)){ lfont = (int)MR32(lab + 0x14u); lcol = MR32(lab + 0x24u) | 0xFF000000u; }
        if (val && MR32(val + 0x14u)){ vfont = (int)MR32(val + 0x14u); vcol = MR32(val + 0x24u) | 0xFF000000u; }
    }
    const uint32_t hi = pur_call(SCHEME_COL, 0, NULL, 0) | 0xFF000000u;
    static char l1[32], l2[32], r1[16], r2[16];
    const double total = g_minutes * 60.0, t = lm_race_seconds();
    double left = total - t; if (left < 0) left = 0;
    const int ls = (int)(left + 0.999);
    snprintf(l1, sizeof l1, g_frozen ? "TIME UP" : "TIME LEFT");
    snprintf(l2, sizeof l2, "%d:%02d", ls / 60, ls % 60);
    const double h = lm_time_of_day();
    const int hh = (int)h, mm = (int)((h - hh) * 60.0);
    snprintf(r1, sizeof r1, "CLOCK");
    snprintf(r2, sizeof r2, "%02d:%02d", hh, mm);
    /* bottom centre, between the map and the gauges (the top centre is the mirror's) */
    const float W = (float)(int32_t)MR32(HUD_W), H = (float)(int32_t)MR32(HUD_H), w = 150.0f, bh = 35.0f, pad = 6.0f;
    const float x = (W - w) * 0.5f, y = H - bh - 1.0f;
    static int logged;
    if (!logged){ logged = 1; fprintf(stderr, "[lm] hud: block at %.0f,%.0f in %.0f x %.0f, fonts %08x %08x\n", (double)x, (double)y,
                                      (double)W, (double)H, (unsigned)lfont, (unsigned)vfont); }
    const uint32_t blink = ((MR32(SIMTICK) / 16) & 1) && left < 60.0 && !g_frozen;
    quad(x, y, w, bh, 0x3F000000u, 0x3F000000u, 0xFF000000u, 0xFF000000u);
    /* one font for both rows is higher than the panels' label font: the rows lay on each other (HPNET1, as the pursuit's block) */
    const float y1 = y + (lfont == vfont ? 1.0f : 3.0f), y2 = y + (lfont == vfont ? 14.0f : 13.0f);
    text(l1, lcol, x + pad, y1, lfont);
    text(l2, blink ? hi : vcol, x + pad, y2, vfont);
    text(r1, lcol, x + w - pad - text_width(r1, lfont), y1, lfont);
    text(r2, vcol, x + w - pad - text_width(r2, vfont), y2, vfont);
#endif
}
