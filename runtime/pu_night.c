/* NIGHT1: NFS4's own night light on the converted tracks in the "24 hours" mode (docs/tasks/LM1-le-mans-endurance.md).
 *
 * A converted track's baked light is its CRP's `df` part: one D3DCOLOR per triangle corner. The game never copies it:
 * every frame each primitive's colour layer reads it from the loaded archive (LayerIndexedColour::Apply 004499E0, the
 * headlight layer 00453110 on night tracks) into the transformed vertices it hands to the renderer. So the archive's
 * df bytes in guest memory are the track's light, live (NIGHTCOL_TEST turns the whole track red mid-race). The vertex
 * positions (`vt`) are read live the same way (a test lifted every vt part 2 m mid-race); the primitives' material words
 * are not (the material is resolved at load: rewriting every pr part's material word mid-race changed nothing).
 *
 * tools/night_colours.py writes GameData/Track/<track>.ncl: for every df part of the installed CRP, in its table order,
 * its count, a CRC of the day colours and the night colours of NFS4's trn.frd (the same corners; with --windows also NFS4's
 * lit windows, dark glass by day). When the game reads the track's CRP (0059F8F0, runtime/pu_wing.c), the df parts are
 * found in the file's bytes (the archive stays where it was read; 0059FB90 only fixes its offsets later), the day colours
 * kept and the sidecar checked against them. Every frame of a race (from the HUD flush, runtime/pu_pur.c) the df bytes
 * become day + (night - day) x lm_night() (0 outside an endurance race), written again only when that changes by 1/256;
 * the renderer's daylight multiplier for the track's draws (world draws that are no car page, r_web.c r_night_track)
 * moves with the blend to NIGHTCOL_LIGHT, since the night colours carry the darkness themselves.
 *
 * NIGHT2, the cars: the sidecar's slice table (night_colours.py slice_table: per road slice its point and the mean day and
 * night df of the track around it) gives a car at full night the night df under it over the track's sunlit day df (per
 * channel, the 80th percentile of the slices' day means): moonlit far from the lamps, brighter and warmer in their pools, as
 * the road there. pu_night_cars hands the renderer every car's drawn place, axes and that light once a frame; r_web.c takes
 * a draw whose corners all lie in one car's box (back in the world through the camera) as that car's (paint, glass, rims,
 * wheels, the cabin, every LOD: the far tiers are lit by another layer than the near ones, 00446530) and blends its light to
 * the car's by the track's k. Positions and the race's clock only: the same on every screen online, nothing to sync.
 *
 * NIGHT3, the lit windows: NFS4 draws them as orange planes half a metre inside the houses, seen through holes that only
 * the night wall textures have. The sidecar's WMAP chunk holds per wall texture a window map (night_colours.py window_maps:
 * the lit window's colour, alpha on the texels that are holes at night); the renderer (r_web.c night windows) lays it over
 * the wall's draws by the track's k (renderer.ts shade_: emissive, before the fog). The CRP, the FSH and the day as they are.
 *
 * NIGHT4, a day for a night track (tools/day_colours.py, Monte Carlo): a sidecar whose flags bit 0 is set holds a made DAY
 * and the CRP's own colours are the night; the blend runs from the sidecar to the CRP. Outside a "24 hours" race such a
 * track stays as the CRP has it (no blend, no cars' light, no maps). In a "24 hours" race its sky (Sky\<track>.bin / .fsh /
 * .txt: the dome's geometry, fog and keys, its textures, their layers) is read from Sky\<track>_day.<ext> where there is one
 * (tools/day_sky.py: the day sky with the track's own horizon ring and a day backdrop), else from a day track's
 * (pu_file_redirect, NIGHT4_SKY, default Atlantic: a clear blue sky, light blue haze): the hour darkens it as on every other
 * track. The dome's textures alone do not fit the night sky's .bin ("basic" against "MULTINORMAL": the Alps panorama in tiles
 * over the dome). The sidecar's DMAP chunk (tools/day_textures.py) holds day versions of the night-painted textures (lit
 * windows, shop lights, neon): the renderer takes them for the texture by 1 - k (r_web.c night maps, mode 1); its WMAP the
 * stock night backdrop, laid over the day one by k as NIGHT3's windows (emissive: the town's lights at full strength). The
 * game's night flag stays 0 in such a race (sub_00449b70 below).
 *
 *   NIGHTCOL=0             off (the windows too)
 *   NIGHTCOL_K=<0..1>      tests: this blend in every race on a track with a sidecar (endurance or not)
 *   NIGHTCOL_LIGHT=r,g,b   the track draws' light at full night (default 1,1,1: NFS4's night as authored)
 *   NIGHTCOL_TEST=<s>      tests: from <s> seconds of race the df colours turn red (green, blue x 0.25): the live-read proof
 *   NIGHTCOL_LOG=1         every file the game reads whole
 *   NIGHTCAR=0             the cars keep the hour's light (NIGHT1 as it was)
 *   NIGHTCAR_LOG=1         every 2 s of race: the cars' lights (their slices, distances to them, range)
 *   NIGHTCAR_TEST=1        tests: every car light red (which draws take it)
 *   NIGHTWIN=0             no lit windows (A/B)
 *   NIGHTWIN_GAIN=<x>      the windows' brightness (default 1: NFS4's colour)
 *   NIGHT4_SKY=<name>      the day sky of a night track without Sky\<track>_day.* (Sky\<name>.bin / .fsh / .txt; default
 *                          Atlantic; 0 = its own night sky)
 *   NIGHT4_TEX=0           no day textures (A/B)
 *   NIGHT4_FLAG=1          the game's night flag as the CRP sets it (night gauges, night.psh)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <math.h>
#include "cpu.h"
#include "pu_cars.h"
#include "pu_nlook.h"

int fileio_resolve_game(const char *win, char *out, size_t outsz);
float lm_night(void);
double lm_race_seconds(void);
double lm_time_of_day(void);
int lm_light_pending(void);
void r_night_track(float k, const float *rgb) __attribute__((weak));   /* runtime/web/r_web.c */
void r_night_windows(int n, const uint8_t *maps, float gain) __attribute__((weak));
void r_night_daymaps(int n, const uint8_t *maps) __attribute__((weak));

