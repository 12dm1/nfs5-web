/* PARTS1 item 2 (user 2026-12-03, browser only): the 996 GT3 engine lid with its fixed wing as a part for the 996
 * Carrera / Turbo, as the 993 has its GT2 wing.  No car file is changed (the no-CRP-edits rule): when the game loads
 * 996.crp, the GT3's lid article is copied out of gt3.crp (an EA add-on car: without it nothing happens) into the 996's
 * archive in memory, as class 16 (the engine lid) variant 3 (1 is in the stock Turbo's style, 2 in f996.tpg's), before the game fixes the archive's pointers.
 *
 *  - Both cars share the lid's frame (same Light2, DecalTrunk, wheels, body boxes) and the lid's UVs fall in the 'top'
 *    image, byte-equal in both; the GT3's materials 2 / 11 are byte-equal to the 996's 4 / 16 (mapped by content).
 *  - 0059F8F0(path, flag): the file object (ecx) reads a file whole (RefPack unpacked): +4 the buffer (VirtualAlloc,
 *    0059ED40 / 0059ED90), +0Ch its size; 0059FB90 fixes the archive's offsets later (005AF040), so the archive is still
 *    the file's bytes when 0059F8F0 returns.  The new archive is laid out as the stock ones (_mod/tools/car/car_crp.py
 *    Crp.write: tables, then the parts by type byte in 4 KB sections, misc, names).
 *  - The part itself (nfs5.prt record + the 996s' part lists) is in pu_parts.c.
 * PARTS_WING=0 turns it off. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "cpu.h"
#include "decls.h"

uint32_t pu_guest_call(CPU *c, uint32_t fn, uint32_t ecx, const uint32_t *args, int n);
uint32_t gheap_alloc(int heap, uint32_t n, int zero);
int fileio_resolve_game(const char *win, char *out, size_t outsz);

#define WING_VAR 3      /* the lid's variant in class 16 */
static int wing_on(void){ static int v = -1; if (v < 0){ const char *e = getenv("PARTS_WING"); v = !(e && *e == '0'); } return v; }

/* ---- an archive in host memory ---- */
typedef struct { uint8_t ident[4]; uint8_t tb; uint32_t count, len; uint8_t *data; } CPart;
typedef struct { uint32_t flags; int n; CPart *parts; } CArt;
typedef struct { uint8_t magic[4]; uint32_t hflags; int na, nm; CArt *arts; CPart *misc; } CCrp;

static uint32_t rd32(const uint8_t *p){ uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, uint32_t v){ memcpy(p, &v, 4); }
static uint32_t key_of(const CPart *p){ return rd32(p->ident); }
static int is_name(const CPart *p){ return !memcmp(p->ident, "emaN", 4); }
static int is_base(const CPart *p){ return !memcmp(p->ident, "esaB", 4); }
static int tag2(const CPart *p, const char *t){ return p->ident[3] == (uint8_t)t[0] && p->ident[2] == (uint8_t)t[1]; }
static unsigned info_of(const CPart *p){ return (unsigned)p->ident[0] | (unsigned)p->ident[1] << 8; }

