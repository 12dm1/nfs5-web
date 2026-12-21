/* FW1: NFS4's fireworks over Route Adonf at night, in the "24 hours" mode (user 2026-12-15: "on the France track at night there are
 * fireworks in the sky at a certain place - can we have them at night too?"). docs/tasks/LM1-le-mans-endurance.md.
 *
 * What NFS4 High Stakes does (nfshs.exe): the night ini of a track (France trn.ini, [special] fireworks=2, fireworksAngle=0.35)
 * sets a spawn period in ticks and an angle in turns. Fireworks run only on the night variant. Every simulation tick (64 Hz, the
 * task list at 00853B90 -> 00511620 -> 004CD930) each of 3 shell slots that is free spawns a shell when tick % period == 0:
 *   angle a = fireworksAngle + U x 0.125 turns, distance d = 1500 + U x 750 m, world position (sin(2 pi a) d,
 *   cloudHeight x 0.8 + cloudYOffset - U x 50, cos(2 pi a) d) - around the world's origin, so the bursts stand at one place
 *   beside the track (France: 0.6..1.8 km off its start end, +x -z, 670..720 m up); radius 125 + U x 50 m; two colours of
 *   red, white, blue, yellow, orange, cyan, purple; life 96 + U(0..63) ticks; N = 8..12 rings; one shell in 8 strobes;
 *   a "boom" sample when the player is within 900 m (1200 m another) of it (not here: no such sample in PU).
 * A shell falls 0.153 m a tick. Its draw (004CBCF0, in the sky pass): t = 1 - life / life0, the burst radius r = t x max; N x N
 * sparks along (cos lon cos lat, sin lon cos lat, 0.75 sin lat) (lat, lon over whole turns); each a thin triangle from the point
 * at r (1 - t) to the point at r plus the fall, and that point one pixel over: the colour turns from the second colour to the
 * first, the body fades by (1 - t), everything by (1 - t) x 5 in the last fifth; a strobing shell skips every 4th tick.
 * On holidays (Dec 31, Jul 4, Jul 1, Jul 14 ...) NFS4 sets the period to 15 on every night track (not here).
 *
 * Here: the same simulation on the race's tick (SIMTICK 64 Hz, stops in the pause, replays re-run it), started on the tracks
 * of the table below whenever the endurance race's night (lm_night) is above 0, every colour x lm_night (the fade in at dusk,
 * out at dawn). The converter keeps NFS4's world coordinates (metres, same axes: _mod/tools/track/nfs4_geometry.py), so the
 * positions are NFS4's. Drawn from the sky pass (pu_hooks.c 45D6FB, after the sun; ebx = the sky, +0x38 its copy of the eye:
 * the pass moved the view's to the origin) by r_web.c r_fx_streaks: additive, no fog, at the far depth, so the world drawn
 * after the sky covers them; the night does not dim additive draws.
 *
 *   FW=0             off
 *   FW_TEST=1        tests: on every race on a fireworks track, by day too (full strength)
 *   FW_WIDTH=<px>    a spark's width at 480 lines (default 1, NFS4's; scaled with the height)
 *   FWLOG=1          the eye and the shells, every 5 s */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "cpu.h"

#define SIMTICK     0x00606AC4u
#define TRACK_NAME  0x00657444u

float lm_night(void);
void r_fx_streaks(const float *seg, const uint32_t *col, int n, const float *cam, float width);

/* NFS4 night ini: [special] fireworks (the spawn period, ticks), fireworksAngle (turns); [clouds] cloudHeight, cloudYOffset */
typedef struct { const char *dir; int period; float angle, cloud_h, cloud_y; } FwTrack;
static const FwTrack k_tracks[] = {
    { "france", 2, 0.35f, 1000.0f, -80.0f },        /* NFS4 France (Route Adonf) trn.ini */
};
/* NFS4's shell colours (ARGB) */
static const uint32_t k_col[10] = { 0xFFFF0000u, 0xFFFFFFFFu, 0xFF0000FFu, 0xFFF9E931u, 0xFFFF9C24u, 0xFF24DEFFu, 0xFF8409FFu,
                                    0xFFFF0000u, 0xFFFFFFFFu, 0xFF0000FFu };

typedef struct { int life, life0, n, strobe; float p[3], rmax, drop; uint32_t c1, c2; } Shell;
static Shell g_sh[3];
static const FwTrack *g_trk;
static int g_cfg = -1, g_test, g_log;
static float g_width = 1.0f;
static uint32_t g_tick = 0xFFFFFFFFu, g_rng = 0x2545F491u;
static long g_logged;

static uint32_t rnd(void){ g_rng = g_rng * 1103515245u + 12345u; return g_rng >> 8; }
static float rnd01(void){ return (float)(rnd() & 0xFFFFu) / 65536.0f; }

static void config(void){
    if (g_cfg >= 0) return;
    const char *e = getenv("FW");
    g_cfg = !(e && *e == '0');
    g_test = (e = getenv("FW_TEST")) && *e == '1';
    g_log = (e = getenv("FWLOG")) && *e == '1';
    if ((e = getenv("FW_WIDTH")) && *e && atof(e) > 0) g_width = (float)atof(e);
}

static const FwTrack *track_of_race(void){
    char name[32]; memcpy(name, g_mem + TRACK_NAME, 31); name[31] = 0;
    for (size_t i = 0; i < sizeof k_tracks / sizeof k_tracks[0]; i++) if (!strcasecmp(name, k_tracks[i].dir)) return &k_tracks[i];
    return NULL;
}

