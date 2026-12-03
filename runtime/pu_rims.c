/* PARTS1 item 3 (user 2026-12-03, browser only): every rim of the game as a part for every car in the career's parts shop.
 * A rim is the 64x64 picture at (0, 0) of a car's "extint" page (file slot 3): tags whg (race), whf (menus), fag / faf (the
 * test drive) + the variant of texture class 13, so a car can only wear the pictures of its own file.  No file is changed:
 *  - nfs5.prt (0049C3A0, pu_wing.c calls pu_rims_parts) gets a record per rim: ids RIM_ID + i, triple (1, 13, RIM_VAR + i),
 *    the year the first car came with it (the shop's own check of +46h: a 1960 shop sells no 1997 rim).
 *  - the shop's list (00517D10) and the spares that fit a car (00517F70) are built from the car's part list: they get a copy of
 *    it with the rims behind.  Only the shop page's own call: the used cars' random tuning (004F8590) stays as it was.
 *  - 00439C60 (does this image go on the page?) knows no variant >= RIM_VAR: the first rim tag of the right mode is taken, and
 *    00444130 (pu_paint.c calls pu_rims_blit) draws the donor car's picture in its place.
 * The donor's pictures are read from its own .crp.  A rim whose donor file is missing is not sold.  PARTS_RIMS=0 turns it off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cpu.h"
#include "decls.h"
uint32_t gheap_alloc(int heap, uint32_t n, int zero);
int fileio_resolve_game(const char *win, char *out, size_t outsz);

#define RIM_ID    740u      /* part ids (the stock ones end at 731, 732 = the GT3 lid) */
#define RIM_VAR   100       /* texture class 13 variants (stock: 0..5) */
#define RIM_NAME  31000u    /* string ids: name; + 500 = the description */
#define CFG_RIM   (0x56Cu + 4u * 73u)     /* car data: config[60 + 13] */

/* the car file, its variant, the first year on a car, the stock part that sells the same picture (for the cars that list it) */
typedef struct { const char *file; int var; int year; uint16_t same[3]; const char *name, *desc; } Rim;
#include "pu_rims_table.h"
#define NRIMS ((int)(sizeof RIMS / sizeof *RIMS))