static int read_row(const uint8_t *b, uint32_t size, uint32_t e, CPart *p){
    if (e + 16 > size) return 0;
    memcpy(p->ident, b + e, 4);
    p->tb = b[e + 4];
    p->len = (uint32_t)b[e + 5] | (uint32_t)b[e + 6] << 8 | (uint32_t)b[e + 7] << 16;
    p->count = rd32(b + e + 8);
    const int32_t off = (int32_t)rd32(b + e + 12);
    const int64_t d = (p->tb & 2) ? (int64_t)e + off : (int64_t)(uint32_t)off;
    if (d < 0 || d + p->len > size) return 0;
    p->data = malloc(p->len ? p->len : 1);
    memcpy(p->data, b + d, p->len);
    return 1;
}
static void crp_free(CCrp *c){
    for (int i = 0; i < c->na; i++){ for (int j = 0; j < c->arts[i].n; j++) free(c->arts[i].parts[j].data); free(c->arts[i].parts); }
    for (int k = 0; k < c->nm; k++) free(c->misc[k].data);
    free(c->arts); free(c->misc); memset(c, 0, sizeof *c);
}
static int crp_read(const uint8_t *b, uint32_t size, CCrp *c){
    memset(c, 0, sizeof *c);
    if (size < 16) return 0;
    memcpy(c->magic, b, 4);
    const uint32_t hinfo = rd32(b + 4);
    c->na = (int)(hinfo >> 5); c->hflags = hinfo & 31; c->nm = (int)rd32(b + 8);
    const uint32_t at = rd32(b + 12) * 16;
    if (c->na <= 0 || c->na > 4096 || c->nm < 0 || c->nm > 4096 || at + (uint32_t)(c->na + c->nm) * 16 > size) return 0;
    c->arts = calloc((size_t)c->na + 1, sizeof *c->arts);
    c->misc = calloc((size_t)c->nm + 1, sizeof *c->misc);
    for (int i = 0; i < c->na; i++){
        const uint32_t e = at + (uint32_t)i * 16;
        CArt *a = &c->arts[i];
        a->flags = rd32(b + e + 4); a->n = (int)rd32(b + e + 8);
        const int64_t t = (int64_t)e + (int64_t)(int32_t)rd32(b + e + 12) * 16;
        if (a->n < 0 || a->n > 512 || t < 0){ crp_free(c); return 0; }
        a->parts = calloc((size_t)a->n + 1, sizeof *a->parts);
        for (int j = 0; j < a->n; j++) if (!read_row(b, size, (uint32_t)t + (uint32_t)j * 16, &a->parts[j])){ a->n = j; crp_free(c); return 0; }
    }
    const uint32_t mt = at + (uint32_t)c->na * 16;
    for (int k = 0; k < c->nm; k++) if (!read_row(b, size, mt + (uint32_t)k * 16, &c->misc[k])){ c->nm = k; crp_free(c); return 0; }
    return 1;
}
static void sort_parts(CPart *p, int n){    /* stable, by the ident as a uint32 (the game's binary search, 0043C7D0) */
    for (int i = 1; i < n; i++){ CPart x = p[i]; int j = i - 1; while (j >= 0 && key_of(&p[j]) > key_of(&x)){ p[j + 1] = p[j]; j--; } p[j + 1] = x; }
}
#define A16(n) (((n) + 15u) & ~15u)
#define A4K(n) (((n) + 4095u) & ~4095u)
/* car_crp.py Crp.write */
static uint8_t *crp_write(CCrp *c, uint32_t *out_size){
    for (int i = 0; i < c->na; i++) sort_parts(c->arts[i].parts, c->arts[i].n);
    sort_parts(c->misc, c->nm);
    const uint32_t art_tab = 16, misc_tab = art_tab + (uint32_t)c->na * 16;
    uint32_t cur = misc_tab + (uint32_t)c->nm * 16;
    uint32_t *ptab = calloc((size_t)c->na + 1, 4);
    for (int i = 0; i < c->na; i++){ ptab[i] = cur; cur += (uint32_t)c->arts[i].n * 16; }
    cur = A4K(cur);
    int total = 0; for (int i = 0; i < c->na; i++) total += c->arts[i].n;
    uint32_t **where = calloc((size_t)c->na + 1, sizeof *where);
    for (int i = 0; i < c->na; i++) where[i] = calloc((size_t)c->arts[i].n + 1, 4);
    uint32_t *mwhere = calloc((size_t)c->nm + 1, 4);
    /* the type bytes in use, ascending */
    uint8_t seen[256] = {0};
    for (int i = 0; i < c->na; i++) for (int j = 0; j < c->arts[i].n; j++) if (!is_name(&c->arts[i].parts[j])) seen[c->arts[i].parts[j].tb] = 1;
    for (int tb = 0; tb < 256; tb++){
        if (!seen[tb]) continue;
        cur = A4K(cur);
        for (int i = 0; i < c->na; i++) for (int j = 0; j < c->arts[i].n; j++){
            const CPart *p = &c->arts[i].parts[j];
            if (p->tb == tb && !is_name(p)){ where[i][j] = cur; cur = A16(cur + p->len); }
        }
    }
    cur = A4K(cur);
    for (int k = 0; k < c->nm; k++){ mwhere[k] = cur; cur = A16(cur + c->misc[k].len); }
    for (int i = 0; i < c->na; i++) for (int j = 0; j < c->arts[i].n; j++)
        if (is_name(&c->arts[i].parts[j])){ where[i][j] = cur; cur = A16(cur + c->arts[i].parts[j].len); }
    const uint32_t size = A4K(cur);
    uint8_t *out = calloc(size, 1);
    memcpy(out, c->magic, 4); wr32(out + 4, (uint32_t)c->na << 5 | c->hflags); wr32(out + 8, (uint32_t)c->nm); wr32(out + 12, art_tab / 16);
    #define PUT_ROW(e, p, d) do { memcpy(out + (e), (p)->ident, 4); out[(e) + 4] = (p)->tb; \
        out[(e) + 5] = (uint8_t)(p)->len; out[(e) + 6] = (uint8_t)((p)->len >> 8); out[(e) + 7] = (uint8_t)((p)->len >> 16); \
        wr32(out + (e) + 8, (p)->count); wr32(out + (e) + 12, ((p)->tb & 2) ? (uint32_t)((d) - (e)) : (d)); \
        memcpy(out + (d), (p)->data, (p)->len); } while (0)
    for (int i = 0; i < c->na; i++){
        const uint32_t e = art_tab + (uint32_t)i * 16;
        memcpy(out + e, "itrA", 4); wr32(out + e + 4, c->arts[i].flags); wr32(out + e + 8, (uint32_t)c->arts[i].n);
        wr32(out + e + 12, (ptab[i] - e) / 16);
        for (int j = 0; j < c->arts[i].n; j++) PUT_ROW(ptab[i] + (uint32_t)j * 16, &c->arts[i].parts[j], where[i][j]);
    }
    for (int k = 0; k < c->nm; k++) PUT_ROW(misc_tab + (uint32_t)k * 16, &c->misc[k], mwhere[k]);
    #undef PUT_ROW
    for (int i = 0; i < c->na; i++) free(where[i]);
    free(where); free(mwhere); free(ptab);
    (void)total;
    *out_size = size;
    return out;
}