typedef struct { uint32_t addr, n, first; int ok, what; } DfPart;      /* what: TOD2, 0 the road, 1 the ground and buildings by it, 2 things */
static DfPart *g_part;
static int g_np;
static uint32_t *g_day, *g_ngt, g_total;
static uint32_t *g_ngt0;                 /* TOD2: the sidecar's night, g_ngt with the night tool's values; NULL until one is set */
static uint8_t *g_kind;                  /* TOD2: the sidecar's KIND chunk: a corner in a tunnel (1 + 254 x near its lamps), 0 outside; or NULL */
static unsigned g_look_seen; static int g_look_wait;
static uint32_t g_buf, g_magic;
static char g_crp[64];
static int g_q = -1;                     /* the blend written last, 0..256 */
static int g_inv;                        /* NIGHT4: the sidecar is the day, the CRP the night */
static int g_idle;                       /* NIGHT4: no "24 hours" race: the CRP's own colours, nothing else */
static int g_rain;                       /* NIGHT4: a rainy day (the sidecar's flags bit 1, tools/day_textures.py) */
static float g_rain_night = 0.35f;       /* NIGHT4_RAIN_NIGHT: how much of the night's colours a rainy day keeps */
static int g_cfg = -1, g_test_on;
static int g_left;                       /* a video mode was set (thrash_hle.c) and no race frame came since: the cars in the
                                          * game's list are the last race's, their memory is somebody else's by now */
static float g_force = -1.0f, g_light[3] = { 1.0f, 1.0f, 1.0f }, g_test_at = -1.0f;

static void config(void){
    if (g_cfg >= 0) return;
    const char *e = getenv("NIGHTCOL");
    g_cfg = !(e && *e == '0');
    if ((e = getenv("NIGHTCOL_K")) && *e) g_force = (float)atof(e);
    if ((e = getenv("NIGHTCOL_LIGHT")) && *e) sscanf(e, "%f,%f,%f", &g_light[0], &g_light[1], &g_light[2]);
    if ((e = getenv("NIGHTCOL_TEST")) && *e) g_test_at = (float)atof(e);
    if ((e = getenv("NIGHT4_RAIN_NIGHT")) && *e) g_rain_night = (float)atof(e);
}

