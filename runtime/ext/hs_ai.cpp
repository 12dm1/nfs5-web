// nfs5-web, feature port of the PC wrapper's ai_tuning.cpp and the stuck reset of race_trace.cpp: racing AI on the converted
// High Stakes tracks. The [ai] values of the PC mod's dx11z.ini are constants here. runtime/pu_hooks.c calls in from the sites.
// Every number's story: the PC mod's ai_tuning.h and docs/findings (AI1, AI2, AI4, AI5, AI6).
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "hs_walls_math.h"
#include "hs_ai.h"
#include "../pu_cars.h"
#include "hs_walls.h"

extern "C" int fileio_resolve_game(const char *win, char *out, size_t outsz);

extern "C" float hs_ai_speed_lookahead(void);
namespace {
const float kSpeedLookahead = 1.3f;     // slices are 6.0 m on PU's tracks, 4.6 m on the converted ones
const float kGuardHalfWidth = 1.2f, kGuardMaxAccel = 9.0f;
const float kCapUnit = 1.0f / 3.6f;     // target speed +EB8 per km/h
const float kRefTrigger = 1.12f;
const float kSlipCos2 = 0.95677f;       // cos^2(12 deg)
const int kSlipThrottle = 64;
const float kStuckSeconds = 5.0f, kStuckMetres = 5.0f;

const uint32_t kCarTable = CARS_L_CARS, kSimTick = 0x00606AC4, kTrackData = 0x00628BC0, kReverse = 0x00657430, kDerby = 0x00657400;
const uint32_t kTrackName = 0x00657444, kRaceSetup = CARS_INFO;   // CARS1: both tables moved (runtime/pu_cars.h)

uint8_t *g_m;
bool g_converted;
template <class T> T &at(uint32_t a) { return *(T *)(g_m + a); }
uint32_t guest(const uint8_t *p) { return (uint32_t)(p - g_m); }

FILE *openGame(const char *win, const char *mode) {
    char path[1024];
    return fileio_resolve_game(win, path, sizeof path) ? fopen(path, mode) : nullptr;
}
int sliceCount() {
    const uint32_t td = at<uint32_t>(kTrackData);
    if (!td) return 0;
    const int n = at<int>(td);
    return n > 0 && n < 20000 ? n : 0;
}

// ---- reference speed table (AICarData/default.ais +0x80): no car takes a bend faster than the reference at the same severity
float g_refTable[40];
int g_refState;     // 0 not read, 1 on, -1 none
struct RefCar { uint32_t record; bool clamp; };
RefCar g_refCars[32]; int g_refCarCount;
void refLoad() {
    g_refState = -1;
    FILE *f = openGame("GameData\\Simulation\\AICarData\\default.ais", "rb");
    if (!f) return;
    if (fseek(f, 0x80, SEEK_SET) == 0 && fread(g_refTable, 4, 40, f) == 40) g_refState = 1;
    fclose(f);
}
bool refClampCar(uint32_t record) {
    for (int i = 0; i < g_refCarCount; ++i) if (g_refCars[i].record == record) return g_refCars[i].clamp;
    const float *own = &at<float>(record + 0x80);
    float worst = 0.0f;
    for (int i = 15; i < 40; ++i) if (g_refTable[i] > 0.0f && own[i] / g_refTable[i] > worst) worst = own[i] / g_refTable[i];
    const bool clamp = worst > kRefTrigger;
    if (g_refCarCount < 32) { g_refCars[g_refCarCount].record = record; g_refCars[g_refCarCount++].clamp = clamp; }
    return clamp;
}

// ---- per-car scale of the speed profile: GameData/Track/aiprofile_cars.txt + per-track "# carmul", "# carscale" lines
struct AisFile { char name[32]; uint8_t data[0x130]; float scale; bool listed; };
AisFile *g_ais; int g_aisCount;
float g_carScaleOther = 1.0f;
struct CarScaleSeen { uint32_t record; float scale; };
CarScaleSeen g_carSeen[64]; int g_carSeenCount;
float g_trackCarMul = 1.0f;
char g_trackScaleNames[16][32]; float g_trackScales[16]; int g_trackScaleCount;

void loadCarScales() {
    free(g_ais); g_ais = nullptr; g_aisCount = 0; g_carSeenCount = 0; g_carScaleOther = 1.0f;
    FILE *f = openGame("GameData\\Track\\aiprofile_cars.txt", "r");
    if (!f) return;
    static char names[64][32]; static float scales[64];
    int listed = 0;
    char line[128];
    while (fgets(line, sizeof line, f) && listed < 64) {
        char nm[32]; float k = 0.0f;
        if (line[0] == '#' || sscanf(line, "%31s %f", nm, &k) != 2 || k < 0.0f) continue;
        if (!strcmp(nm, "*")) { g_carScaleOther = k; continue; }
        strcpy(names[listed], nm); scales[listed++] = k;
    }
    fclose(f);
    char dirp[1024];
    if (!fileio_resolve_game("GameData\\Simulation\\AICarData\\default.ais", dirp, sizeof dirp)) return;
    char *slash = strrchr(dirp, '/');
    if (!slash) return;
    *slash = 0;
    DIR *d = opendir(dirp);
    if (!d) { fprintf(stderr, "[ai] cannot list %s\n", dirp); return; }
    g_ais = (AisFile *)malloc(sizeof(AisFile) * 128);
    while (struct dirent *e = readdir(d)) {
        const size_t len = strlen(e->d_name);
        if (g_aisCount >= 128 || len < 5 || strcasecmp(e->d_name + len - 4, ".ais")) continue;
        char file[1400];
        snprintf(file, sizeof file, "%s/%s", dirp, e->d_name);
        FILE *a = fopen(file, "rb");
        if (!a) continue;
        AisFile &x = g_ais[g_aisCount];
        const size_t got = fread(x.data, 1, sizeof x.data, a);
        fclose(a);
        if (got != sizeof x.data) continue;
        snprintf(x.name, sizeof x.name, "%.*s", (int)(len - 4), e->d_name);
        x.scale = g_carScaleOther; x.listed = false;
        for (int i = 0; i < listed; ++i) if (!strcasecmp(names[i], x.name)) { x.scale = scales[i]; x.listed = true; }
        x.scale *= g_trackCarMul;
        for (int i = 0; i < g_trackScaleCount; ++i) if (!strcasecmp(g_trackScaleNames[i], x.name)) x.scale = g_trackScales[i];
        ++g_aisCount;
    }
    closedir(d);
    g_carScaleOther *= g_trackCarMul;
    fprintf(stderr, "[ai] per-car profile scale: %d listed, others x%.2f, %d .ais files; track x%.2f, %d overrides\n", listed, g_carScaleOther, g_aisCount, g_trackCarMul, g_trackScaleCount);
}
float carScaleOf(const uint8_t *car) {
    if (!g_aisCount) return 1.0f;
    const uint32_t rec = *(const uint32_t *)(car + 0x764);
    if (!rec) return g_carScaleOther;
    for (int i = 0; i < g_carSeenCount; ++i) if (g_carSeen[i].record == rec) return g_carSeen[i].scale;
    int hit = -1;
    // By name first: the race setup (0065808C, stride 0x580) keeps the AI spec name at +0x2A8. Quick Race bots drive tuned
    // cars whose AI record matches no file byte for byte.
    const char *aisName = nullptr;
    for (int i = 0; i < CARS_MAX; ++i)
        if (at<uint32_t>(kCarTable + 4u * i) == guest(car)) { aisName = (const char *)(g_m + kRaceSetup + i * 0x580 + 0x2A8); break; }
    if (aisName && aisName[0])
        for (int i = 0; i < g_aisCount; ++i)
            if (!strncasecmp(aisName, g_ais[i].name, 32) && (hit < 0 || (g_ais[i].listed && !g_ais[hit].listed))) hit = i;
    float scale;
    if (hit >= 0) {
        // Parts make the game rebuild the AI record: the speed table against the stock file's says how much faster the car
        // became; the scale follows it up (x1.0 .. x1.2). The game lifts every Quick Race bot's table by 1.035: the base.
        const float *own = &at<float>(rec + 0x80);
        float stock[40];
        memcpy(stock, g_ais[hit].data + 0x80, sizeof stock);
        float sum = 0.0f; int cnt = 0;
        for (int i = 0; i < 40; ++i) if (stock[i] > 1.0f && own[i] > 0.0f && own[i] < 500.0f) { sum += own[i] / stock[i]; ++cnt; }
        const float tuned = cnt ? sum / (float)cnt / 1.035f : 1.0f;
        scale = g_ais[hit].scale * (tuned < 1.0f ? 1.0f : tuned > 1.2f ? 1.2f : tuned);
    } else {
        const uint8_t *r = &at<uint8_t>(rec);
        for (int i = 0; i < g_aisCount; ++i) {
            if (memcmp(r, g_ais[i].data, sizeof g_ais[i].data)) continue;
            if (hit < 0 || (g_ais[i].listed && !g_ais[hit].listed) || (g_ais[i].listed == g_ais[hit].listed && g_ais[i].scale < g_ais[hit].scale)) hit = i;
        }
        for (int i = 0; i < g_aisCount && hit < 0; ++i) if (!memcmp(r + 0x80, g_ais[i].data + 0x80, 160)) hit = i;
        int nearest = -1, best = (int)sizeof g_ais[0].data / 2;
        for (int i = 0; i < g_aisCount && hit < 0; ++i) {
            int diff = 0;
            for (int b = 0; b < (int)sizeof g_ais[i].data; ++b) diff += r[b] != g_ais[i].data[b];
            if (diff < best || (diff == best && nearest >= 0 && g_ais[i].listed && !g_ais[nearest].listed)) { best = diff; nearest = i; }
        }
        if (hit < 0) hit = nearest;
        scale = hit >= 0 ? g_ais[hit].scale : g_carScaleOther;
    }
    if (g_carSeenCount < 64) { g_carSeen[g_carSeenCount].record = rec; g_carSeen[g_carSeenCount++].scale = scale; }
    return scale;
}

// ---- per-track tables: <track>[_r].aiprofile (slice kmh), <track>[_r].aispeed (start end factor; max start end kmh)
float *g_profile, *g_zoneTable, *g_capTable;
int g_zoneCount;
char g_zoneTrack[40];
int g_zoneReverse = -1;

bool loadProfile(const char *track, int rev, int n) {
    free(g_profile); g_profile = nullptr;
    char win[128];
    snprintf(win, sizeof win, "GameData\\Track\\%s%s.aiprofile", track, rev ? "_r" : "");
    FILE *f = openGame(win, "r");
    if (!f) return false;
    float *table = (float *)calloc((size_t)n, sizeof(float));
    char line[128];
    int count = 0;
    g_trackCarMul = 1.0f; g_trackScaleCount = 0;
    while (fgets(line, sizeof line, f)) {
        int s = 0; float k = 0.0f; char nm[32];
        if (sscanf(line, "# carmul %f", &k) == 1 && k > 0.0f) { g_trackCarMul = k; continue; }
        if (g_trackScaleCount < 16 && sscanf(line, "# carscale %31s %f", nm, &k) == 2 && k >= 0.0f) {
            strcpy(g_trackScaleNames[g_trackScaleCount], nm); g_trackScales[g_trackScaleCount++] = k;
            continue;
        }
        if (line[0] == '#' || sscanf(line, "%d %f", &s, &k) != 2 || s < 0 || s >= n || k <= 0.0f) continue;
        table[s] = k * kCapUnit;
        ++count;
    }
    fclose(f);
    if (!count) { free(table); return false; }
    g_profile = table;
    loadCarScales();
    fprintf(stderr, "[ai] speed profile %s: %d of %d slices\n", win, count, n);
    return true;
}
void loadZones(const char *track, int rev) {
    free(g_zoneTable); free(g_capTable);
    g_zoneTable = g_capTable = nullptr; g_zoneCount = 0;
    const int count = sliceCount();
    const int n = count ? count : 4096;
    if (loadProfile(track, rev, n)) g_zoneCount = n;
    char win[128];
    snprintf(win, sizeof win, "GameData\\Track\\%s%s.aispeed", track, rev ? "_r" : "");
    FILE *f = openGame(win, "r");
    if (!f) return;
    float *table = (float *)malloc(sizeof(float) * (size_t)n), *caps = (float *)calloc((size_t)n, sizeof(float));
    for (int i = 0; i < n; ++i) table[i] = 1.0f;
    char line[256];
    int zones = 0, capped = 0;
    while (fgets(line, sizeof line, f)) {
        int a = 0, b = 0; float k = 1.0f;
        if (line[0] == '#') continue;
        if (sscanf(line, "max %d %d %f", &a, &b, &k) == 3) {
            for (int i = a; i <= b; ++i) caps[((i % n) + n) % n] = k > 0.0f ? k * kCapUnit : 0.0f;
            ++capped;
            continue;
        }
        if (sscanf(line, "%d %d %f", &a, &b, &k) != 3) continue;
        for (int i = a; i <= b; ++i) table[((i % n) + n) % n] = k;
        ++zones;
    }
    fclose(f);
    g_zoneTable = table;
    if (capped) g_capTable = caps; else free(caps);
    g_zoneCount = n;
    fprintf(stderr, "[ai] %s: %d zones + %d speed caps over %d slices\n", win, zones, capped, n);
}
void checkZoneTrack() {
    const char *cur = (const char *)(g_m + kTrackName);
    const int rev = at<int>(kReverse) != 0;
    if (!strncmp(cur, g_zoneTrack, 32) && rev == g_zoneReverse) return;
    memcpy(g_zoneTrack, cur, 32);
    g_zoneTrack[32] = 0;
    g_zoneReverse = rev;
    g_refCarCount = 0;
    loadZones(g_zoneTrack, rev);
}
bool profiled(const uint8_t *car) {
    if (!g_profile || !g_converted) return false;
    const uint32_t flags = *(const uint32_t *)(car + 0x52C);    // 1 racer, 10 traffic, 20 cop, 80 smackable
    if (!(flags & 1) || (flags & 0xB0)) return false;
    const int s = *(const int16_t *)(car + 8);
    return s >= 0 && s < g_zoneCount && g_profile[s] > 0.0f && carScaleOf(car) > 0.0f;     // scale 0: planner + .aispeed
}

// ---- target guard: the AI does not know the real walls (islands, pillars, inner walls)
bool pathBlocked(const HsWallSeg *walls, int n, float px, float pz, float tx, float tz, float y, float w) {
    const float dx = tx - px, dz = tz - pz;
    const float len = sqrtf(dx * dx + dz * dz);
    if (len < 1.0f) return false;
    const float nx = -dz / len, nz = dx / len;
    for (int k = -1; k <= 1; ++k) {
        const float ax = px + nx * w * k, az = pz + nz * w * k, bx = tx + nx * w * k, bz = tz + nz * w * k;
        for (int i = 0; i < n; ++i) {
            const HsWallSeg &s = walls[i];
            if (!HsWallYHits(s, y)) continue;
            const float ex = s.bx - s.ax, ez = s.bz - s.az;
            const float den = (bx - ax) * ez - (bz - az) * ex;
            if (fabsf(den) < 1e-6f) continue;
            const float u = ((s.ax - ax) * ez - (s.az - az) * ex) / den;
            const float v = ((s.ax - ax) * (bz - az) - (s.az - az) * (bx - ax)) / den;
            if (u > 1.0f / len && u <= 1.0f && v >= 0.0f && v <= 1.0f) return true;
        }
    }
    return false;
}
float neededAccel(const uint8_t *car, const float *p, float cx, float cz) {
    const float *vel = (const float *)(car + 0x33C), *right = (const float *)(car + 0x364);
    const float v2 = vel[0] * vel[0] + vel[2] * vel[2];
    const float rl = sqrtf(right[0] * right[0] + right[2] * right[2]);
    const float dx = cx - p[0], dz = cz - p[2], d2 = dx * dx + dz * dz;
    if (rl < 0.1f || d2 < 1.0f) return 0.0f;
    const float lat = (dx * right[0] + dz * right[2]) / rl;
    return v2 * 2.0f * fabsf(lat) / d2;
}

// ---- stuck reset (AI5)
struct StuckState {
    uint32_t car, lastTick, anchorTick, lastResetTick;
    int lastSlice, progress, anchorProgress, lastResetSlice, repeats;
    bool moved;
    float anchorPos[3];
};
StuckState g_stuck[CARS_MAX];

// ---- AITRACE=<ticks>: one line per AI car every <ticks> simulation ticks (speed, target, throttle/brake, planner index)
int g_trace = -1;
struct TraceCar { int idx; float in, table, out; };
TraceCar g_tr[CARS_MAX];
int carIndex(const uint8_t *car) {
    const uint32_t g = guest(car);
    for (int i = 0; i < CARS_MAX; ++i) if (at<uint32_t>(kCarTable + 4u * i) == g) return i;
    return -1;
}

// ---- LM1 GT4 tracks (LM_GT4_TRACKS, default "lemans,nurburg"; docs/tasks/LM1-le-mans-endurance.md "AI"): in every race on them.
// The stock target of 0040B650 is table[severity of the next 30-39 slices] x the driver's skill +EA0 (0.6-0.8 in a Quick
// Race, re-rolled per bend class) x surface x rubber band. On a 13.6 km lap that means: on the straights the bots hold
// 60-75 % of their table's top speed with throttle and a touch of brake in turn ("gas-brake"); and the 39-slice (180 m)
// window is too short to brake for a chicane from 300 km/h. Here, on these tracks only:
//   * a straight in the window (severity index 0-1) has no target: full throttle to the car's own top speed;
//   * a bend keeps the stock table value, the skill fading in from index 2 to LM_AI_FULL (none on the straights), the
//     reference clamp only on real bends (index >= 6);
//   * beyond the window: a braking curve (LM_AI_BRAKE m/s^2) to each corner's speed sqrt(LM_AI_LAT / curvature), the
//     curvature being the planner's own severity over 12 slices (55 m) per metre (lat 10: Dunlop 77 km/h, Tertre Rouge
//     99, the Mulsanne chicanes 77, the stock bots' own minimums there 77, 105, 13-45), taken at the window's far end
//     (the planner's lookahead), so a car arrives at the window no faster than it can brake for what comes into it;
//     inside the window the stock target and braking decide, as before; while that curve
//     is the limit the brake follows it with a stronger gain than the stock controller's (hs_ai_throttle);
//   * the driver's random skill roll is kept out (+E9C = the class the planner computes next, +EA0 = 1), the stock
//     tail only adds the surface and the rubber band.
//   LM_AI=0  the stock planner on these tracks too (tests)    LM_AI_LAT, LM_AI_BRAKE, LM_AI_LEAD (s), LM_AI_KB, LM_AI_FULL
const float kNoLimit = 150.0f;          // m/s: no bend in sight
const int kSpan = 12;                   // slices over which a corner's curvature is measured
struct EnduCfg { int on; float lat, brake, lead, kb; int full; };
EnduCfg g_endu = { -1, 10.0f, 8.5f, 0.25f, 48.0f, 6 };
char g_enduTracks[256] = "lemans,nurburg";   // the GT4 tracks (their AI straights and sand); LM_GT4_TRACKS
char g_enduName[40]; int g_enduHit;
float *g_enduCurve; int g_curveN, g_curveRev = -1; uint32_t g_curveTd;
bool g_farBinding[CARS_MAX];

void enduConfig() {
    if (g_endu.on >= 0) return;
    const char *e = getenv("LM_AI");
    g_endu.on = !(e && *e == '0');
    if ((e = getenv("LM_AI_LAT")) && atof(e) > 0) g_endu.lat = (float)atof(e);
    if ((e = getenv("LM_AI_BRAKE")) && atof(e) > 0) g_endu.brake = (float)atof(e);
    if ((e = getenv("LM_AI_LEAD")) && *e) g_endu.lead = (float)atof(e);
    if ((e = getenv("LM_AI_KB")) && *e) g_endu.kb = (float)atof(e);
    if ((e = getenv("LM_AI_FULL")) && atoi(e) > 2) g_endu.full = atoi(e);
    if ((e = getenv("LM_GT4_TRACKS")) && *e) snprintf(g_enduTracks, sizeof g_enduTracks, "%s", e);
    fprintf(stderr, "[ai] LM1 endurance AI %s on '%s': corners %.1f m/s2, braking %.1f m/s2, lead %.2f s, brake gain %.0f, skill from index %d\n",
            g_endu.on ? "on" : "off", g_enduTracks, g_endu.lat, g_endu.brake, g_endu.lead, g_endu.kb, g_endu.full);
}
bool enduranceTrack() {
    enduConfig();
    const char *cur = (const char *)(g_m + kTrackName);
    if (strncmp(cur, g_enduName, 32)) {
        memcpy(g_enduName, cur, 32); g_enduName[32] = 0;
        g_enduHit = 0;
        char list[256]; snprintf(list, sizeof list, "%s", g_enduTracks);
        for (char *t = strtok(list, ","); t; t = strtok(nullptr, ",")) if (!strcasecmp(t, g_enduName)) g_enduHit = 1;
    }
    return g_enduHit;
}
// the braking curve (m/s per slice) to the corners: from the SimD centreline (the planner's severity over kSpan slices)
const float *enduCurve() {
    const uint32_t td = at<uint32_t>(kTrackData);
    const int n = sliceCount(), rev = at<int>(kReverse) != 0;
    if (!n || !td) return nullptr;
    if (g_enduCurve && n == g_curveN && rev == g_curveRev && td == g_curveTd) return g_enduCurve;
    free(g_enduCurve);
    g_curveN = n; g_curveRev = rev; g_curveTd = td;
    const uint32_t sim = at<uint32_t>(td + 12);
    auto vec = [&](int i, uint32_t off) { return &at<float>(sim + (uint32_t)(((i % n) + n) % n) * 0x50u + off); };
    float *k = (float *)malloc(sizeof(float) * (size_t)n), *seg = (float *)malloc(sizeof(float) * (size_t)n);
    float *tc = (float *)malloc(sizeof(float) * (size_t)n);
    const int dir = rev ? -1 : 1;
    for (int j = 0; j < n; ++j) {
        // the planner's own measure of a bend (max left + max right heading change of the forward vectors) over the next
        // kSpan slices, as a curvature: a chicane counts both ways, a kink in a straight hardly at all
        const float *f0 = vec(j, 0x1C);
        float ml = 0.0f, mr = 0.0f;
        for (int i = 2; i <= kSpan; ++i) {
            const float *fk = vec(j + dir * i, 0x1C), *rk = vec(j + dir * i, 0x28);
            const float c = fk[0] * f0[0] + fk[1] * f0[1] + fk[2] * f0[2];
            const float a = acosf(c > 1.0f ? 1.0f : c < -1.0f ? -1.0f : c);
            if (rk[0] * f0[0] + rk[1] * f0[1] + rk[2] * f0[2] >= 0.0f) { if (a > ml) ml = a; } else if (a > mr) mr = a;
        }
        const float *p0 = vec(j, 0x04), *p1 = vec(j + dir, 0x04);
        seg[j] = sqrtf((p1[0] - p0[0]) * (p1[0] - p0[0]) + (p1[1] - p0[1]) * (p1[1] - p0[1]) + (p1[2] - p0[2]) * (p1[2] - p0[2]));
        k[j] = (ml + mr) / ((float)kSpan * (seg[j] > 1.0f ? seg[j] : 1.0f));
    }
    int corners = 0;
    for (int j = 0; j < n; ++j) {
        const float km = k[j];
        tc[j] = km > 1e-5f ? sqrtf(g_endu.lat / km) : kNoLimit;
        if (tc[j] > kNoLimit) tc[j] = kNoLimit;
        corners += tc[j] < 30.0f;
    }
    const float a2 = 2.0f * g_endu.brake;
    for (int pass = 0; pass < 2; ++pass)        // backwards along the driving direction, twice round the loop
        for (int m = n - 1; m >= 0; --m) {
            const int j = dir > 0 ? m : n - 1 - m, nx = ((j + dir) % n + n) % n;
            const float b = sqrtf(tc[nx] * tc[nx] + a2 * seg[j]);
            if (b < tc[j]) tc[j] = b;
        }
    free(k); free(seg);
    g_enduCurve = tc;
    fprintf(stderr, "[ai] LM1 endurance AI: braking curve over %d slices%s, %d slices of corners under 108 km/h\n", n,
            rev ? " (reverse)" : "", corners);
    return tc;
}
int skillClass(float idxf) { return idxf > 20.0f ? 0 : idxf > 10.0f ? 1 : 2; }
bool enduActive(const uint8_t *car) {
    if (!g_converted || !enduranceTrack() || !g_endu.on) return false;
    const uint32_t flags = *(const uint32_t *)(car + 0x52C);    // racers only (not traffic or cops)
    return (flags & 1) && !(flags & 0xB0);
}
// at the target store (0040BAF0): false = not on an endurance track, the stock path
bool enduTarget(uint8_t *car, int idx, float idxf, float *target) {
    if (!enduActive(car)) return false;
    const float *tc = enduCurve();
    const int ci = carIndex(car);
    if (!tc || ci < 0) return false;
    const int n = g_curveN, dir = g_curveRev ? -1 : 1, s = *(const int16_t *)(car + 8);
    if (s < 0 || s >= n) return false;
    const uint32_t record = *(const uint32_t *)(car + 0x764), driver = *(const uint32_t *)(car + 0x558);
    const float own = record && idx >= 0 && idx < 40 ? at<float>(record + 0x80 + 4u * (uint32_t)idx) : 0.0f;
    const float dmg = own > 0.0f && *target > 0.0f && *target < own ? *target / own : 1.0f;   // 00493960, as the planner had it
    // the window: no limit on a straight, the stock value with the skill fading in on a bend
    float win = kNoLimit;
    if (idx >= 2) {
        win = *target;
        if (idx >= 6 && idx < 40 && g_refState == 1 && record && refClampCar(record) && own > g_refTable[idx])
            win *= g_refTable[idx] / own;
        float skill = driver ? at<float>(driver + 0x154 + 4u * (uint32_t)skillClass(idxf)) : 1.0f;
        if (!(skill > 0.2f && skill <= 1.5f)) skill = 1.0f;
        float w = (float)(idx - 1) / (float)(g_endu.full - 1);
        w = w < 0.0f ? 0.0f : w > 1.0f ? 1.0f : w;
        win *= 1.0f - (1.0f - skill) * w;
    }
    // beyond it: the braking curve at the window's far end (the planner's own lookahead at this speed, as 0040B650
    // computes it), plus the braking over the window itself: the car reaches the window's edge no faster than it can
    // brake for what then comes into it; inside the window the stock target (and its stock braking) decides
    const float speed = *(const float *)(car + 0x35C);
    const uint32_t sim = *(const uint32_t *)(car + 0x760);
    float prm = speed * 0.2f * (sim ? at<float>(sim + 0x13C) : 1.0f);
    if (prm >= 23.0f) prm = 23.0f;
    int L = record ? (int)lrintf(at<float>(record + 0x20 + 4u * (uint32_t)lrintf(prm > 0.0f ? prm : 0.0f)) * hs_ai_speed_lookahead()) : 30;
    L = L < 2 ? 2 : L > 60 ? 60 : L;
    float far = tc[((s + dir * L) % n + n) % n];
    float room = 4.595f * (float)L - speed * g_endu.lead;   // the lead: start braking that much earlier
    far = sqrtf(far * far + 2.0f * g_endu.brake * (room > 0.0f ? room : 0.0f));
    far *= dmg;
    g_farBinding[ci] = far < win;
    *target = far < win ? far : win;
    *(int *)(car + 0xE9C) = skillClass(idxf);   // no new skill roll: the class is the one 0040B650 computes next
    *(float *)(car + 0xEA0) = 1.0f;
    return true;
}

// ---- LM1 sand: the gravel traps of a GT4 track (LM_GT4_TRACKS; docs/tasks/LM1-le-mans-endurance.md "Sand").
// GT4's gravel (runway attr 3) is surface nibble LM_SAND_SURF (default 5, dirt) in the track's CRP. A wheel on it ploughs:
// it takes a quarter of a drag a0 * min(1, v / 8) + a1 * v (m/s^2) against the car's ground velocity, at the wheel's
// contact point, so one side in the trap pulls the car a little into it (the torque r x F, as 0049F160 sums the tyres' own,
// at a fifth of a real car's mass / inertia: a full one spun cars round, too much to drive) and the
// whole car in it is brought to a crawl (a0 5, a1 0.2: 13 m/s^2 at 144 km/h, 6 at 36 km/h, 3 at 14 km/h, about what first
// gear pulls, so a car can still drive out); and the car's rotation about its up axis (with none, its sideways slide) is
// wound up gently towards spin * min(v, 30) rad/s (0.375 rad/s at most), so a car that arrives turning turns on a little
// further, but stays drivable. Per car step (00498FF0)
// after the stock step, airborne cars excepted. It reads only the car's own state (its wheels' surfaces, velocity,
// rotation, orientation): the same on every machine, for the AI and for humans.
//   LM_SAND=0 off   LM_SAND_SURF   LM_SAND_A0, LM_SAND_A1 (m/s^2, 1/s)   LM_SAND_TORQUE (mass / yaw inertia, 1/m^2)
//   LM_SAND_SPIN (rad/s per m/s), LM_SAND_RATE (1/s)   LM_SAND_TEST=<slice>[:<slice>] (debug: car 0 all four wheels on
//   sand for 3 s from first reaching the first slice, its left wheels only for 2 s from the second)   SANDTRACE=1 (car 0's
//   steps in sand). LM_SAND_MINLAT=<m> (debug: a wheel nearer the centreline than that is not in sand; a test aid from
//   when GT4's verge was surface 5 too; lemans.crp now has it as grass). The stock step 0049BBA0 clamps each component of
//   the rotation to 0.75 rad/s for a bot, 2.25 for a human.
struct SandCfg { int on, surf; float a0, a1, torque, spin, rate; uint32_t test1, test2; int trace; float minLat; };
SandCfg g_sand = { -1, 5, 5.0f, 0.2f, 0.15f, 0.0125f, 4.0f, 0, 0, 0, 0.0f };   // torque, spin x1.25 (user 2026-12-18)
uint32_t g_sandTest[2];                // the ticks car 0 reached the test slices
struct SandCar { int in; uint32_t t0, last; float v0, vmin, yaw; int16_t s0; float fp[3], rp[3]; };
SandCar g_sandCar[CARS_MAX];

void sandConfig() {
    if (g_sand.on >= 0) return;
    const char *e = getenv("LM_SAND");
    g_sand.on = !(e && *e == '0');
    if ((e = getenv("LM_SAND_SURF")) && atoi(e) > 0) g_sand.surf = atoi(e) & 0xF;
    if ((e = getenv("LM_SAND_A0")) && *e) g_sand.a0 = (float)atof(e);
    if ((e = getenv("LM_SAND_A1")) && *e) g_sand.a1 = (float)atof(e);
    if ((e = getenv("LM_SAND_TORQUE")) && *e) g_sand.torque = (float)atof(e);
    if ((e = getenv("LM_SAND_SPIN")) && *e) g_sand.spin = (float)atof(e);
    if ((e = getenv("LM_SAND_RATE")) && *e) g_sand.rate = (float)atof(e);
    if ((e = getenv("LM_SAND_TEST")) && *e) { g_sand.test1 = (uint32_t)atoi(e); const char *c = strpbrk(e, ",:"); if (c) g_sand.test2 = (uint32_t)atoi(c + 1); }
    g_sand.trace = getenv("SANDTRACE") != nullptr;
    if ((e = getenv("LM_SAND_MINLAT")) && *e) g_sand.minLat = (float)atof(e);
    fprintf(stderr, "[sand] LM1 sand %s: surface %d, drag %.1f m/s2 + %.2f/s x v, torque %.2f, spin %.3f rad/s per m/s at %.1f/s%s\n",
            g_sand.on ? "on" : "off", g_sand.surf, g_sand.a0, g_sand.a1, g_sand.torque, g_sand.spin, g_sand.rate,
            g_sand.test1 ? " (test)" : "");
}
inline float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
inline void cross3(const float *a, const float *b, float *o) {
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
}

void sandStep(uint8_t *car) {
    sandConfig();
    if (!g_sand.on || !g_converted || !enduranceTrack()) return;
    const int ci = carIndex(car);
    if (ci < 0) return;
    float *vel = (float *)(car + 0x33C), *w = (float *)(car + 0x388);
    const float *pos = (const float *)(car + 0x330), *right = (const float *)(car + 0x364), *up = (const float *)(car + 0x370),
                *fwd = (const float *)(car + 0x37C);
    const uint32_t tick = at<uint32_t>(kSimTick);
    SandCar &sc = g_sandCar[ci];
    if (tick < sc.last) sc = SandCar{};                 // a new race
    sc.last = tick;
    const float vu = dot3(vel, up);
    float vh[3] = { vel[0] - up[0] * vu, vel[1] - up[1] * vu, vel[2] - up[2] * vu };
    const float speed = sqrtf(dot3(vh, vh));
    // which wheels plough (car+7BC + i*C4: +88 the surface word under the wheel, +30 its contact point)
    int test = 0;
    if (ci == 0 && (g_sand.test1 || g_sand.test2)) {
        const int sl = *(const int16_t *)(car + 8);
        if (tick < 64) g_sandTest[0] = g_sandTest[1] = 0;
        for (int k = 0; k < 2; ++k) {
            const int at = (int)(k ? g_sand.test2 : g_sand.test1);
            if (at && !g_sandTest[k] && tick > 0x1C0 && sl >= at && sl < at + 40) {
                g_sandTest[k] = tick;
                fprintf(stderr, "[sand] test %d: car 0 at slice %d, %.0f km/h\n", k + 1, sl, speed * 3.6f);
            }
        }
        if (g_sandTest[0] && tick - g_sandTest[0] < 3 * 64) test = 1;
        if (g_sandTest[1] && tick - g_sandTest[1] < 2 * 64) test = 2;
    }
    bool on[4]; int n = 0;
    for (int i = 0; i < 4; ++i) {
        const uint8_t *wh = car + 0x7BC + 0xC4 * i;
        on[i] = (*(const uint32_t *)(wh + 0x88) & 0xF) == (uint32_t)g_sand.surf;
        if (on[i] && g_sand.minLat > 0.0f) {
            const uint32_t td = at<uint32_t>(kTrackData);
            const int ns = sliceCount(), sl = *(const int16_t *)(car + 8);
            if (td && ns && sl >= 0 && sl < ns) {
                const uint32_t rec = at<uint32_t>(td + 12) + (uint32_t)sl * 0x50u;
                const float *p = (const float *)(wh + 0x30), *sp = &at<float>(rec + 4), *sr = &at<float>(rec + 0x28);
                const float d[3] = { p[0] - sp[0], p[1] - sp[1], p[2] - sp[2] };
                if (fabsf(dot3(d, sr)) < g_sand.minLat) on[i] = false;
            }
        }
        if (test == 1) on[i] = true;
        if (test == 2) { const float *p = (const float *)(wh + 0x30); const float r[3] = { p[0] - pos[0], p[1] - pos[1], p[2] - pos[2] }; on[i] = dot3(r, right) < 0.0f; }
        n += on[i];
    }
    const bool grounded = *(const float *)(car + 0x3A0) >= 0.5f;     // as 0049FD30: the tyres work only then
    const float wup = dot3(w, up);
    if (n && grounded && speed > 0.5f) {
        const float dt = at<float>(0x005B24B8);                       // the sim's step, 1/32 s
        const float a = 0.25f * (g_sand.a0 * (speed < 8.0f ? speed / 8.0f : 1.0f) + g_sand.a1 * speed);   // per wheel
        float dv = a * (float)n * dt;
        if (dv > speed) dv = speed;
        const float k = dv / speed;
        for (int j = 0; j < 3; ++j) vel[j] -= vh[j] * k;
        // the drag at each ploughing wheel's contact point turns the car: dw = m/I * sum(r x F) dt
        float rs[3] = { 0, 0, 0 };
        for (int i = 0; i < 4; ++i) if (on[i]) {
            const float *p = (const float *)(car + 0x7BC + 0xC4 * i + 0x30);
            for (int j = 0; j < 3; ++j) rs[j] += p[j] - pos[j];
        }
        const float f[3] = { -vh[0] / speed * a, -vh[1] / speed * a, -vh[2] / speed * a };
        float tq[3]; cross3(rs, f, tq);
        const float tu = dot3(tq, up) * g_sand.torque * dt;            // about the up axis only
        for (int j = 0; j < 3; ++j) w[j] += up[j] * tu;
        // the spin: the rotation it already has (or else its slide) is wound up; positive about up turns fwd to right
        const float wu = dot3(w, up), vr = dot3(vh, right);
        const float sgn = fabsf(wu) > 0.15f ? (wu > 0.0f ? 1.0f : -1.0f) : fabsf(vr) > 1.0f ? (vr > 0.0f ? -1.0f : 1.0f) : 0.0f;
        const float tgt = sgn * g_sand.spin * (speed < 30.0f ? speed : 30.0f);
        if (sgn != 0.0f && sgn * wu < sgn * tgt) {
            float g = g_sand.rate * (float)n * 0.25f * dt;
            if (g > 1.0f) g = 1.0f;
            const float d = (tgt - wu) * g;
            for (int j = 0; j < 3; ++j) w[j] += up[j] * d;
        }
        if (g_sand.trace && ci == 0)
            fprintf(stderr, "[sand] t=%u car 0 wheels %d%d%d%d v %.1f km/h dv %.2f wup %.3f -> %.3f vr %.1f torque %.3f grounded %.2f\n", tick,
                    on[0], on[1], on[2], on[3], speed * 3.6f, dv * 3.6f, wup, dot3(w, up), vr, tu,
                    *(const float *)(car + 0x3A0));
    }
    // a log line per visit: entry speed, lowest speed, the heading turned
    const bool inside = n > 0 && speed > 0.5f;
    if (inside && !sc.in) {
        sc.in = 1; sc.t0 = tick; sc.v0 = speed; sc.vmin = speed; sc.yaw = 0.0f; sc.s0 = *(const int16_t *)(car + 8);
        memcpy(sc.fp, fwd, 12); memcpy(sc.rp, right, 12);
    } else if (sc.in) {
        if (speed < sc.vmin) sc.vmin = speed;
        sc.yaw += atan2f(dot3(fwd, sc.rp), dot3(fwd, sc.fp)) * 57.29578f;    // + = the nose went to the right
        memcpy(sc.fp, fwd, 12); memcpy(sc.rp, right, 12);
        if (!inside && tick - sc.t0 > 8) {
            fprintf(stderr, "[sand] car %d slice %d: in at %.0f km/h, %.1f s, lowest %.0f km/h, out at %.0f km/h, turned %.0f deg (+ right)\n", ci,
                    sc.s0, sc.v0 * 3.6f, (float)(tick - sc.t0) / 64.0f, sc.vmin * 3.6f, speed * 3.6f, sc.yaw);
            sc.in = 0;
        } else if (!inside) sc.in = 0;
    }
}

} // namespace