static const CPart *find_part(const CArt *a, int (*pred)(const CPart *)){ for (int j = 0; j < a->n; j++) if (pred(&a->parts[j])) return &a->parts[j]; return NULL; }
static int art_class(const CArt *a, int *cls, int *var){
    const CPart *b = find_part(a, is_base);
    if (!b || b->len < 0x47) return 0;
    *cls = b->data[0x44]; *var = b->data[0x45]; return 1;
}
static int art_named(const CArt *a, const char *name){
    const CPart *n = find_part(a, is_name);
    return n && n->len > strlen(name) && !strncmp((const char *)n->data, name, strlen(name) + 1);
}
static void part_copy(CPart *d, const CPart *s){ *d = *s; d->data = malloc(s->len ? s->len : 1); memcpy(d->data, s->data, s->len); }

/* Copies the donor's article <name> (class cls, variant 0) into c as variant <var>, its materials mapped by content.
 * Returns 0 when it cannot (nothing changed). */
static int transplant(CCrp *c, const CCrp *donor, const char *name, int cls, int var, const char *new_name){
    for (int i = 0; i < c->na; i++){ int k, v; if (art_class(&c->arts[i], &k, &v) && k == cls && v == var) return 0; }    /* done already */
    const CArt *src = NULL;
    for (int i = 0; i < donor->na && !src; i++){ int k, v; if (art_named(&donor->arts[i], name) && art_class(&donor->arts[i], &k, &v) && k == cls && v == 0) src = &donor->arts[i]; }
    if (!src) return 0;
    int map[256]; for (int m = 0; m < 256; m++) map[m] = -1;
    for (int j = 0; j < src->n; j++){
        const CPart *p = &src->parts[j];
        if (!tag2(p, "pr") || p->len < 6) continue;
        int16_t mt; memcpy(&mt, p->data + 4, 2);
        if (mt < 0 || mt > 255 || map[mt] >= 0) continue;
        const CPart *dm = NULL;
        for (int k = 0; k < donor->nm && !dm; k++) if (tag2(&donor->misc[k], "mt") && (int)info_of(&donor->misc[k]) == mt) dm = &donor->misc[k];
        if (!dm) return 0;
        for (int k = 0; k < c->nm && map[mt] < 0; k++)
            if (tag2(&c->misc[k], "mt") && c->misc[k].len == dm->len && !memcmp(c->misc[k].data, dm->data, dm->len)) map[mt] = (int)info_of(&c->misc[k]);
        if (map[mt] < 0){ fprintf(stderr, "[wing] no material like the donor's %d\n", mt); return 0; }
    }
    CArt *na = realloc(c->arts, ((size_t)c->na + 1) * sizeof *c->arts);
    if (!na) return 0;
    c->arts = na;
    CArt *a = &c->arts[c->na];
    a->flags = src->flags; a->n = src->n; a->parts = calloc((size_t)src->n + 1, sizeof *a->parts);
    for (int j = 0; j < src->n; j++){
        CPart *p = &a->parts[j];
        part_copy(p, &src->parts[j]);
        if (tag2(p, "pr") && p->len >= 6){ int16_t mt; memcpy(&mt, p->data + 4, 2); if (mt >= 0 && mt < 256 && map[mt] >= 0){ mt = (int16_t)map[mt]; memcpy(p->data + 4, &mt, 2); } }
        if (is_base(p)) p->data[0x45] = (uint8_t)var;
        if (is_name(p)){ free(p->data); p->len = (uint32_t)strlen(new_name) + 1; p->data = malloc(p->len); memcpy(p->data, new_name, p->len); }
    }
    c->na++;
    return 1;
}