static uint32_t crc32_of(const uint8_t *p, size_t n){
    static uint32_t t[256];
    if (!t[1]) for (uint32_t i = 0; i < 256; i++){ uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; t[i] = c; }
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = t[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static uint32_t rd32(const uint8_t *p){ uint32_t v; memcpy(&v, p, 4); return v; }

static void cars_drop(void);
static void cars_parse(const char *crp, const uint8_t *b, long len);
static void windows_parse(const char *crp, const uint8_t *b, long len);
static void drop(void){
    cars_drop();
    if (r_night_windows) r_night_windows(0, NULL, 0.0f);
    free(g_part); free(g_day); free(g_ngt); free(g_ngt0); free(g_kind);
    g_ngt0 = NULL; g_kind = NULL; g_look_seen = 0;
    g_part = NULL; g_day = g_ngt = NULL; g_np = 0; g_total = 0; g_buf = 0; g_q = -1; g_crp[0] = 0; g_test_on = 0; g_inv = g_idle = g_rain = 0;
}

static int ends_with(const char *s, const char *tail){
    const size_t n = strlen(s), m = strlen(tail);
    return n >= m && !strcasecmp(s + n - m, tail);
}

/* the sidecar beside the CRP: <dir>/<name>.ncl */
static uint8_t *read_sidecar(const char *crp_path, long *len){
    char win[300], host[1024];
    snprintf(win, sizeof win, "%s", crp_path);
    size_t n = strlen(win);
    if (n < 4) return NULL;
    snprintf(win + n - 4, sizeof win - (n - 4), ".ncl");
    if (!fileio_resolve_game(win, host, sizeof host)) return NULL;
    FILE *f = fopen(host, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END); *len = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = *len > 16 && *len < (64 << 20) ? malloc((size_t)*len) : NULL;
    if (b && fread(b, 1, (size_t)*len, f) != (size_t)*len){ free(b); b = NULL; }
    fclose(f);
    return b;
}

/* from runtime/pu_wing.c sub_0059f8f0: a file the game has just read whole (self = the file object: +4 the buffer). A track
 * CRP (GameData\Track\<name>.crp) replaces what was kept; nothing else is looked at. */
void pu_night_file(const char *path, uint32_t self, int ok){
    config();
    { static int lg = -1; if (lg < 0){ const char *e = getenv("NIGHTCOL_LOG"); lg = e && *e && *e != '0'; }
      if (lg) fprintf(stderr, "[night] file '%s' ok %d\n", path, ok); }
    if (!g_cfg || !ok || !ends_with(path, ".crp")) return;
    const char *base = path + strlen(path);
    while (base > path && base[-1] != '\\' && base[-1] != '/') base--;
    if (base - path < 6 || strncasecmp(base - 6, "Track", 5)) return;     /* GameData\Track\x.crp, not Sky, cars, objects */
    drop();
    { char name[64]; snprintf(name, sizeof name, "%s", base); name[strlen(name) - 4] = 0; pu_look_load(name); }
    /* the buffer; its size is not in this file object (+0Ch is 0 for the track's read, 004876E0): the file's own size,
     * which is the archive's when the file is stored unpacked ("karT"), as the converter writes it */
    const uint32_t buf = MR32(self + 4u);
    char host[1024]; struct stat st;
    if (!buf || !fileio_resolve_game(path, host, sizeof host) || stat(host, &st) || st.st_size < 16 || st.st_size > 0x8000000 ||
        memcmp(g_mem + buf, "karT", 4)) return;
    /* a RefPack file (the stock tracks: Monte Carlo) is unpacked by the read: +0Ch holds the archive's size then */
    const uint32_t size = MR32(self + 0xCu) > 16u ? MR32(self + 0xCu) : (uint32_t)st.st_size;
    const uint8_t *b = g_mem + buf;
    const uint32_t hinfo = rd32(b + 4), na = hinfo >> 5, at = rd32(b + 12) * 16u;
    if (na == 0 || na > 65536 || at + na * 16u > size) return;
    long slen = 0;
    uint8_t *s = read_sidecar(path, &slen);
    if (!s){ fprintf(stderr, "[night] %s: no night colours\n", base); return; }
    snprintf(g_crp, sizeof g_crp, "%s", base);
    /* the df parts in the archive's table order (tools/night_colours.py df_parts) */
    int cap = 256;
    g_part = calloc((size_t)cap, sizeof *g_part);
    for (uint32_t i = 0; i < na; i++){
        const uint32_t e = at + i * 16u, np = rd32(b + e + 8);
        const int64_t t = (int64_t)e + (int64_t)(int32_t)rd32(b + e + 12) * 16;
        if (np > 4096 || t < 0 || t + (int64_t)np * 16 > size) continue;
        int what = 1;
        for (uint32_t j = 0; j < np; j++){             /* the article's Name part */
            const uint8_t *r = b + t + j * 16u;
            if (memcmp(r, "emaN", 4)) continue;
            const int64_t d = (r[4] & 2) ? t + j * 16 + (int32_t)rd32(r + 12) : (int64_t)rd32(r + 12);
            if (d >= 0 && d + 16 <= size){
                const char *nm = (const char *)b + d;
                what = !strncmp(nm, "RD", 2) && nm[2] >= '0' && nm[2] <= '9' ? 0 : !strncmp(nm, "CNK", 3) || !strncasecmp(nm, "TERRAIN", 7) || !strncasecmp(nm, "WOBJ", 4) ? 1 : 2;
            }
            break;
        }
        for (uint32_t j = 0; j < np; j++){
            const uint8_t *r = b + t + j * 16u;
            if (r[3] != 'd' || r[2] != 'f') continue;
            const uint32_t len = (uint32_t)r[5] | (uint32_t)r[6] << 8 | (uint32_t)r[7] << 16;
            const int64_t d = (r[4] & 2) ? t + j * 16 + (int32_t)rd32(r + 12) : (int64_t)rd32(r + 12);
            if (d < 0 || d + len > size) continue;
            if (g_np == cap){ cap *= 2; g_part = realloc(g_part, (size_t)cap * sizeof *g_part); }
            g_part[g_np].addr = buf + (uint32_t)d; g_part[g_np].n = len / 4u; g_part[g_np].first = g_total; g_part[g_np].what = what;
            g_total += len / 4u; g_np++;
        }
    }
    const uint32_t sparts = rd32(s + 4), scols = rd32(s + 8), sflags = rd32(s + 12);
    const long body = 16 + (long)sparts * 8 + (long)scols * 4;
    if (memcmp(s, "NCL1", 4) || (int)sparts != g_np || scols != g_total || slen < body){
        fprintf(stderr, "[night] %s: night colours do not fit this CRP (%u parts / %u colours, the CRP %d / %u): off\n", base,
                sparts, scols, g_np, g_total);
        free(s); drop(); return;
    }
    g_day = malloc((size_t)g_total * 4); g_ngt = malloc((size_t)g_total * 4);
    int bad = 0, changed = 0;
    for (int i = 0; i < g_np; i++){
        DfPart *p = &g_part[i];
        const uint8_t *row = s + 16 + i * 8;
        memcpy(g_day + p->first, g_mem + p->addr, p->n * 4);
        p->ok = rd32(row) == p->n && rd32(row + 4) == crc32_of(g_mem + p->addr, p->n * 4);
        if (p->ok) memcpy(g_ngt + p->first, s + 16 + sparts * 8 + p->first * 4, p->n * 4);
        else { memcpy(g_ngt + p->first, g_day + p->first, p->n * 4); bad++; }
        if (p->ok && memcmp(g_ngt + p->first, g_day + p->first, p->n * 4)) changed++;
    }
    if (sflags & 1u){       /* NIGHT4: the sidecar is the day */
        uint32_t *t = g_day; g_day = g_ngt; g_ngt = t;
        g_inv = 1;
        const char *e = getenv("NIGHT4_RAIN");
        g_rain = (sflags & 2u) && !(e && *e == '0');
        fprintf(stderr, "[night] %s: NIGHT4 a night track: the sidecar is its %s day (%u bytes read, file %u)\n", base,
                g_rain ? "rainy" : (sflags & 2u) ? "rainy (NIGHT4_RAIN=0: clear)" : "clear", size, (uint32_t)st.st_size);
    }
    for (long at = body; at + 8 <= slen; ){            /* TOD2: 'KIND', u32 n, n bytes, to a whole word */
        const uint32_t n = rd32(s + at + 4);
        if (!memcmp(s + at, "SLIC", 4) && n <= 100000){ at += 8 + (long)n * 20; continue; }
        if (!memcmp(s + at, "KIND", 4) && n == g_total && at + 8 + (long)n <= slen){ g_kind = malloc(n); if (g_kind) memcpy(g_kind, s + at + 8, n); }
        break;
    }
    cars_parse(base, s + body, slen - body);
    if (!g_inv || g_force >= 0.0f || lm_light_pending()) windows_parse(base, s + body, slen - body);
    else fprintf(stderr, "[night] %s: not a 24 hours race: no day textures\n", base);
    free(s);
    g_buf = buf; g_magic = MR32(buf);
    fprintf(stderr, "[night] %s: %d df parts, %u colours at %08x (%u bytes), night colours for %d, %d not matching the day ones\n",
            base, g_np, g_total, buf, size, changed, bad);
    if (bad * 4 > g_np){ fprintf(stderr, "[night] %s: too many parts do not match: off\n", base); drop(); }
}

/* TOD2: the night colours with the night tool's values (runtime/pu_nlook.c), from the sidecar's. The moon's part of a corner is
 * known from its day colour (tools/stock_night.py moonlight; a track without the KIND chunk: NFS4's nights, about .4 .46 .72 of
 * the day), the rest is the lamps'; a corner in a tunnel has the tunnel's values. */
static void night_look(void){
    const float part[3] = { pu_look_night(NL_ROAD), pu_look_night(NL_GROUND), pu_look_night(NL_THINGS) };
    const float hue = pu_look_night(NL_HUE), lamps = pu_look_night(NL_LAMPS), tun = pu_look_night(NL_TUNNEL), cave = pu_look_night(NL_CAVE);
    const int own = part[0] == 1.0f && part[1] == 1.0f && part[2] == 1.0f && hue == 1.0f && lamps == 1.0f && tun == 1.0f && cave == 1.0f;
    if (own && !g_ngt0) return;
    if (!g_ngt0){ g_ngt0 = malloc((size_t)g_total * 4); if (!g_ngt0) return; memcpy(g_ngt0, g_ngt, (size_t)g_total * 4); }
    if (own){ memcpy(g_ngt, g_ngt0, (size_t)g_total * 4); return; }
    static const float FAR[3] = { 0.52f, 0.37f, 0.30f }, NFS4[3] = { 0.72f, 0.46f, 0.40f };       /* b, g, r */
    for (int i = 0; i < g_np; i++){
        const DfPart *p = &g_part[i];
        if (!p->ok) continue;
        const float k = part[p->what];
        const uint8_t *d = (const uint8_t *)(g_day + p->first), *n = (const uint8_t *)(g_ngt0 + p->first);
        const uint8_t *kind = g_kind ? g_kind + p->first : NULL;
        uint8_t *o = (uint8_t *)(g_ngt + p->first);
        for (uint32_t c = 0; c < p->n; c++, d += 4, n += 4, o += 4){
            float v[3];
            if (kind && kind[c]){
                const float t = (float)(kind[c] - 1) / 254.0f, m = tun * t + cave * (1.0f - t);
                for (int j = 0; j < 3; j++) v[j] = (float)n[j] * m;
            } else {
                float grey = 0.114f * (float)d[0] + 0.587f * (float)d[1] + 0.299f * (float)d[2], moon[3], sum = 0.0f;
                if (grey < 1.0f) grey = 1.0f;
                const float soft = g_kind ? sqrtf(130.0f / grey) : 1.0f;
                for (int j = 0; j < 3; j++){
                    moon[j] = g_kind ? soft * (0.4f * (float)d[j] + 0.6f * grey) * FAR[j] : (float)d[j] * NFS4[j];
                    if (moon[j] > (float)n[j]) moon[j] = (float)n[j];
                }
                sum = 0.114f * moon[0] + 0.587f * moon[1] + 0.299f * moon[2];
                for (int j = 0; j < 3; j++){ const float m = (sum + (moon[j] - sum) * hue) * k; v[j] = (m < 0.0f ? 0.0f : m) + ((float)n[j] - moon[j]) * lamps; }
            }
            for (int j = 0; j < 3; j++) o[j] = v[j] < 0.0f ? 0 : v[j] > 255.0f ? 255 : (uint8_t)(v[j] + 0.5f);
        }
    }
}

/* the df bytes = day + (night - day) x q / 256 */
static void write_blend(int q){
    if (MR32(g_buf) != g_magic) return;          /* the archive is gone (a new track is read before the next race) */
    for (int i = 0; i < g_np; i++){
        const DfPart *p = &g_part[i];
        const uint8_t *d = (const uint8_t *)(g_day + p->first), *n = (const uint8_t *)(g_ngt + p->first);
        uint8_t *o = g_mem + p->addr;
        if (q == 0){ memcpy(o, d, p->n * 4); continue; }
        if (q == 256){ memcpy(o, n, p->n * 4); continue; }
        for (uint32_t k = 0; k < p->n * 4; k++) o[k] = (uint8_t)(d[k] + (((int)n[k] - (int)d[k]) * q >> 8));
    }
}

/* the live-read proof (NIGHTCOL_TEST): the day colours with green and blue x 0.25 */
static void write_red(void){
    if (MR32(g_buf) != g_magic) return;
    for (int i = 0; i < g_np; i++){
        const DfPart *p = &g_part[i];
        const uint8_t *d = (const uint8_t *)(g_day + p->first);
        uint8_t *o = g_mem + p->addr;
        for (uint32_t k = 0; k < p->n; k++){ o[k * 4] = d[k * 4] / 4; o[k * 4 + 1] = d[k * 4 + 1] / 4; o[k * 4 + 2] = d[k * 4 + 2]; o[k * 4 + 3] = d[k * 4 + 3]; }
    }
}

/* the game sets a video mode: into the menus or out of them into the next race's loading screen, which was drawn with the last
 * race's night and cars (a race left at night, then another one: the game stood still at its loading screen) */
void lm_left(void);                                   /* runtime/pu_lemans.c */
void pu_night_left(int menu){
    g_left = 1;
    lm_left();
    /* the game's night flag (00628A28, below) stays 1 until the next race's track is set up: the menus' car was drawn as in a night
     * (0043AE50, 0043D800, 00439C60) after Monte Carlo */
    { static int lg = -1; if (lg < 0) lg = getenv("NIGHTLOG") != NULL;
      if (lg) fprintf(stderr, "[night] a video mode is set (%s), the game's night flag was %d\n", menu ? "menus" : "race", MR16(0x00628A28u)); }
    if (menu) MR16(0x00628A28u) = 0;
    if (r_night_track) r_night_track(0.0f, NULL);
}

/* every frame of a race (the HUD flush, runtime/pu_pur.c) */
void pu_night_frame(void){
    config();
    g_left = 0;
    pu_look_frame();
    if (g_np && g_test_at < 0.0f && pu_look_changed() != g_look_seen && ++g_look_wait >= 3){      /* a slider moves every frame: 20 times a second is enough */
        g_look_seen = pu_look_changed(); g_look_wait = 0;
        night_look(); g_q = -1;
    }
    if (!g_np){ if (r_night_track) r_night_track(0.0f, NULL); return; }
    if (g_test_at >= 0.0f){
        const int on = lm_race_seconds() >= g_test_at;
        if (on != g_test_on){
            g_test_on = on;
            if (on) write_red(); else write_blend(0);
            fprintf(stderr, "[night] test: df colours %s at %.1f s of race\n", on ? "red" : "back to day", lm_race_seconds());
        }
        return;
    }
    /* NIGHT4: a night track outside a "24 hours" race is the CRP's night as it is */
    const int idle = g_inv && g_force < 0.0f && lm_time_of_day() < 0.0;
    if (idle != g_idle){
        g_idle = idle;
        if (idle){
            fprintf(stderr, "[night] %s: not a 24 hours race: the track's own night\n", g_crp);
            if (r_night_windows) r_night_windows(0, NULL, 0.0f);     /* no day textures, no lit backdrop */
        }
    }
    if (idle){
        if (g_q != 256){ write_blend(256); g_q = 256; }
        if (r_night_track) r_night_track(0.0f, NULL);
        return;
    }
    float k = g_force >= 0.0f ? g_force : lm_night();
    k = k < 0.0f ? 0.0f : k > 1.0f ? 1.0f : k;
    /* NIGHT4 rainy day: the track's colours keep g_rain_night of the night's (its lamps' pools too) by day; the day
     * textures, the backdrop's lights and the light of the draws go by the hour itself */
    float lm_rain(void);
    const float kc = g_rain ? k + (1.0f - k) * g_rain_night * lm_rain() : k;
    const int q = (int)(kc * 256.0f + 0.5f);
    if (q != g_q){
        write_blend(q);
        if (g_q < 0 || q == 0 || q == 256 || abs(q - g_q) >= 32 || (q >> 6) != (g_q >> 6))
            fprintf(stderr, "[night] %s: night colours %.2f at %.1f s of race\n", g_crp, q / 256.0, lm_race_seconds());
        g_q = q;
    }
    if (r_night_track) r_night_track((float)(int)(k * 256.0f + 0.5f) / 256.0f, g_light);
}

/* ---- NIGHT2: the cars' light (see the top) ---- */
typedef struct { float p[3], rgb[3], moon[3], roof; } CarSlice;   /* rgb: the light at full night, before NIGHTCOL_LIGHT; roof: 0..1
                                                          * of the road there under a roof (NIGHT4: no rain); moon: TOD2, the
                                                          * part of rgb that is the moon's, the rest is the lamps' */
static CarSlice *g_sl;
static int g_nsl, g_car_on = -1, g_car_log, g_car_test;
static float g_sl_far[3];                             /* away from every slice: the track's median */
#define CELL 24.0f                                    /* the lookup grid's cells (m); a car looks at its own and the 8 around */
static int g_gw, g_gh, *g_gs, *g_gi;
static float g_gx0, g_gz0;

static void cars_drop(void){
    free(g_sl); free(g_gs); free(g_gi);
    g_sl = NULL; g_gs = g_gi = NULL; g_nsl = 0;
}
static int cmp_float(const void *a, const void *b){ const float x = *(const float *)a, y = *(const float *)b; return (x > y) - (x < y); }

/* the sidecar after the colours: 'SLIC', u32 n, n x { f32 x, y, z, u8 day r, g, b, night r, g, b, 2 pad } */
static void cars_parse(const char *crp, const uint8_t *b, long len){
    if (g_car_on < 0){ const char *e = getenv("NIGHTCAR"); g_car_on = !(e && *e == '0');
                       e = getenv("NIGHTCAR_LOG"); g_car_log = e && *e && *e != '0';
                       e = getenv("NIGHTCAR_TEST"); g_car_test = e && *e && *e != '0'; }
    if (!g_car_on) return;
    if (len < 8 || memcmp(b, "SLIC", 4)){ fprintf(stderr, "[night] %s: no slice table, the cars keep the hour's light\n", crp); return; }
    const uint32_t n = rd32(b + 4);
    if (n < 2 || n > 100000 || len < 8 + (long)n * 20){ fprintf(stderr, "[night] %s: slice table cut short: off\n", crp); return; }
    g_sl = calloc(n, sizeof *g_sl);
    float *ch = malloc(n * sizeof(float)), ref[3], mid[3];
    for (int c = 0; c < 3; c++){
        for (uint32_t i = 0; i < n; i++) ch[i] = b[8 + i * 20 + 12 + c];
        qsort(ch, n, sizeof *ch, cmp_float);
        ref[c] = ch[n * 4 / 5] > 16.0f ? ch[n * 4 / 5] : 16.0f;      /* the day's sunlit road */
    }
    for (uint32_t i = 0; i < n; i++){
        const uint8_t *r = b + 8 + i * 20;
        memcpy(g_sl[i].p, r, 12);
        g_sl[i].roof = r[18] / 255.0f;
        /* TOD2: the moon's part, as night_look has it for a corner (r, g, b here) */
        static const float FAR[3] = { 0.30f, 0.37f, 0.52f }, NFS4[3] = { 0.40f, 0.46f, 0.72f };
        float grey = 0.299f * r[12] + 0.587f * r[13] + 0.114f * r[14];
        if (grey < 1.0f) grey = 1.0f;
        for (int c = 0; c < 3; c++){
            float v = r[15 + c] / ref[c];
            g_sl[i].rgb[c] = v < 0.04f ? 0.04f : v > 1.25f ? 1.25f : v;
            const float m = (g_kind ? sqrtf(130.0f / grey) * (0.4f * r[12 + c] + 0.6f * grey) * FAR[c] : r[12 + c] * NFS4[c]) / ref[c];
            g_sl[i].moon[c] = m < g_sl[i].rgb[c] ? m : g_sl[i].rgb[c];
        }
    }
    for (int c = 0; c < 3; c++){
        for (uint32_t i = 0; i < n; i++) ch[i] = g_sl[i].rgb[c];
        qsort(ch, n, sizeof *ch, cmp_float);
        mid[c] = g_sl_far[c] = ch[n / 2];
    }
    free(ch);
    /* the grid over x, z: slice indices by cell */
    float x0 = g_sl[0].p[0], x1 = x0, z0 = g_sl[0].p[2], z1 = z0;
    for (uint32_t i = 1; i < n; i++){
        const float x = g_sl[i].p[0], z = g_sl[i].p[2];
        x0 = x < x0 ? x : x0; x1 = x > x1 ? x : x1; z0 = z < z0 ? z : z0; z1 = z > z1 ? z : z1;
    }
    g_gx0 = x0; g_gz0 = z0;
    g_gw = (int)((x1 - x0) / CELL) + 1; g_gh = (int)((z1 - z0) / CELL) + 1;
    if (g_gw < 1 || g_gh < 1 || (long)g_gw * g_gh > 4000000){ free(g_sl); g_sl = NULL; return; }
    g_gs = calloc((size_t)g_gw * g_gh + 1, sizeof *g_gs); g_gi = malloc(n * sizeof *g_gi);
    for (uint32_t i = 0; i < n; i++){
        const int cx = (int)((g_sl[i].p[0] - x0) / CELL), cz = (int)((g_sl[i].p[2] - z0) / CELL);
        g_gs[cz * g_gw + cx + 1]++;
    }
    for (int i = 0; i < g_gw * g_gh; i++) g_gs[i + 1] += g_gs[i];
    int *fill = malloc((size_t)g_gw * g_gh * sizeof *fill);
    memcpy(fill, g_gs, (size_t)g_gw * g_gh * sizeof *fill);
    for (uint32_t i = 0; i < n; i++){
        const int cx = (int)((g_sl[i].p[0] - x0) / CELL), cz = (int)((g_sl[i].p[2] - z0) / CELL);
        g_gi[fill[cz * g_gw + cx]++] = (int)i;
    }
    free(fill);
    g_nsl = (int)n;
    fprintf(stderr, "[night] %s: the cars' light from %u slices: sunlit day df %.0f %.0f %.0f, at full night median %.2f %.2f %.2f\n",
            crp, n, ref[0], ref[1], ref[2], mid[0], mid[1], mid[2]);
}

/* the grid's cell of a coordinate; anywhere off the grid (a car of no race: any number) is far outside, not (int) of it: from
 * INT_MAX the loops over a cell's neighbours never end */
static int cell_of(float v, float v0, int n){
    const float f = floorf((v - v0) / CELL);
    return f >= -2.0f && f <= (float)n + 1.0f ? (int)f : -10;
}

/* TOD2: a slice's light with the night tool's values: the moon's part by the cars' own, the lamps' by theirs and by what the lamps (in
 * a tunnel the tunnel's light) have on the track, so a car under a brighter lamp is brighter too */
static float g_car_moon = 1.0f, g_car_lamp = 1.0f, g_car_tun = 1.0f;
static void slice_light(const CarSlice *s, float *rgb){
    const float lamp = g_car_lamp + (g_car_tun - g_car_lamp) * s->roof;
    for (int c = 0; c < 3; c++){
        const float v = s->moon[c] * g_car_moon + (s->rgb[c] - s->moon[c]) * lamp;
        rgb[c] = v > 2.0f ? 2.0f : v;
    }
}

/* the light at a world position: the nearest slice (its height counts double), between it and the neighbour on that side; base: the
 * same without the night tool's values */
static int car_light(const float *p, float *rgb, float *base, float *dist){
    const int cx = cell_of(p[0], g_gx0, g_gw), cz = cell_of(p[2], g_gz0, g_gh);
    int best = -1; float bd = 3.4e38f;
    for (int z = cz - 1; z <= cz + 1; z++) for (int x = cx - 1; x <= cx + 1; x++){
        if (x < 0 || z < 0 || x >= g_gw || z >= g_gh) continue;
        for (int k = g_gs[z * g_gw + x]; k < g_gs[z * g_gw + x + 1]; k++){
            const CarSlice *s = &g_sl[g_gi[k]];
            const float dx = p[0] - s->p[0], dy = p[1] - s->p[1], dz = p[2] - s->p[2], d = dx * dx + 4.0f * dy * dy + dz * dz;
            if (d < bd){ bd = d; best = g_gi[k]; }
        }
    }
    if (best < 0 || !(p[0] == p[0])){
        for (int c = 0; c < 3; c++){ base[c] = g_sl_far[c]; rgb[c] = g_sl_far[c] * g_car_moon; }
        *dist = -1.0f; return -1;
    }
    *dist = sqrtf(bd);
    for (int side = 0; side < 2; side++){
        const int a = side ? best - 1 : best, b = side ? best : best + 1;
        if (a < 0 || b >= g_nsl) continue;
        const float *pa = g_sl[a].p, *pb = g_sl[b].p;
        const float ex = pb[0] - pa[0], ey = pb[1] - pa[1], ez = pb[2] - pa[2], l2 = ex * ex + ey * ey + ez * ez;
        if (!(l2 > 1e-6f)) continue;
        float t = ((p[0] - pa[0]) * ex + (p[1] - pa[1]) * ey + (p[2] - pa[2]) * ez) / l2;
        if (side == 0 && t <= 0.0f) continue;              /* behind the nearest: the segment before it */
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        float la[3], lb[3]; slice_light(&g_sl[a], la); slice_light(&g_sl[b], lb);
        for (int c = 0; c < 3; c++){ rgb[c] = la[c] + (lb[c] - la[c]) * t; base[c] = g_sl[a].rgb[c] + (g_sl[b].rgb[c] - g_sl[a].rgb[c]) * t; }
        return best;
    }
    slice_light(&g_sl[best], rgb); memcpy(base, g_sl[best].rgb, sizeof base[0] * 3);
    return best;
}

/* NIGHT4: how much of the road at p is under a roof (the slices' roof, as car_light finds them: between the nearest and
 * its neighbour); 0 away from every slice */
static float roof_at(const float *p){
    if (!g_nsl || !(p[0] == p[0])) return 0.0f;
    const int cx = cell_of(p[0], g_gx0, g_gw), cz = cell_of(p[2], g_gz0, g_gh);
    int best = -1; float bd = 3.4e38f;
    for (int z = cz - 1; z <= cz + 1; z++) for (int x = cx - 1; x <= cx + 1; x++){
        if (x < 0 || z < 0 || x >= g_gw || z >= g_gh) continue;
        for (int k = g_gs[z * g_gw + x]; k < g_gs[z * g_gw + x + 1]; k++){
            const CarSlice *s = &g_sl[g_gi[k]];
            const float dx = p[0] - s->p[0], dy = p[1] - s->p[1], dz = p[2] - s->p[2], d = dx * dx + 4.0f * dy * dy + dz * dz;
            if (d < bd){ bd = d; best = g_gi[k]; }
        }
    }
    if (best < 0) return 0.0f;
    for (int side = 0; side < 2; side++){
        const int a = side ? best - 1 : best, b = side ? best : best + 1;
        if (a < 0 || b >= g_nsl) continue;
        const float *pa = g_sl[a].p, *pb = g_sl[b].p;
        const float ex = pb[0] - pa[0], ey = pb[1] - pa[1], ez = pb[2] - pa[2], l2 = ex * ex + ey * ey + ez * ez;
        if (!(l2 > 1e-6f)) continue;
        float t = ((p[0] - pa[0]) * ex + (p[1] - pa[1]) * ey + (p[2] - pa[2]) * ez) / l2;
        if (side == 0 && t <= 0.0f) continue;
        t = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
        return g_sl[a].roof + (g_sl[b].roof - g_sl[a].roof) * t;
    }
    return g_sl[best].roof;
}

/* for the renderer (r_web.c): 16 floats a car = its drawn place (3), its drawn rows right / up / forward (9, the car +364 / +370
 * / +37C as pu_paint.c pu_wheel_cars), with light: its light at full night with NIGHTCOL_LIGHT (3), 1 (else those are left as
 * they are: the renderer asks for the lights once a frame, for the places at every draw, which the render interpolation moves).
 * Count; 0 when the cars keep the hour's light (no slice table, day, NIGHTCAR=0, the frontend) */
int pu_night_cars(float *out, int max, int light){
    if (!g_nsl || g_q <= 0 || g_left || g_idle || g_test_on || MR32(0x0065B928u)) return 0;
    int n = (int)MR32(CARS_N_CARS), k = 0;
    if (n > max) n = max;
    static double last = -10.0;
    const double t = lm_race_seconds();
    const int lg = light && g_car_log && (t - last >= 2.0 || t < last);
    if (light){ g_car_moon = pu_look(NL_CAR); g_car_lamp = pu_look(NL_CARLAMP) * pu_look(NL_LAMPS); g_car_tun = pu_look(NL_CARLAMP) * pu_look(NL_TUNNEL); }
    float lo = 9.0f, hi = -1.0f, dmax = 0.0f; int s_lo = -1, s_hi = -1;
    for (int i = 0; i < n; i++){
        const uint32_t car = MR32(CARS_L_CARS + 4u * (uint32_t)i);
        if (car < 0x10000u || car >= GUEST_END - 0x10000u) continue;
        float *o = out + 16 * k;
        memcpy(o, g_mem + car + 0x330, 12); memcpy(o + 3, g_mem + car + 0x364, 36);   /* as drawn (pu_interp.c blends them) */
        if (!light){ k++; continue; }
        float d, base[3];
        const int s = car_light(o, o + 12, base, &d);
        /* NIGHT4: a night track's cars by night as the stock night lights them (all of it: the night CRP's colours are
         * dark, by them the cars went near black; user 2026-12-18). NIGHT4_CAR sets it */
        if (g_inv){ static float v = -1.0f; if (v < 0.0f){ const char *e = getenv("NIGHT4_CAR"); v = e && *e ? (float)atof(e) : 1.0f; }
                    for (int c = 0; c < 3; c++) o[12 + c] = v * o[12 + c] / (base[c] > 1e-3f ? base[c] : 1e-3f); }
        if (g_car_test){ o[12] = 1.25f; o[13] = o[14] = 0.04f; }
        for (int c = 0; c < 3; c++) o[12 + c] *= g_light[c];
        o[15] = 1.0f;
        if (lg){
            const float l = 0.299f * o[12] + 0.587f * o[13] + 0.114f * o[14];
            if (l < lo){ lo = l; s_lo = s; }
            if (l > hi){ hi = l; s_hi = s; }
            if (d > dmax) dmax = d;
        }
        k++;
    }
    if (lg){ last = t;
        fprintf(stderr, "[night] cars at %.1f s (k %.2f): %d, farthest from a slice %.1f m, light %.2f (slice %d) .. %.2f (slice %d)\n",
                t, g_q / 256.0, k, dmax, lo, s_lo, hi, s_hi); }
    return k;
}

/* ---- NIGHT3: the lit windows (see the top); NIGHT4: a night track's day textures ---- */
/* the chunks after the colours: 'SLIC' (NIGHT2), 'WMAP' (NIGHT3: lit window maps, emissive by k; NIGHT4: the night backdrop
 * over the day sky's), 'DMAP' (NIGHT4: day textures by 1 - k), each u32 n, n x { char tag[4], u16 w, u16 h, w x h BGRA } */
static void windows_parse(const char *crp, const uint8_t *b, long len){
    if (!r_night_windows) return;
    static int on = -1, day_on = -1; static float gain = 1.0f;
    if (on < 0){ const char *e = getenv("NIGHTWIN"); on = !(e && *e == '0');
                 e = getenv("NIGHTWIN_GAIN"); if (e && *e){ gain = (float)atof(e); gain = gain < 0.0f ? 0.0f : gain > 8.0f ? 8.0f : gain; }
                 e = getenv("NIGHT4_TEX"); day_on = !(e && *e == '0'); }
    long at = 0;
    int cleared = 0;
    while (at + 8 <= len){
        const uint32_t n = rd32(b + at + 4);
        if (!memcmp(b + at, "SLIC", 4)){ if (n > 100000) break; at += 8 + (long)n * 20; continue; }
        if (!memcmp(b + at, "KIND", 4)){ if ((long)n > len) break; at += 8 + ((long)n + 3 & ~3L); continue; }
        const int wmap = !memcmp(b + at, "WMAP", 4), dmap = !memcmp(b + at, "DMAP", 4);
        if ((!wmap && !dmap) || n > 4096) break;
        long end = at + 8;
        for (uint32_t i = 0; i < n; i++){
            const uint32_t w = end + 8 <= len ? (uint32_t)b[end + 4] | (uint32_t)b[end + 5] << 8 : 0u;
            const uint32_t h = end + 8 <= len ? (uint32_t)b[end + 6] | (uint32_t)b[end + 7] << 8 : 0u;
            if (!w || !h || w > 1024 || h > 1024 || end + 8 + (long)(w * h * 4) > len){
                fprintf(stderr, "[night] %s: %s maps cut short: off\n", crp, wmap ? "lit window" : "day texture"); return; }
            end += 8 + (long)(w * h * 4);
        }
        if (wmap){
            if (!on) fprintf(stderr, "[night] %s: %u lit window maps, NIGHTWIN=0: off\n", crp, n);
            else { r_night_windows((int)n, b + at + 8, gain); cleared = 1;
                   fprintf(stderr, "[night] %s: lit windows on %u textures (gain %.2f)\n", crp, n, gain); }
        } else if (r_night_daymaps){
            if (!day_on) fprintf(stderr, "[night] %s: %u day textures, NIGHT4_TEX=0: off\n", crp, n);
            else { if (!cleared){ r_night_windows(0, NULL, gain); cleared = 1; }
                   r_night_daymaps((int)n, b + at + 8);
                   fprintf(stderr, "[night] %s: day textures for %u night ones\n", crp, n); }
        }
        at = end;
    }
}

/* ---- NIGHT4: the night flag. A night track's CRP makes the game set 00628A28 (00449B70, as it builds the headlight vertex
 * light layers: the time variant of the track): the night gauges (0042E710 / 0042F3A0), night.psh (00452590), the headlight
 * beams' night (pu_paint.c). In a "24 hours" race on a night track with a day (the sidecar read just before) it stays 0, as
 * on every day track: the hour brings the night (lm_night()). NIGHT4_FLAG=1 keeps the game's flag. ---- */
void sub_00449b70_orig(CPU *);
void sub_00449b70(CPU *restrict c){
    sub_00449b70_orig(c);
    if (!MR16(0x00628A28u) || !g_inv || g_force >= 0.0f) return;
    static int keep = -1; if (keep < 0){ const char *e = getenv("NIGHT4_FLAG"); keep = e && *e == '1'; }
    if (keep || !lm_light_pending()) return;
    MR16(0x00628A28u) = 0;
    MR32(0x0061BD4Cu) = 0;   /* its headlight layer's colour (00452680 sets it on night tracks only): one from an earlier race would light a stale place */
    static char said[64];
    if (strcmp(said, g_crp)){ snprintf(said, sizeof said, "%s", g_crp); fprintf(stderr, "[night] %s: NIGHT4 the game's night flag stays 0 (24 hours)\n", g_crp); }
}

/* NIGHT4 rainy day: on (1) in a "24 hours" race on a night track whose day is rainy; runtime/pu_lemans.c makes the day's
 * fog and darker light by it. The rain: the game reads it from the sky's weather keys (0045A8E0: the keys' +18 about the
 * car's slice, lerped); the track's own sky has none, so here it is RAIN_AMOUNT x the weather of the hour (lm_rain), none
 * under a roof. */
int pu_night_rain(void){ return g_rain && g_np && !g_idle && g_force < 0.0f && lm_time_of_day() >= 0.0; }
void sub_0045a8e0_orig(CPU *);
static float roof_at(const float *p);
#define RAIN_AMOUNT 0.55      /* user 2026-12-18: 0.8 was 1.5 x too much */
void sub_0045a8e0(CPU *restrict c){
    sub_0045a8e0_orig(c);
    const float set = pu_look(NL_RAIN);                /* TOD2: the night tool's rain; below 0 = the track's own */
    if (set < 0.0f && !pu_night_rain()) return;
    float lm_rain(void);
    double d = set >= 0.0f ? (double)set : RAIN_AMOUNT * (double)lm_rain();       /* the track's own sky has no rain: the rain is ours */
    /* none under a roof (the tunnel; user 2026-12-18 "rain in the tunnel"): the player's car (0065741C, the racers' list) */
    const int pl = (int)MR32(0x0065741Cu);
    const uint32_t car = pl >= 0 && pl < 16 ? MR32(CARS_L_RACER + 4u * (uint32_t)pl) : 0u;
    if (car >= 0x10000u && car < GUEST_END - 0x10000u){
        float p[3]; memcpy(p, g_mem + car + 0x330, 12);
        const float r = roof_at(p);
        d *= 1.0 - (double)r;
        static int under = 0;
        if ((r > 0.5f) != under){ under = r > 0.5f;
            fprintf(stderr, "[night] NIGHT4 %s a roof at %.1f s of race (%.0f %.0f %.0f): %s\n", under ? "under" : "out from under",
                    lm_race_seconds(), (double)p[0], (double)p[1], (double)p[2], under ? "no rain" : "the rain again"); }
    }
    c->st[c->top & 7] = d < 0.0 ? 0.0 : d;
}

/* NIGHT4: a night track with a made day (GameData\Track\<dir>.ncl, flags bit 0): the "24 hours" lists keep it
 * (runtime/ext/pur_hot_pursuit_menu.cpp KeepNewTracks). NIGHT4_LIST=0 leaves them out. */
static int day_sidecar(const char *dir){
    if (!dir || !*dir || strlen(dir) > 40) return 0;
    char ncl[80], host[1024];
    snprintf(ncl, sizeof ncl, "GameData\\Track\\%s.ncl", dir);
    if (!fileio_resolve_game(ncl, host, sizeof host)) return 0;
    FILE *f = fopen(host, "rb");
    uint8_t h[16] = { 0 };
    const int got = f && fread(h, 1, 16, f) == 16;
    if (f) fclose(f);
    return got && !memcmp(h, "NCL1", 4) && (rd32(h + 12) & 1u);
}
int pu_night_day_track(const char *dir){
    static int on = -1;
    if (on < 0){ const char *e = getenv("NIGHT4_LIST"); on = !(e && *e == '0'); const char *f = getenv("NIGHTCOL"); if (f && *f == '0') on = 0; }
    return on && day_sidecar(dir);
}

/* ---- NIGHT4: the day sky of a night track (runtime/fileio.c CreateFileA, reads only) ----
 * <...>\Sky\<X>.bin, .fsh or .txt of a "24 hours" race on a track whose sidecar GameData\Track\<X>.ncl says it is a night
 * track -> the same file of NIGHT4_SKY */
int pu_file_redirect(const char *win, char *out, size_t outsz){
    static int on = -1; static char sky[32] = "Atlantic";
    if (on < 0){ const char *e = getenv("NIGHT4_SKY"); on = !(e && *e == '0'); if (e && *e && *e != '0') snprintf(sky, sizeof sky, "%s", e);
                 const char *f = getenv("NIGHTCOL"); if (f && *f == '0') on = 0; }
    if (!on) return 0;
    const size_t n = strlen(win);
    if (n < 9 || n > 250 || (strcasecmp(win + n - 4, ".fsh") && strcasecmp(win + n - 4, ".txt") && strcasecmp(win + n - 4, ".bin"))) return 0;
    const char *b = win + n - 4;
    while (b > win && b[-1] != '\\' && b[-1] != '/') b--;
    if (b - win < 4 || strncasecmp(b - 4, "Sky", 3) || !lm_light_pending()) return 0;
    char name[64], ncl[300], host[1024];
    snprintf(name, sizeof name, "%.*s", (int)(win + n - 4 - b), b);
    /* TOD2: the Autobahn's clouds over this track's own sky and backdrop (tools/cloud_sky.py: Sky\\<track>_ab.fsh, .txt) */
    if (strcasecmp(win + n - 4, ".bin") && pu_look_clouds(name)){
        snprintf(out, outsz, "%.*s%s_ab%s", (int)(b - win), win, name, win + n - 4);
        if (fileio_resolve_game(out, host, sizeof host)){ fprintf(stderr, "[look] %s: the clouds of %s\n", win, out); return 1; }
    }
    snprintf(ncl, sizeof ncl, "GameData\\Track\\%s.ncl", name);
    if (!fileio_resolve_game(ncl, host, sizeof host)) return 0;
    FILE *f = fopen(host, "rb");
    uint8_t h[16] = { 0 };
    const int got = f && fread(h, 1, 16, f) == 16;
    if (f) fclose(f);
    if (!got || memcmp(h, "NCL1", 4) || !(rd32(h + 12) & 1u)) return 0;
    if (rd32(h + 12) & 2u){       /* a rainy day: the track's own sky, fogged (runtime/pu_lemans.c) */
        static char said[64];
        if (strcasecmp(said, name)){ snprintf(said, sizeof said, "%s", name); fprintf(stderr, "[night] NIGHT4 %s: a rainy day: the track's own sky\n", name); }
        return 0;
    }
    /* the track's own day sky file (tools/day_sky.py: the day sky with the track's horizon ring and a day backdrop) */
    snprintf(out, outsz, "%.*s%s_day%s", (int)(b - win), win, name, win + n - 4);
    if (!fileio_resolve_game(out, host, sizeof host))
        snprintf(out, outsz, "%.*s%s%s", (int)(b - win), win, sky, win + n - 4);
    fprintf(stderr, "[night] NIGHT4 %s: the day sky %s\n", win, out);
    return 1;
}