static int rims_on(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_RIMS"); v = !(e && *e == '0'); } return v; }
static int rims_log(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_LOG"); v = e && *e == '1'; } return v; }
static int g_sold[64];       /* the record is in the table */

static int donor_path(int i, char *out, size_t n){
    char win[64]; snprintf(win, sizeof win, "GameData/CarModel/%s.crp", RIMS[i].file);
    return fileio_resolve_game(win, out, n);
}

/* ---- names ---- */
uint32_t pu_rims_string(uint32_t id){
    static uint32_t t[2][64];
    if (id < RIM_NAME || id >= RIM_NAME + 1000u) return 0;
    const int d = id >= RIM_NAME + 500u, i = (int)((id - RIM_NAME) % 500u);
    if (i >= NRIMS || !g_sold[i]) return 0;
    if (!t[d][i]){
        const char *s = d ? RIMS[i].desc : RIMS[i].name;
        const uint32_t n = (uint32_t)strlen(s) + 1;
        t[d][i] = gheap_alloc(1, n, 1); memcpy(g_mem + t[d][i], s, n);
    }
    return t[d][i];
}

/* ---- the part records: how many there will be, and the writer (rec = room for that many; tmpl = a stock rim, 706) ---- */
int pu_rims_count(void){
    int n = 0;
    char p[1024];
    for (int i = 0; i < NRIMS; i++) n += g_sold[i] = rims_on() && donor_path(i, p, sizeof p);
    return n;
}
void pu_rims_names(uint32_t base, uint32_t count){      /* the stock rims: the same names, and no rim before its year */
    for (uint32_t k = 0; k < count; k++) for (int i = 0; i < NRIMS; i++) for (int j = 0; j < 3; j++)
        if (g_sold[i] && RIMS[i].same[j] && RIMS[i].same[j] == MR16(base + k * 0x168u)){
            MR16(base + k * 0x168u + 4) = (uint16_t)(RIM_NAME + (uint32_t)i);
            if (MR16(base + k * 0x168u + 0x46) < RIMS[i].year) MR16(base + k * 0x168u + 0x46) = (uint16_t)RIMS[i].year;
        }
}
void pu_rims_write(uint32_t rec, uint32_t tmpl){
    int n = 0;
    for (int i = 0; i < NRIMS; i++){
        if (!g_sold[i]) continue;
        const uint32_t r = rec + (uint32_t)n++ * 0x168u;
        memcpy(g_mem + r, g_mem + tmpl, 0x168u);
        MR16(r) = (uint16_t)(RIM_ID + (uint32_t)i);
        MR16(r + 4) = (uint16_t)(RIM_NAME + (uint32_t)i);
        memset(g_mem + r + 8, 0, 0x1E); memcpy(g_mem + r + 8, "Rims", 4);
        MR16(r + 0x46) = (uint16_t)RIMS[i].year;
        MR16(r + 0x5C) = RIMS[i].year < 1970 ? 250 : RIMS[i].year < 1985 ? 700 : RIMS[i].year < 1994 ? 1000 : 2000;
        MR16(r + 0x8C) = 1;
        MR16(r + 0x8E) = 1; MR16(r + 0x90) = 13; MR16(r + 0x92) = (uint16_t)(RIM_VAR + i);
    }
    fprintf(stderr, "[rims] %d rims for sale\n", n);
}

/* ---- the lists ---- */
/* A stand-in for a car with its part list (count +332h, ids +334h) and the rims behind it; 0 = none needed */
static uint32_t with_rims(uint32_t inst){
    static uint32_t fake;
    if (!rims_on() || !inst) return 0;
    const int n = (int16_t)MR16(inst + 0x332);
    if (n < 0 || n > 70) return 0;
    if (!fake) fake = gheap_alloc(1, 0x334u + 2u * 160u, 1);
    if (!fake) return 0;
    memcpy(g_mem + fake, g_mem + inst, 0x334u + 2u * (uint32_t)n);
    int k = n;
    for (int i = 0; i < NRIMS; i++){
        int have = !g_sold[i];
        for (int j = 0; j < n && !have; j++){
            const uint16_t id = MR16(inst + 0x334 + 2u * (uint32_t)j);
            for (int s = 0; s < 3; s++) have |= RIMS[i].same[s] && RIMS[i].same[s] == id;      /* sold as a stock part already */
        }
        if (!have) MR16(fake + 0x334 + 2u * (uint32_t)k++) = (uint16_t)(RIM_ID + (uint32_t)i);
    }
    MR16(fake + 0x332) = (uint16_t)k;
    return fake;
}
void sub_00517d10_orig(CPU *); void sub_00517f70_orig(CPU *);
/* 00517D10(list, car, year): the parts for sale; from the shop page (005153A0) only */
void sub_00517d10(CPU *restrict c){
    const uint32_t ret = MR32(c->esp);
    if (ret >= 0x005153A0u && ret < 0x00515440u){ const uint32_t f = with_rims(MR32(c->esp + 8)); if (f) MR32(c->esp + 8) = f; }
    sub_00517d10_orig(c);
}
/* 00517F70(list, car): the spare parts that fit a car (the car setup page) */
void sub_00517f70(CPU *restrict c){
    const uint32_t f = with_rims(MR32(c->esp + 8));
    if (f) MR32(c->esp + 8) = f;
    const uint32_t list = MR32(c->esp + 4), sp = MR32(0x69A0EC);
    sub_00517f70_orig(c);
    if (rims_log()){
        fprintf(stderr, "[rims] spares:");
        for (uint32_t p = sp ? MR32(sp) : 0, e = sp ? MR32(sp + 4) : 0; p < e; p += 4) fprintf(stderr, " %u", MR16(MR32(p)));
        fprintf(stderr, " -> %u fit, stand-in %d parts\n", (MR32(list + 4) - MR32(list)) / 4, f ? (int16_t)MR16(f + 0x332) : -1);
    }
}

/* ---- the pictures ---- */
static uint32_t u32(const uint8_t *p){ return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
/* EA RefPack (10 FB); a file that is not packed is returned as it is.  malloc'ed. */
static uint8_t *unpack(uint8_t *b, size_t n, size_t *out_n){
    if (n < 8 || b[1] != 0xFB || (b[0] & 0x3E) != 0x10){ *out_n = n; return b; }
    const int wide = b[0] & 0x80 ? 4 : 3;
    size_t p = 2; if (b[0] & 1) p += (size_t)wide;
    size_t size = 0; for (int i = 0; i < wide; i++) size = size << 8 | b[p++];
    uint8_t *o = size && size < (64u << 20) ? malloc(size) : NULL;
    size_t q = 0;
    while (o && p < n){
        const uint8_t a = b[p];
        size_t lit, len = 0, off = 0;
        if (!(a & 0x80)){ if (p + 2 > n) break; lit = a & 3; len = (size_t)((a & 0x1C) >> 2) + 3; off = ((size_t)(a & 0x60) << 3 | b[p + 1]) + 1; p += 2; }
        else if (!(a & 0x40)){ if (p + 3 > n) break; lit = b[p + 1] >> 6; len = (size_t)(a & 0x3F) + 4; off = ((size_t)(b[p + 1] & 0x3F) << 8 | b[p + 2]) + 1; p += 3; }
        else if (!(a & 0x20)){ if (p + 4 > n) break; lit = a & 3; len = ((size_t)(a & 0x0C) << 6 | b[p + 3]) + 5; off = ((size_t)(a & 0x10) << 12 | (size_t)b[p + 1] << 8 | b[p + 2]) + 1; p += 4; }
        else if (a < 0xFC){ lit = ((size_t)(a & 0x1F) << 2) + 4; p += 1; }
        else { lit = a & 3; p += 1; if (p + lit <= n && q + lit <= size) memcpy(o + q, b + p, lit); q += lit; break; }
        if (p + lit > n || q + lit + len > size || (len && off > q + lit)){ free(o); o = NULL; break; }
        memcpy(o + q, b + p, lit); p += lit; q += lit;
        for (size_t i = 0; i < len; i++, q++) o[q] = o[q - off];
    }
    if (o && q < size){ free(o); o = NULL; }
    free(b);
    *out_n = o ? size : 0;
    return o;
}
static const char *const MODE[4] = { "whg", "whf", "fag", "faf" };
static uint32_t g_img[64][4];      /* guest copies of the donors' pictures, with what follows them (the palette) */
static int g_loaded[64];
static void load_donor(int i){
    if (g_loaded[i]) return;
    g_loaded[i] = 1;
    char path[1024];
    FILE *f = donor_path(i, path, sizeof path) ? fopen(path, "rb") : NULL;
    if (!f){ fprintf(stderr, "[rims] %s.crp: not found\n", RIMS[i].file); return; }
    fseek(f, 0, SEEK_END); const long len = ftell(f); fseek(f, 0, SEEK_SET);
    uint8_t *b = len > 0 && len < (32 << 20) ? malloc((size_t)len) : NULL;
    size_t n = b ? fread(b, 1, (size_t)len, f) : 0;
    fclose(f);
    if (b) b = unpack(b, n, &n);
    if (!b || n < 16){ free(b); fprintf(stderr, "[rims] %s.crp: not read\n", RIMS[i].file); return; }
    /* the "sf" misc entry of file slot 3 */
    const size_t na = u32(b + 4) >> 5, nm = u32(b + 8), tab = (size_t)u32(b + 12) * 16 + na * 16;
    size_t sh = 0;
    for (size_t k = 0; k < nm && tab + k * 16 + 16 <= n && !sh; k++){
        const uint8_t *r = b + tab + k * 16;
        const int64_t at = (int64_t)(tab + k * 16) + (int32_t)u32(r + 12);
        if (r[3] == 's' && r[2] == 'f' && (r[0] | r[1] << 8) == 2 && at > 0 && (size_t)at + 16 < n && !memcmp(b + at, "SHPI", 4)) sh = (size_t)at;
    }
    int got = 0;
    if (sh){
        const size_t total = u32(b + sh + 4), cnt = u32(b + sh + 8);
        for (size_t k = 0; k < cnt && k < 256 && sh + 24 + k * 8 <= n; k++){
            const uint8_t *d = b + sh + 16 + k * 8;
            int mode = -1;
            for (int t = 0; t < 4; t++) if (!memcmp(d, MODE[t], 3)) mode = t;
            const char v = RIMS[i].var ? (char)('0' + RIMS[i].var) : ' ';
            if (mode < 0 || ((char)d[3] != v && !(v == ' ' && !d[3]))) continue;
            const size_t off = u32(d + 4);
            size_t end = total;        /* up to the next picture: its palette goes along */
            for (size_t j = 0; j < cnt && j < 256; j++){ const size_t o = u32(b + sh + 16 + j * 8 + 4); if (o > off && o < end) end = o; }
            if (end <= off + 16 || sh + end > n || end - off > 65536) continue;
            if ((b[sh + off + 4] | b[sh + off + 5] << 8) != 64 || (b[sh + off + 6] | b[sh + off + 7] << 8) != 64) continue;
            uint32_t g = gheap_alloc(1, (uint32_t)(end - off) + 32u, 1);
            if (!g) continue;
            g = ((g + 15u) & ~15u) + (uint32_t)(off & 15u);
            memcpy(g_mem + g, b + sh + off, end - off);
            g_img[i][mode] = g; got |= 1 << mode;       /* a tag twice: the last one, as on the page */
        }
    }
    free(b);
    for (int t = 0; t < 4; t++) if (!g_img[i][t]) g_img[i][t] = g_img[i][t ^ 2] ? g_img[i][t ^ 2] : g_img[i][t ^ 1];
    fprintf(stderr, "[rims] %s variant %d: pictures %x\n", RIMS[i].file, RIMS[i].var, got);
}

static int g_want = -1, g_mode, g_taken;       /* the rim of the picture about to be drawn; taken = this page has its rim */
void pu_rims_page(void){ g_want = -1; g_taken = 0; }      /* 00443F60 starts a page (pu_paint.c) */

void sub_00439c60_orig(CPU *);
/* 00439C60(file, tag), ecx = the car's pages (+F4h the car data): does the image go on the page?  ret 8 */
void sub_00439c60(CPU *restrict c){
    const uint32_t self = c->ecx, car = MR32(self + 0xF4), file = MR32(c->esp + 4), tag = MR32(c->esp + 8);
    g_want = -1;
    const int rim = rims_on() && car && file == 2 ? (int32_t)MR32(car + CFG_RIM) - RIM_VAR : -1;
    int mode = -1;
    if (rim >= 0 && rim < NRIMS) for (int t = 0; t < 4; t++) if (tag % 0x1000000u == ((uint32_t)(uint8_t)MODE[t][0] | (uint32_t)(uint8_t)MODE[t][1] << 8 | (uint32_t)(uint8_t)MODE[t][2] << 16)) mode = t;
    if (mode < 0){ sub_00439c60_orig(c); return; }
    const uint32_t esp = c->esp, keep = MR32(car + CFG_RIM), ret = MR32(esp);
    for (int v = 0; v < 6; v++){        /* the tag's own variant: the rest of the rule (menu / race / test drive) decides */
        c->esp = esp; c->ecx = self;
        MR32(esp) = ret; MR32(esp + 4) = file; MR32(esp + 8) = tag;        /* the callee uses its arguments as scratch */
        MR32(car + CFG_RIM) = (uint32_t)v;
        sub_00439c60_orig(c);
        if (c->eax & 0xFF) break;
    }
    MR32(car + CFG_RIM) = keep;
    if (!(c->eax & 0xFF)) return;
    if (g_taken){ c->eax &= ~0xFFu; return; }            /* one rim a page */
    g_taken = 1; g_want = rim; g_mode = mode;
}
/* before 00444130 (page, image, ...): the donor's picture in the place of the car's own */
void pu_rims_blit(CPU *c){
    const int rim = g_want;
    g_want = -1;
    if (rims_log() && MR16(MR32(c->esp + 8) + 4) == 64 && MR16(MR32(c->esp + 8) + 6) == 64){
        const uint32_t b = MR32(c->esp + 20);
        fprintf(stderr, "[rims] 64x64 tint %x bands", MR32(c->esp + 12) & 0xFF);
        for (int i = 0; i < 18; i++) fprintf(stderr, " %06x", MR32(b + 4u * (uint32_t)i) & 0xFFFFFF);
        fprintf(stderr, "\n");
    }
    if (rim < 0) return;
    const uint32_t image = MR32(c->esp + 8);
    if (MR16(image + 4) != 64 || MR16(image + 6) != 64) return;
    load_donor(rim);
    const uint32_t g = g_img[rim][g_mode];
    if (!g) return;
    MR32(g + 0xC) = MR32(image + 0xC);          /* the place on the page */
    MR32(c->esp + 8) = g;
    if (rims_log()) fprintf(stderr, "[rims] %s drawn (%s)\n", RIMS[rim].name, MODE[g_mode]);
}