/* ---- the game's file object ---- */
static int ends_with(const char *s, const char *tail){
    const size_t n = strlen(s), m = strlen(tail);
    return n >= m && !strcasecmp(s + n - m, tail) && (n == m || s[n - m - 1] == '\\' || s[n - m - 1] == '/');
}
void sub_0059f8f0_orig(CPU *);
void sub_0059f8f0(CPU *restrict c){
    const uint32_t self = c->ecx, gp = MR32(c->esp + 4);
    char path[300] = {0};
    if (gp) for (int i = 0; i < (int)sizeof path - 1 && g_mem[gp + i]; i++) path[i] = (char)g_mem[gp + i];
    sub_0059f8f0_orig(c);
    { void pu_night_file(const char *path, uint32_t self, int ok); pu_night_file(path, self, (int)(c->eax & 0xFF)); }   /* NIGHT1 (pu_night.c) */
    if (!(c->eax & 0xFF) || !wing_on() || !ends_with(path, "996.crp") || ends_with(path, "f996.crp")) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const uint32_t buf = MR32(self + 4), size = MR32(self + 0xC);
    /* the donor, read by the game itself into a file object of its own */
    char donor_path[300];
    snprintf(donor_path, sizeof donor_path, "%.*sgt3.crp", (int)(strlen(path) - 7), path);
    const uint32_t gpath = gheap_alloc(1, (uint32_t)strlen(donor_path) + 1, 1), fobj = gheap_alloc(1, 0x40, 1);
    memcpy(g_mem + gpath, donor_path, strlen(donor_path) + 1);
    const uint32_t args[2] = { gpath, 0 };
    const int got = (int)(pu_guest_call(c, 0x0059F8F0u, fobj, args, 2) & 0xFF);
    const uint32_t dbuf = MR32(fobj + 4), dsize = MR32(fobj + 0xC);
    fprintf(stderr, "[wing] %s: %08x+%u (fields %08x %08x %08x) donor %s: %d %08x+%u\n", path, buf, size, MR32(self), MR32(self + 8),
            MR32(self + 0x10), donor_path, got, dbuf, dsize);
    CCrp car, donor;
    if (got && buf && dbuf && crp_read(g_mem + buf, size, &car)){
        if (crp_read(g_mem + dbuf, dsize, &donor)){
            if (transplant(&car, &donor, "TrunkOut", 16, WING_VAR, "TrunkOut3")){
                uint32_t nsize = 0;
                uint8_t *nb = crp_write(&car, &nsize);
                const uint32_t sz = gheap_alloc(1, 4, 1);
                MR32(sz) = nsize;
                const uint32_t nbuf = pu_guest_call(c, 0x0059ED40u, 0, &sz, 1);     /* VirtualAlloc, as the file object's own */
                if (nbuf){
                    memcpy(g_mem + nbuf, nb, nsize);
                    pu_guest_call(c, 0x0059ED90u, 0, &buf, 1);
                    MR32(self + 4) = nbuf; MR32(self + 0xC) = nsize;
                    fprintf(stderr, "[wing] 996: GT3 lid added as class 16 variant 3 (%d articles, %u -> %u bytes)\n", car.na, size, nsize);
                }
                free(nb);
            } else fprintf(stderr, "[wing] 996: no GT3 lid taken\n");
            crp_free(&donor);
        }
        crp_free(&car);
    }
    if (dbuf) pu_guest_call(c, 0x0059ED90u, 0, &dbuf, 1);
    if (MR32(fobj)){ const uint32_t s = MR32(fobj); pu_guest_call(c, MR32(MR32(s)), s, (const uint32_t[]){ 1 }, 1); }    /* the stream's deleting destructor */
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}