/* one simulation tick (004CD930): spawn into a free slot on the period, age and fall */
static void step(uint32_t tick, int spawn){
    for (int s = 0; s < 3; s++){
        Shell *h = &g_sh[s];
        if (!h->life && spawn && tick % (uint32_t)g_trk->period == 0){
            const float a = g_trk->angle + rnd01() * 0.125f, d = rnd01() * 3000.0f * 0.25f + 1500.0f;
            h->p[0] = sinf(6.2831853f * a) * d;
            h->p[1] = g_trk->cloud_h * 0.8f + g_trk->cloud_y - rnd01() * 50.0f;
            h->p[2] = cosf(6.2831853f * a) * d;
            h->rmax = rnd01() * 50.0f + 125.0f;
            h->c1 = k_col[rnd() % 10]; h->c2 = k_col[rnd() % 10];
            h->life = h->life0 = (int)(rnd() & 0x3F) + 0x60;
            h->drop = 0.0f;
            h->n = 12 - (int)(rnd() % 5);
            h->strobe = (rnd() & 7) == 0;
        }
        if (h->life){ h->life--; h->drop -= 0.153125f; }
    }
}

/* c1 x k + c2 x (1 - k), then x m (each channel; alpha 255) */
static uint32_t mix(uint32_t c1, uint32_t c2, float k, float m){
    uint32_t o = 0xFF000000u;
    for (int sh = 0; sh < 24; sh += 8){
        float v = ((float)(c1 >> sh & 255) * k + (float)(c2 >> sh & 255) * (1.0f - k)) * m;
        v = v < 0.0f ? 0.0f : v > 255.0f ? 255.0f : v;
        o |= (uint32_t)(v + 0.5f) << sh;
    }
    return o;
}

#define SEG_MAX (3 * 12 * 12)
void pu_fireworks_sky(uint32_t sky){
    config();
    if (!g_cfg || !sky) return;
    const uint32_t now = MR32(SIMTICK);
    if (now < g_tick || g_tick == 0xFFFFFFFFu){                /* a new race, or the replay re-runs this one */
        memset(g_sh, 0, sizeof g_sh);
        g_trk = track_of_race();
        g_tick = now; g_rng = 0x2545F491u ^ now;
        if (g_trk && g_log) fprintf(stderr, "[fw] FW1 fireworks track '%s': period %d, angle %.2f turns, height %.0f m\n",
                                    g_trk->dir, g_trk->period, g_trk->angle, g_trk->cloud_h * 0.8f + g_trk->cloud_y);
    }
    if (!g_trk) return;
    const float night = g_test ? 1.0f : lm_night();
    /* catch up the ticks since the last sky pass (a long gap: a load, a jump; NFS4's shells live 160 ticks at most) */
    uint32_t from = g_tick + 1u;
    if (now - g_tick > 256u) from = now - 256u;
    for (uint32_t t = from; t <= now && now != g_tick; t++) step(t, night > 0.0f);
    g_tick = now;
    if (night <= 0.0f) return;

    static float seg[SEG_MAX * 6];
    static uint32_t col[SEG_MAX * 2];
    int n = 0;
    for (int s = 0; s < 3; s++){
        const Shell *h = &g_sh[s];
        if (!h->life || (h->strobe && (now & 3u) == 0)) continue;
        const float t = 1.0f - (float)h->life / (float)h->life0, fade = 1.0f - t, r = t * h->rmax, rin = r * fade;
        float tail = 1.0f;
        if (t > 0.8f) tail = (1.0f - t) * 5.0f;
        const uint32_t body = mix(h->c1, h->c2, t * fade, fade * tail * night), tip = mix(h->c1, h->c2, t, tail * night);
        const int rings = h->n < 1 ? 1 : h->n > 12 ? 12 : h->n;
        const float step_ = 1.0f / (float)rings;
        for (int i = 0; i < rings; i++){
            const float lat = 6.2831853f * step_ * (float)i, cl = cosf(lat), sl = sinf(lat);
            for (int j = 0; j < rings && n < SEG_MAX; j++){
                const float lon = 6.2831853f * step_ * (float)j;
                const float dir[3] = { cosf(lon) * cl, sinf(lon) * cl, 0.75f * sl };
                float *o = seg + 6 * n;
                for (int k = 0; k < 3; k++){ o[k] = h->p[k] + rin * dir[k]; o[3 + k] = h->p[k] + r * dir[k]; }
                o[4] += h->drop;
                col[2 * n] = body; col[2 * n + 1] = tip;
                n++;
            }
        }
    }
    float cam[3]; memcpy(cam, g_mem + sky + 0x38, 12);
    if (g_log && now - (uint32_t)g_logged >= 320u){
        g_logged = (long)now;
        fprintf(stderr, "[fw] tick %u night %.2f eye %.0f %.0f %.0f, %d sparks", now, night, cam[0], cam[1], cam[2], n);
        const uint32_t engine = MR32(0x00628130u), view = engine ? MR32(engine + 0x10) : 0;
        float F[3] = { 0, 0, 0 }; if (view) memcpy(F, g_mem + view + 0x100, 12);
        for (int s = 0; s < 3; s++) if (g_sh[s].life){
            const float d[3] = { g_sh[s].p[0] - cam[0], g_sh[s].p[1] - cam[1], g_sh[s].p[2] - cam[2] };
            const float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            fprintf(stderr, "; shell %d at %.0f %.0f %.0f (%.0f m, ahead %.2f) life %d/%d", s, g_sh[s].p[0], g_sh[s].p[1], g_sh[s].p[2],
                    l, l > 0 ? (F[0] * d[0] + F[1] * d[1] + F[2] * d[2]) / l : 0.0f, g_sh[s].life, g_sh[s].life0);
        }
        fprintf(stderr, "\n");
    }
    if (n) r_fx_streaks(seg, col, n, cam, g_width);
}