extern "C" void hs_ai_init(uint8_t *mem) { g_m = mem; }

extern "C" void hs_ai_set_converted(int converted) {
    if (!g_refState) refLoad();
    checkZoneTrack();
    g_converted = converted != 0;
}
extern "C" void hs_sand_step(uint8_t *car) { sandStep(car); }   // g_m is 0 in the wasm build: the guest starts at linear 0
extern "C" float hs_ai_speed_lookahead(void) { return g_converted ? kSpeedLookahead : 1.0f; }
extern "C" float hs_ai_zone(const uint8_t *car) {
    const int s = *(const int16_t *)(car + 8);
    return g_zoneTable && (unsigned)s < (unsigned)g_zoneCount ? g_zoneTable[s] : 1.0f;
}
// after fstp [car+EB8] at 0040BAEA; idx = the severity index of 0040B650
extern "C" void hs_ai_target(uint8_t *car, int idx, float idxf) {
    float *target = (float *)(car + 0xEB8);
    const float traceIn = *target;
    const bool endu = enduTarget(car, idx, idxf, target);
    const bool prof = !endu && profiled(car);
    if (prof) *target = g_profile[*(const int16_t *)(car + 8)] * carScaleOf(car);
    if (g_refState == 1 && g_converted && idx >= 0 && idx < 40 && !prof && !endu) {
        const uint32_t record = *(const uint32_t *)(car + 0x764);
        if (record && refClampCar(record)) {
            const float own = (&at<float>(record + 0x80))[idx];
            if (own > g_refTable[idx] && own > 0.0f) *target *= g_refTable[idx] / own;
        }
    }
    if (g_converted) {
        const float *v = (const float *)(car + 0x33C), *f = (const float *)(car + 0x37C);
        const float vv = v[0] * v[0] + v[2] * v[2], ff = f[0] * f[0] + f[2] * f[2];
        if (vv >= 69.4f && ff >= 0.01f) {       // from 30 km/h
            const float d = v[0] * f[0] + v[2] * f[2];
            if (!(d > 0.0f && d * d >= kSlipCos2 * vv * ff)) { const float speed = sqrtf(vv); if (*target > speed) *target = speed; }
        }
    }
    if (g_capTable && !prof && !endu) {
        const int s = *(const int16_t *)(car + 8);
        if ((unsigned)s < (unsigned)g_zoneCount && g_capTable[s] > 0.0f && g_capTable[s] < *target) *target = g_capTable[s];
    }
    if (g_trace) {
        const int ci = carIndex(car);
        if (ci >= 0) {
            const uint32_t record = *(const uint32_t *)(car + 0x764);
            g_tr[ci].idx = idx; g_tr[ci].in = traceIn; g_tr[ci].out = *target;
            g_tr[ci].table = record && idx >= 0 && idx < 40 ? (&at<float>(record + 0x80))[idx] : 0.0f;
        }
    }
}
// at 0040C865, call 00532330 (target - position): t and p are the target and the car's position
extern "C" void hs_ai_guard(const uint8_t *car, float *t, const float *p) {
    if (!g_converted || !car) return;
    static HsWallSeg walls[288];
    int n = hs_walls_near(p[0], p[2], walls, 96);
    n += hs_walls_near((p[0] + t[0]) * 0.5f, (p[2] + t[2]) * 0.5f, walls + n, 96);
    n += hs_walls_near(t[0], t[2], walls + n, 96);
    if (!n) return;
    const float y = p[1], w = kGuardHalfWidth;
    if (!pathBlocked(walls, n, p[0], p[2], t[0], t[2], y, w)) return;
    const float dx = t[0] - p[0], dz = t[2] - p[2];
    const float len = sqrtf(dx * dx + dz * dz);
    if (len < 1.0f) return;
    const float nx = -dz / len, nz = dx / len;
    float bestOff = 0.0f, bestAccel = 1e30f;
    bool found = false;
    for (int step = 1; step <= 28 && !found; ++step) {  // up to 14 m either side
        for (int sgn = -1; sgn <= 1; sgn += 2) {
            const float off = 0.5f * step * sgn, cx = t[0] + nx * off, cz = t[2] + nz * off;
            if (pathBlocked(walls, n, p[0], p[2], cx, cz, y, w)) continue;
            const float acc = neededAccel(car, p, cx, cz);
            if (acc <= kGuardMaxAccel) { bestOff = off; found = true; break; }
            if (acc < bestAccel) { bestAccel = acc; bestOff = off; }
        }
    }
    if (!found && bestAccel > 1e29f) return;
    t[0] += nx * bestOff;
    t[2] += nz * bestOff;
}
// at 0040C8DA: a car sliding more than 12 degrees gets at most this throttle
extern "C" void hs_ai_throttle(uint8_t *car) {
    if (g_trace < 0) { const char *e = getenv("AITRACE"); g_trace = e && *e ? atoi(e) : 0; }
    if (g_trace > 0) {
        const uint32_t tick = at<uint32_t>(kSimTick);
        const int ci = carIndex(car);
        if (ci >= 0 && tick % (uint32_t)g_trace == 0) {
            const float *v = (const float *)(car + 0x33C), *f = (const float *)(car + 0x37C);
            const float vv = sqrtf(v[0] * v[0] + v[2] * v[2]), ff = sqrtf(f[0] * f[0] + f[2] * f[2]);
            const float slip = vv > 1.0f && ff > 0.1f ? acosf(fminf(1.0f, fmaxf(-1.0f, (v[0] * f[0] + v[2] * f[2]) / (vv * ff)))) * 57.29578f : 0.0f;
            const TraceCar &t = g_tr[ci];
            fprintf(stderr, "[aitr] t=%u c=%d s=%d v=%.1f d60=%.1f idx=%d tab=%.1f in=%.1f out=%.1f tgt=%.1f thr=%d brk=%d st=%d slip=%.1f surf=%d ty=%d wet=%d dmg=%.1f ea0=%.3f cls=%d diff=%d\n", tick, ci,
                    (int)*(const int16_t *)(car + 8), vv * 3.6f, *(const float *)(car + 0xD60) * 3.6f, t.idx, t.table * 3.6f, t.in * 3.6f, t.out * 3.6f,
                    *(const float *)(car + 0xEB8) * 3.6f, car[0xD9C], car[0xD9D], *(const int *)(car + 0xDA0), slip,
                    *(const int *)(car + 0x464), at<int>(*(const uint32_t *)(car + 0x760) + 0x1C0), at<int>(0x00606AE0),
                    (*(const float *)(car + 0x4E4) + *(const float *)(car + 0x4EC)) * 0.5f,
                    *(const float *)(car + 0xEA0), *(const int *)(car + 0xE9C), at<int>(0x006573F4));
            static uint32_t seen[CARS_MAX];
            const uint32_t drv = *(const uint32_t *)(car + 0x558);
            if (drv && seen[ci] != drv) {
                seen[ci] = drv;
                const float *k = &at<float>(drv + 0x154);
                fprintf(stderr, "[aitr] car %d ais '%.31s' driver %08x skill base %.3f %.3f %.3f spread %.3f %.3f %.3f (+150 %.3f +160 %.3f +170 %.3f)\n", ci,
                        (const char *)(g_m + kRaceSetup + ci * 0x580 + 0x2A8), drv, k[0], k[1], k[2], k[4], k[5], k[6], k[-1], k[3], k[7]);
            }
        }
    }
    if (!g_converted) return;
    if (g_endu.kb > 0.0f && !*(const int *)(car + 0xB50) && enduActive(car) && carIndex(car) >= 0 && g_farBinding[carIndex(car)]) {
        // LM1: brake along the braking curve (the stock gain would lag it by ~15 m/s)
        const float over = *(const float *)(car + 0xD60) - *(const float *)(car + 0xEB8);
        if (over > 0.0f) {
            const float b = over * g_endu.kb;
            const int brk = b >= 254.0f ? 254 : (int)b;
            if (brk > car[0xD9D]) car[0xD9D] = (uint8_t)brk;
            if (car[0xD9D]) car[0xD9C] = 0;
        }
    }
    const float *v = (const float *)(car + 0x33C), *f = (const float *)(car + 0x37C);
    const float vv = v[0] * v[0] + v[2] * v[2], ff = f[0] * f[0] + f[2] * f[2];
    if (vv < 69.4f || ff < 0.01f) return;
    const float d = v[0] * f[0] + v[2] * f[2];
    if (d > 0.0f && d * d >= kSlipCos2 * vv * ff) return;
    if (car[0xD9C] > kSlipThrottle) car[0xD9C] = (uint8_t)kSlipThrottle;
}
// at 0041041E, before the car's tick: 1 = respawn it now (the caller runs 0040F540(car, 1, 0), then hs_ai_stuck_done)
extern "C" int hs_ai_stuck(uint8_t *car) {
    const uint32_t gcar = guest(car);
    int idx = -1;
    for (int i = 0; i < CARS_MAX; ++i) if (at<uint32_t>(kCarTable + 4u * i) == gcar) { idx = i; break; }
    if (idx < 0) return 0;
    StuckState &st = g_stuck[idx];
    const uint32_t flags = *(const uint32_t *)(car + 0x52C);
    if (!(flags & 1) || (flags & 0xB0) || (flags & 4) || *(const int *)(car + 0xDAC) || *(const int *)(car + 0xB50) || at<int>(kDerby)) { st.car = 0; return 0; }
    const uint32_t tick = at<uint32_t>(kSimTick);
    const int slice = *(const int16_t *)(car + 8);
    if (st.car != gcar || tick < st.lastTick || tick > st.lastTick + 64) {     // a new race, a new car object, or a pause
        memset(&st, 0, sizeof st);
        st.lastResetSlice = -1000;
        st.car = gcar; st.lastTick = st.anchorTick = tick; st.lastSlice = slice;
        return 0;
    }
    const int n = sliceCount();
    int d = slice - st.lastSlice;
    if (n) { if (d > n / 2) d -= n; if (d < -n / 2) d += n; }
    const int rev = at<int>(kReverse);
    if (rev) d = -d;
    st.progress += d; st.lastSlice = slice; st.lastTick = tick;
    const float *pos = (const float *)(car + 0x330), *vel = (const float *)(car + 0x33C);
    if (!st.moved) {
        if ((vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]) * 3.6f * 3.6f > 20.0f * 20.0f) {
            st.moved = true; st.anchorTick = tick; st.anchorProgress = st.progress;
            memcpy(st.anchorPos, pos, sizeof st.anchorPos);
        }
        return 0;
    }
    const float ax = pos[0] - st.anchorPos[0], az = pos[2] - st.anchorPos[2];
    if (ax * ax + az * az > kStuckMetres * kStuckMetres) {
        st.anchorTick = tick; st.anchorProgress = st.progress;
        memcpy(st.anchorPos, pos, sizeof st.anchorPos);
        return 0;
    }
    if (tick - st.anchorTick < (uint32_t)(kStuckSeconds * 64.0f)) return 0;
    // Stuck again near the last reset within 20 s: the spot itself traps it, so move it 10, 20, 40, at most 80 slices on.
    int gap = slice - st.lastResetSlice;
    if (gap < 0) gap = -gap;
    if (n && gap > n / 2) gap = n - gap;
    st.repeats = (tick - st.lastResetTick < 20 * 64 && gap < 15) ? st.repeats + 1 : 0;
    const int ahead = st.repeats == 0 ? 0 : (st.repeats >= 4 ? 80 : 10 << (st.repeats - 1));
    int target = slice;
    if (ahead && n) {
        target = slice + (rev ? -ahead : ahead);
        target = ((target % n) + n) % n;
        *(int16_t *)(car + 8) = (int16_t)target;
    }
    static unsigned resets;
    if (++resets <= 50) fprintf(stderr, "[ai] stuck reset: car %d at slice %d -> respawn at %d\n", idx, slice, target);
    *(int *)(car + 0x540) = 0;      // 0040F540 does nothing while it counts
    st.lastResetSlice = slice;
    st.lastResetTick = tick;
    return 1;
}
extern "C" void hs_ai_stuck_done(uint8_t *car) {
    const uint32_t gcar = guest(car);
    for (int i = 0; i < CARS_MAX; ++i) if (at<uint32_t>(kCarTable + 4u * i) == gcar) {
        StuckState &st = g_stuck[i];
        st.lastSlice = *(const int16_t *)(car + 8);
        st.progress = st.anchorProgress;
        st.anchorTick = at<uint32_t>(kSimTick);
        memcpy(st.anchorPos, car + 0x330, sizeof st.anchorPos);
    }
}