/* ---- the part: an nfs5.prt record and the 996s' part lists ----
 * nfs5.prt (0049C3A0): records of 168h, the table at [00628F84] (its allocation [00628F88], 0059ECB0 / 0059ECD0), count
 * [00628F80].  The new record is the 993's GT2 lid (id 512) made a 996 part: id 732 (after the last, 731), family
 * "911 (996)", name string 5194 (an empty slot of FEStrings.csv; the description is name + 500 = 5694), triples
 * (0, 16, 3) the GT3 lid (0, 42, 0) no moving spoiler (SpoilerDown/Up) and (0, 6, 0) no SpoilerW: the Turbo's own lid, which fought with the new one.
 * nfs5.car (004F3A40): one allocation per record of 670h, the vector at [006919E8]; +330h the offered part ids
 * (uint16, room for 70; their count at +32Eh).  Every record that offers the 996 rims (706) offers the lid too. */
#define WING_ID    732u
#define WING_NAME  5194u
#define WING_DESC  5694u
#define PRT_N      0x00628F80u
#define PRT_P      0x00628F84u
#define PRT_ALLOC  0x00628F88u
static int g_wing_part;      /* the record is in the table */
int pu_wing_part(void){ return g_wing_part ? (int)WING_ID : 0; }      /* the lid's part id, 0: not in this version (pu_demo.c, pu_lastcar.c) */
uint32_t pu_rims_string(uint32_t id); int pu_rims_count(void); void pu_rims_names(uint32_t base, uint32_t count); void pu_rims_write(uint32_t rec, uint32_t tmpl);      /* pu_rims.c */

uint32_t pu_wing_string(uint32_t id){
    static uint32_t t[2];
    static const char *const text[2] = { "GT3 Engine Lid",
        "The engine lid of the 911 GT3 with its fixed rear wing, for the 911 (996). It replaces the retractable spoiler for more rear down-force at speed." };
    const uint32_t rim = pu_rims_string(id);
    if (rim) return rim;
    if (!g_wing_part || (id != WING_NAME && id != WING_DESC)) return 0;
    const int k = id == WING_DESC;
    if (!t[k]){ const uint32_t n = (uint32_t)strlen(text[k]) + 1; t[k] = gheap_alloc(1, n, 1); memcpy(g_mem + t[k], text[k], n); }
    return t[k];
}

void sub_0049c3a0_orig(CPU *);
static void add_lid(CPU *c){
    g_wing_part = 0;
    char host[1024];
    if (!wing_on() || !fileio_resolve_game("GameData/CarModel/gt3.crp", host, sizeof host)) return;   /* no GT3, no lid */
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const uint32_t n = MR32(PRT_N), base = MR32(PRT_P);
    uint32_t tmpl = 0;
    for (uint32_t i = 0; base && i < n && i < 4096; i++){
        const uint32_t r = base + i * 0x168u;
        if (MR16(r) == WING_ID){ g_wing_part = 1; break; }             /* there already */
        if (MR16(r) == 512u) tmpl = r;
    }
    if (!g_wing_part && tmpl){
        const uint32_t args[3] = { (n + 1) * 0x168u, 1, 0x005D0C40u };
        const uint32_t nb = pu_guest_call(c, 0x0059ECB0u, 0, args, 3);    /* the loader's own allocation */
        if (nb){
            memcpy(g_mem + nb, g_mem + base, n * 0x168u);
            const uint32_t r = nb + n * 0x168u;
            memcpy(g_mem + r, g_mem + tmpl, 0x168u);
            MR16(r) = (uint16_t)WING_ID;
            MR16(r + 4) = (uint16_t)WING_NAME;
            memset(g_mem + r + 8, 0, 0x1E); memcpy(g_mem + r + 8, "911 (996)", 9);
            MR16(r + 0x46) = 1999;                                          /* the year it came (the GT2 lid: 1996) */
            MRF32(r + 0x54) = 9.0f; MRF32(r + 0xC4) = 20.0f;                /* weight, rear downforce (user 2026-12-03; the GT2 lid: 25, 30) */
            MR16(r + 0x5C) = 2700;                                          /* price (the GT2 lid 2400) */
            MR16(r + 0x8C) = 3;
            const int16_t tr[9] = { 0, 16, WING_VAR, 0, 42, 0, 0, 6, 0 };
            memcpy(g_mem + r + 0x8E, tr, sizeof tr);
            const uint32_t old = MR32(PRT_ALLOC);
            MR32(PRT_ALLOC) = nb; MR32(PRT_P) = nb; MR32(PRT_N) = n + 1;
            if (old) pu_guest_call(c, 0x0059ECD0u, 0, &old, 1);
            g_wing_part = 1;
            fprintf(stderr, "[wing] nfs5.prt: part %u '911 (996) GT3 Engine Lid' added (%u records)\n", WING_ID, n + 1);
        }
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
/* PARTS1 item 3: a record per rim (pu_rims.c), after the others; the template is a stock rim (706) */
static void add_rims(CPU *c){
    const uint32_t n = MR32(PRT_N), base = MR32(PRT_P);
    uint32_t tmpl = 0;
    for (uint32_t i = 0; base && i < n && i < 4096; i++){
        const uint32_t r = base + i * 0x168u;
        if (MR16(r) >= 740u && MR16(r) < 800u) return;               /* there already */
        if (MR16(r) == 706u) tmpl = r;
    }
    const int k = tmpl ? pu_rims_count() : 0;
    if (!k) return;
    const uint32_t eax = c->eax, ecx = c->ecx, edx = c->edx, eip = c->eip;
    const uint32_t args[3] = { (n + (uint32_t)k) * 0x168u, 1, 0x005D0C40u };
    const uint32_t nb = pu_guest_call(c, 0x0059ECB0u, 0, args, 3);
    if (nb){
        memcpy(g_mem + nb, g_mem + base, n * 0x168u);
        pu_rims_names(nb, n);
        pu_rims_write(nb + n * 0x168u, nb + (tmpl - base));
        const uint32_t old = MR32(PRT_ALLOC);
        MR32(PRT_ALLOC) = nb; MR32(PRT_P) = nb; MR32(PRT_N) = n + (uint32_t)k;
        if (old) pu_guest_call(c, 0x0059ECD0u, 0, &old, 1);
    }
    c->eax = eax; c->ecx = ecx; c->edx = edx; c->eip = eip;
}
void sub_0049c3a0(CPU *restrict c){
    sub_0049c3a0_orig(c);
    add_lid(c);
    add_rims(c);
}
/* The nfs5.car records: [006919E8] -> a vector of record pointers (MSVC 6 layouts tried: first/last at +0 or +4);
 * returns the count, 0 when not loaded */
int pu_car_records(uint32_t *first, uint32_t *last){
    const uint32_t vs[2] = { MR32(0x006919E8u), 0x006919E8u };
    *first = *last = 0;
    for (uint32_t k = 0; k < 4; k++){       /* the right one: records whose part list starts with a part id */
        const uint32_t v = vs[k / 2];
        if (!v) continue;
        const uint32_t b = MR32(v + 4u * (k & 1)), e = MR32(v + 4u * (k & 1) + 4);
        if (!b || e <= b || e - b > 4096u || (e - b) % 4) continue;
        const uint32_t r = MR32(b);
        if (!r || MR16(r + 0x330) == 0 || MR16(r + 0x330) > 2000) continue;
        *first = b; *last = e;
        return (int)((e - b) / 4);
    }
    return 0;
}

static int offer_wing(uint32_t list){       /* list: the uint16 ids at +330h of a car record (or a copy of one), their count at +32Eh */
    int k = 0, rims = 0;
    for (; k < 70 && MR16(list + 2u * (uint32_t)k); k++){
        const uint16_t id = MR16(list + 2u * (uint32_t)k);
        if (id == WING_ID) return 0;
        if (id == 706u) rims = 1;
    }
    if (!rims || k >= 69) return 0;
    MR16(list - 2) = (uint16_t)(k + 1);                 /* the count in front of the list (+32Eh) */
    MR16(list + 2u * (uint32_t)k) = (uint16_t)WING_ID;
    MR16(list + 2u * (uint32_t)k + 2) = 0;
    return 1;
}
/* The player's cars ([00691DF8] -> a vector of them) keep a copy of their record at +4: the list at +334h.  Called before
 * the parts shop's page builds its list. */
void pu_wing_garage(void){
    const uint32_t v = MR32(0x00691DF8u), b = v ? MR32(v) : 0, e = v ? MR32(v + 4) : 0;
    if (!g_wing_part) return;
    for (uint32_t p = b; b && p < e && p < b + 4096u; p += 4){ const uint32_t car = MR32(p); if (car) offer_wing(car + 0x334u); }
}

void sub_004f3a40_orig(CPU *);
void sub_004f3a40(CPU *restrict c){
    sub_004f3a40_orig(c);
    if (!g_wing_part) return;
    uint32_t b, e;
    const int cars = pu_car_records(&b, &e);
    int n = 0;
    for (uint32_t p = b; cars > 0 && p < e; p += 4){ const uint32_t r = MR32(p); if (r) n += offer_wing(r + 0x330u); }
    fprintf(stderr, "[wing] nfs5.car: %d of %d records offer the GT3 lid\n", n, cars);
}

/* Test knob: PARTS_FORCE="16:1+42:0" (or ",") sets those geometry classes in every car's part override after 0049C4C0 (the
 * installed parts -> car_data+558h -> +32Ch, 120 dwords: class + type * 60), for a race look at a part without a career. */
void sub_0049c4c0_orig(CPU *);
void sub_0049c4c0(CPU *restrict c){
    const uint32_t car = MR32(c->esp + 4);
    sub_0049c4c0_orig(c);
    const char *pl = getenv("PARTS_LOG");
    if (pl && *pl == '1' && car && MR32(car + 0x558)){          /* the ids the race car was given (20 places) and the result */
        const uint32_t r = MR32(car + 0x558);
        fprintf(stderr, "[wing] race car %08x: parts", car);
        for (uint32_t i = 0; i < 20; i++) fprintf(stderr, " %d", (int32_t)MR32(r + 0x28 + 4 * i));
        fprintf(stderr, "; class 16 = %d, 42 = %d\n", (int32_t)MR32(r + 0x32C + 64), (int32_t)MR32(r + 0x32C + 168));
    }
    const char *f = getenv("PARTS_FORCE");
    if (!f || !*f || !car || !MR32(car + 0x558)) return;
    const uint32_t ov = MR32(car + 0x558) + 0x32C;
    for (const char *p = f; *p; ){
        int cls = -1, var = -1, used = 0;
        if (sscanf(p, "%d:%d%n", &cls, &var, &used) < 2 || used <= 0) break;
        if (cls >= 0 && cls < 60) MR32(ov + 4u * (uint32_t)cls) = (uint32_t)var;
        p += used; if (*p == ',' || *p == '+' || *p == ';') p++;
    }
    static int shown; if (shown++ < 4) fprintf(stderr, "[wing] PARTS_FORCE %s on car %08x\n", f, car);
}

/* 004EEDA0 (ecx = the car) writes a car into the race setup with its first 20 installed parts ([car+758h], in the order
 * they were installed): the race car has 20 places, the rest is silently lost.  A fully tuned 996 Turbo has 20, so the lid
 * (the 21st) never showed in a race.  With more than 20, the parts that do nothing (no look, no weight, no physics: the
 * "standard" engine and body) go to the end of the list.  It stays that way: the race writes wear back by index. */
static int does_nothing(uint32_t p){
    if ((int16_t)MR16(p + 0x8C) > 0 || MR32(p + 0x54)) return 0;
    for (uint32_t o = 0xB0; o < 0x168; o += 4) if (MR32(p + o)) return 0;
    return 1;
}
void sub_004eeda0_orig(CPU *);
void sub_004eeda0(CPU *restrict c){
    const uint32_t v = MR32(c->ecx + 0x758), b = v ? MR32(v) : 0, e = v ? MR32(v + 4) : 0;
    if (wing_on() && b && e > b && (e - b) / 4 > 20 && (e - b) / 4 < 200){
        const int n = (int)((e - b) / 4);
        uint32_t keep[200], last[200]; int nk = 0, nl = 0;
        for (int i = 0; i < n; i++){ const uint32_t q = MR32(b + 4u * (uint32_t)i); if (q && does_nothing(q)) last[nl++] = q; else keep[nk++] = q; }
        for (int i = 0; i < n; i++) MR32(b + 4u * (uint32_t)i) = i < nk ? keep[i] : last[i - nk];
    }
    sub_004eeda0_orig(c);
}
