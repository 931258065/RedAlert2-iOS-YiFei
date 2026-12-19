/*
 * In-game version switcher: pick which 共和国之辉/尤里的复仇 rule package is
 * active. The choice is written to Documents/mode.txt and applied on the next
 * launch by hle_mode_apply_overrides(); the app exits after choosing so the
 * engine reloads the selected mixes cleanly.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <limits.h>
#include <math.h>
#include <sys/stat.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "win32hle.h"

typedef struct {
    const char *id;
    const char *label;
} ModeEntry;

static const ModeEntry k_modes[] = {
    { "YR",     "尤里的复仇" },
    { "RA2",    "原版" },
    { "GH",     "共和国之辉" },
    { "DDLYGH", "尤里版新共辉" },
    { "TR",     "第三帝国" },
    { "ZDYT",   "防守模式1" },
};
#define MODE_COUNT ((int)(sizeof(k_modes) / sizeof(k_modes[0])))

static void mode_file_path(char *out, size_t n) {
    const char *env = getenv("RA2_MODE_FILE");
    if (env && *env) { snprintf(out, n, "%s", env); return; }
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    const char *home = getenv("HOME");
    snprintf(out, n, "%s/Documents/mode.txt", home ? home : ".");
#else
    snprintf(out, n, "mode.txt");
#endif
}

static int mode_id_valid(const char *id) {
    for (int i = 0; i < MODE_COUNT; i++)
        if (!strcmp(id, k_modes[i].id)) return 1;
    return 0;
}

void hle_mode_read(char *out, size_t n) {
    char path[PATH_MAX];
    mode_file_path(path, sizeof path);
    out[0] = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        if (fscanf(f, "%31s", out) != 1) out[0] = 0;
        fclose(f);
    }
    if (!mode_id_valid(out)) snprintf(out, n, "GH");
}

static int mode_write(const char *id) {
    char path[PATH_MAX];
    mode_file_path(path, sizeof path);
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    fprintf(f, "%s\n", id);
    fclose(f);
    return 1;
}

static const char *mode_label(const char *id) {
    for (int i = 0; i < MODE_COUNT; i++)
        if (!strcmp(id, k_modes[i].id)) return k_modes[i].label;
    return "共和国之辉";
}

/* ------------------------------------------------------- mode mix merging */
/*
 * YR looks rule files up in expandmd01.mix before expandmd97/02, so simply
 * replacing expandmd97 with a mode package leaves the base YR rulesmd in
 * charge (the version switch looked like a no-op). expandmd01 also holds
 * shared UI/palette/map files that must stay available. At launch we merge
 * the selected mode package over a copy of expandmd01 and point the override
 * at that cached merged archive: the mode's rulesmd/artmd and custom assets
 * win, while everything else from expandmd01 remains.
 */

#define MODE_LOCALDB_ID 0x366e051fu

typedef struct {
    uint32_t id;
    uint8_t *data;
    uint32_t size;
} ModeMixEntry;

typedef struct {
    uint32_t flags;
    uint16_t count;
    ModeMixEntry *entries;
} ModeMix;

static uint32_t mix_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t mix_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}
static void mix_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);
}
static void mix_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);
}

static uint8_t *mode_read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 10 || sz > 200 * 1024 * 1024L) { fclose(f); return NULL; }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    size_t got = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    if (got != (size_t)sz) { free(buf); return NULL; }
    *out_len = got;
    return buf;
}

static int mode_mix_parse(uint8_t *raw, size_t len, ModeMix *m) {
    memset(m, 0, sizeof *m);
    if (len < 10) return 0;
    m->flags = mix_rd32(raw);
    m->count = mix_rd16(raw + 4);
    size_t hdr = 10u + (size_t)m->count * 12u;
    if (hdr > len) return 0;
    m->entries = (ModeMixEntry *)calloc(m->count ? m->count : 1, sizeof *m->entries);
    if (!m->entries) return 0;
    for (int i = 0; i < (int)m->count; i++) {
        const uint8_t *e = raw + 10 + i * 12;
        uint32_t id = mix_rd32(e), off = mix_rd32(e + 4), size = mix_rd32(e + 8);
        if ((uint64_t)hdr + off + size > (uint64_t)len) {
            free(m->entries);
            m->entries = NULL;
            m->count = 0;
            return 0;
        }
        m->entries[i].id = id;
        m->entries[i].data = raw + hdr + off;
        m->entries[i].size = size;
    }
    return 1;
}

static int mode_db_has_name(const uint8_t *names, size_t len, const char *nm, size_t nmlen) {
    size_t p = 0;
    while (p < len) {
        const char *cur = (const char *)names + p;
        size_t l = strnlen(cur, len - p);
        if (l >= len - p) break;
        if (l == nmlen && strncasecmp(cur, nm, nmlen) == 0) return 1;
        p += l + 1;
    }
    return 0;
}

/* Merge the file-name lists of two local mix databases so the merged archive
 * keeps both base and mode names discoverable. */
static uint8_t *mode_merge_localdb(const uint8_t *base, uint32_t blen,
                                   const uint8_t *add, uint32_t alen, uint32_t *out_len) {
    if (!base || blen < 52 || !add || alen <= 52) return NULL;
    size_t nbase = blen - 52;
    size_t nadd = alen - 52;
    size_t cap = 52 + nbase + nadd + 1;
    uint8_t *out = (uint8_t *)malloc(cap);
    if (!out) return NULL;
    memcpy(out, base, 52);
    memcpy(out + 52, base + 52, nbase);
    size_t used = nbase;
    if (used == 0 || out[52 + used - 1] != 0) out[52 + used++] = 0;
    uint32_t count = mix_rd32(base + 48);
    size_t p = 0;
    while (p < nadd) {
        const uint8_t *nm = add + 52 + p;
        size_t l = strnlen((const char *)nm, nadd - p);
        if (l >= nadd - p) break;
        if (l > 0 && !(l == strlen("local mix database.dat") &&
                       strncasecmp((const char *)nm, "local mix database.dat", l) == 0) &&
            !mode_db_has_name(out + 52, used, (const char *)nm, l)) {
            if (52 + used + l + 1 > cap) break;
            memcpy(out + 52 + used, nm, l);
            used += l;
            out[52 + used++] = 0;
            count++;
        }
        p += l + 1;
    }
    mix_wr32(out + 32, (uint32_t)(52 + used));
    mix_wr32(out + 48, count);
    *out_len = (uint32_t)(52 + used);
    return out;
}

static int mode_build_merged(const char *base_path, const char *mode_path, const char *out_path) {
    size_t blen = 0, mlen = 0;
    uint8_t *braw = mode_read_file(base_path, &blen);
    uint8_t *mraw = mode_read_file(mode_path, &mlen);
    int ok = 0;
    ModeMix base, mode;
    memset(&base, 0, sizeof base);
    memset(&mode, 0, sizeof mode);
    ModeMixEntry *ents = NULL;
    uint8_t *ldb = NULL;
    uint8_t *out = NULL;
    const uint8_t *bldb = NULL, *mldb = NULL;
    uint32_t bldb_sz = 0, mldb_sz = 0;
    if (!braw || !mraw) goto done;
    if (!mode_mix_parse(braw, blen, &base) || !mode_mix_parse(mraw, mlen, &mode)) goto done;

    int cap = (int)base.count + (int)mode.count + 4;
    ents = (ModeMixEntry *)calloc((size_t)cap, sizeof *ents);
    if (!ents) goto done;
    int n = 0;
    for (int i = 0; i < (int)base.count; i++) {
        ents[n++] = base.entries[i];
        if (base.entries[i].id == MODE_LOCALDB_ID) {
            bldb = base.entries[i].data;
            bldb_sz = base.entries[i].size;
        }
    }
    for (int i = 0; i < (int)mode.count; i++) {
        ModeMixEntry me = mode.entries[i];
        if (me.id == MODE_LOCALDB_ID) { mldb = me.data; mldb_sz = me.size; continue; }
        int found = -1;
        for (int k = 0; k < n; k++)
            if (ents[k].id == me.id) { found = k; break; }
        if (found >= 0) ents[found] = me;
        else if (n < cap) ents[n++] = me;
    }
    uint32_t ldb_sz = 0;
    if (mldb && bldb) ldb = mode_merge_localdb(bldb, bldb_sz, mldb, mldb_sz, &ldb_sz);
    else if (mldb) { ldb = (uint8_t *)mldb; ldb_sz = mldb_sz; }
    if (ldb) {
        int found = -1;
        for (int k = 0; k < n; k++)
            if (ents[k].id == MODE_LOCALDB_ID) { found = k; break; }
        if (found >= 0) { ents[found].data = ldb; ents[found].size = ldb_sz; }
        else if (n < cap) {
            ents[n].id = MODE_LOCALDB_ID;
            ents[n].data = ldb;
            ents[n].size = ldb_sz;
            n++;
        }
    }
    if (n > 0xffff) goto done;
    size_t hdr = 10u + (size_t)n * 12u;
    uint64_t body64 = 0;
    for (int k = 0; k < n; k++) body64 += ents[k].size;
    if (body64 > 0x7fffffffu) goto done;
    size_t total = hdr + (size_t)body64;
    out = (uint8_t *)malloc(total);
    if (!out) goto done;
    mix_wr32(out, base.flags);
    mix_wr16(out + 4, (uint16_t)n);
    mix_wr32(out + 6, (uint32_t)body64);
    size_t off = 0;
    for (int k = 0; k < n; k++) {
        uint8_t *e = out + 10 + k * 12;
        mix_wr32(e, ents[k].id);
        mix_wr32(e + 4, (uint32_t)off);
        mix_wr32(e + 8, ents[k].size);
        if (ents[k].size) memcpy(out + hdr + off, ents[k].data, ents[k].size);
        off += ents[k].size;
    }
    char tmp[PATH_MAX];
    snprintf(tmp, sizeof tmp, "%s.tmp", out_path);
    FILE *f = fopen(tmp, "wb");
    if (!f) goto done;
    size_t wr = fwrite(out, 1, total, f);
    int cerr = fclose(f);
    if (wr != total || cerr != 0) { unlink(tmp); goto done; }
    if (rename(tmp, out_path) != 0) { unlink(tmp); goto done; }
    ok = 1;
done:
    if (ldb && ldb != mldb) free(ldb);
    free(out);
    free(ents);
    free(base.entries);
    free(mode.entries);
    free(braw);
    free(mraw);
    return ok;
}

static void mode_cache_paths(const char *id, char *cache, size_t nc, char *stamp, size_t ns) {
#if defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    const char *home = getenv("HOME");
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s/Documents", home ? home : ".");
#else
    const char *tmp = getenv("TMPDIR");
    char dir[PATH_MAX];
    snprintf(dir, sizeof dir, "%s", (tmp && *tmp) ? tmp : "/tmp");
    size_t dl = strlen(dir);
    while (dl > 1 && dir[dl - 1] == '/') dir[--dl] = 0;
#endif
    snprintf(cache, nc, "%s/ra2_mode_%s_merged.mix", dir, id);
    snprintf(stamp, ns, "%s/ra2_mode_%s_merged.stamp", dir, id);
}

static int mode_merged_ready(const char *base_path, const char *mode_path,
                             const char *cache, const char *stamp) {
    struct stat sb, sm, sc;
    if (stat(base_path, &sb) != 0 || stat(mode_path, &sm) != 0 || stat(cache, &sc) != 0) return 0;
    FILE *f = fopen(stamp, "r");
    if (!f) return 0;
    char ver[32] = {0};
    long long bs = 0, bm = 0, ms = 0, mm = 0;
    int got = fscanf(f, "%31s %lld %lld %lld %lld", ver, &bs, &bm, &ms, &mm);
    fclose(f);
    if (got != 5 || strcmp(ver, "mergev3") != 0) return 0;
    return (long long)sb.st_size == bs && (long long)sb.st_mtime == bm &&
           (long long)sm.st_size == ms && (long long)sm.st_mtime == mm;
}

static void mode_write_stamp(const char *base_path, const char *mode_path, const char *stamp) {
    struct stat sb, sm;
    if (stat(base_path, &sb) != 0 || stat(mode_path, &sm) != 0) return;
    FILE *f = fopen(stamp, "w");
    if (!f) return;
    fprintf(f, "mergev3 %lld %lld %lld %lld\n",
            (long long)sb.st_size, (long long)sb.st_mtime,
            (long long)sm.st_size, (long long)sm.st_mtime);
    fclose(f);
}

void hle_mode_apply_overrides(const char *game_root) {
    char id[32];
    hle_mode_read(id, sizeof id);

    hle_file_override_clear();

    /* Hide the legacy GH package and ZDYT alias; mode data now goes through
     * the merged expandmd01 so it is not shadowed by the base YR rules. */
    hle_file_override_set("expandmd97.mix", NULL);
    hle_file_override_set("expandmd02.mix", NULL);

    /* 尤里的复仇 uses the bundle's base expandmd01 rules as-is. */
    if (strcmp(id, "YR") != 0) {
        char base_path[PATH_MAX], mode_path[PATH_MAX], cache[PATH_MAX], stamp[PATH_MAX];
        snprintf(base_path, sizeof base_path, "%s/expandmd01.mix", game_root);
        snprintf(mode_path, sizeof mode_path, "%s/mode_%s.mix", game_root, id);
        mode_cache_paths(id, cache, sizeof cache, stamp, sizeof stamp);
        if (access(mode_path, R_OK) == 0) {
            int ready = mode_merged_ready(base_path, mode_path, cache, stamp);
            if (!ready && mode_build_merged(base_path, mode_path, cache)) {
                mode_write_stamp(base_path, mode_path, stamp);
                ready = 1;
                fprintf(stderr, "[mode] merged %s into expandmd01 snapshot\n", id);
            }
            if (ready && access(cache, R_OK) == 0)
                hle_file_override_set("expandmd01.mix", cache);
            else
                fprintf(stderr, "[mode] failed to build merged mix for %s\n", id);
        }
    }

    fprintf(stderr, "[mode] active version: %s\n", id);
}

/* ---------------------------------------------------------------- touch UI */

static int g_panel_open;
static int g_pressed = -2;       /* -2 none, >=0 row */
void hle_modeswitch_open(void) { g_panel_open = 1; g_pressed = -2; }

static int g_restarting;
static uint32_t g_restart_tick;
static char g_switched_label[64];

/* The main menu is an 800x600 Win32 dialog (resource 0xE2) whose owner-drawn
 * buttons form a column at x=637..799: Single Player 203, Online 247,
 * Network 290, Movies 334, Options 378, Exit 536 (in 800x600 pixels). The
 * version button takes the free slot between Options and Exit, matching the
 * other buttons' size (162x37), and follows the shell's letterboxed rect on
 * non-4:3 screens. */
static float shell_dst(int w, int h, SDL_Rect *d) {
    double br = 800.0 / 600.0, wr = (double)w / (double)h;
    double diff = br > wr ? br - wr : wr - br;
    if (diff < 0.08) {
        d->x = 0; d->y = 0; d->w = w; d->h = h;
    } else if ((long long)w * 600 > (long long)h * 800) {
        d->h = h; d->w = (int)((long long)h * 800 / 600);
        d->x = (w - d->w) / 2; d->y = 0;
    } else {
        d->w = w; d->h = (int)((long long)w * 600 / 800);
        d->x = 0; d->y = (h - d->h) / 2;
    }
    return (float)d->w / 800.0f;
}

static void button_rect(int w, int h, SDL_Rect *r) {
    SDL_Rect d;
    float sc = shell_dst(w, h, &d);
    r->x = d.x + (int)(637.0f * sc + 0.5f);
    r->y = d.y + (int)(458.0f * sc + 0.5f);
    r->w = (int)(162.0f * sc + 0.5f);
    r->h = (int)(37.0f * sc + 0.5f);
}

static void panel_rect(int w, int h, SDL_Rect *r, float *out_scale) {
    SDL_Rect d;
    float sc = shell_dst(w, h, &d);
    if (out_scale) *out_scale = sc;
    r->w = (int)(360.0f * sc);
    r->h = (int)((56 + MODE_COUNT * 46) * sc);
    r->x = d.x + (d.w - r->w) / 2;
    r->y = d.y + (d.h - r->h) / 2;
}

static int row_at(int x, int y, int w, int h) {
    SDL_Rect p;
    float sc;
    panel_rect(w, h, &p, &sc);
    if (x < p.x || x >= p.x + p.w || y < p.y || y >= p.y + p.h) return -1;
    int head = (int)(56.0f * sc);
    int rh = (int)(46.0f * sc);
    if (rh < 1) rh = 1;
    if (y < p.y + head) return -2;
    int row = (y - p.y - head) / rh;
    return row >= 0 && row < MODE_COUNT ? row : -2;
}

int hle_modeswitch_touch_down(int x, int y, int w, int h) {
    if (g_restarting) return 1;
    if (!g_panel_open) return 0;   /* the native menu button handles its own clicks */
    int row = row_at(x, y, w, h);
    if (row >= 0) { g_pressed = row; return 1; }
    /* Tapping outside the panel closes it. */
    g_panel_open = 0;
    g_pressed = -2;
    return 1;
}

void hle_modeswitch_touch_move(int x, int y) {
    (void)x; (void)y;
}

void hle_modeswitch_touch_up(int x, int y, int w, int h) {
    (void)x; (void)y; (void)w; (void)h;
    if (g_restarting) return;
    if (g_panel_open && g_pressed >= 0) {
        int row = g_pressed;
        g_pressed = -2;
        char current[32];
        hle_mode_read(current, sizeof current);
        const char *picked = k_modes[row].id;
        if (!strcmp(picked, current)) {
            g_panel_open = 0;
            return;
        }
        if (mode_write(picked)) {
            snprintf(g_switched_label, sizeof g_switched_label, "%s", k_modes[row].label);
            g_restarting = 1;
            g_restart_tick = hle_ticks_ms();
            g_panel_open = 0;
        }
    }
}

/* ---------------------------------------------------------------- drawing */

static TTF_Font *g_font;
static int g_font_size;

static const char *font_candidates[] = {
    "/System/Library/Fonts/PingFang.ttc",
    "/System/Library/Fonts/LanguageSupport/PingFang.ttc",
    "/System/Library/Fonts/Core/PingFang.ttc",
    "/System/Library/Fonts/Hiragino Sans GB.ttc",
    "/System/Library/Fonts/STHeiti Medium.ttc",
    "/System/Library/Fonts/Supplemental/Arial Unicode.ttf",
    "/System/Library/Fonts/Supplemental/Songti.ttc",
    NULL
};

static void ensure_font(int size) {
    if (g_font && g_font_size == size) return;
    if (!TTF_WasInit() && TTF_Init() != 0) return;
    if (g_font) { TTF_CloseFont(g_font); g_font = NULL; }
    g_font_size = size;
    for (int i = 0; font_candidates[i]; i++) {
        if (access(font_candidates[i], R_OK) == 0) {
            g_font = TTF_OpenFont(font_candidates[i], size);
            if (g_font) return;
        }
    }
    const char *p = hle_font_file("MS Sans Serif", 0, 0);
    if (p) g_font = TTF_OpenFont(p, size);
}

static void draw_text(struct SDL_Renderer *ren, const char *text, int x, int y, SDL_Color c) {
    if (!g_font || !text) return;
    SDL_Surface *s = TTF_RenderUTF8_Blended(g_font, text, c);
    if (!s) return;
    SDL_Texture *t = SDL_CreateTextureFromSurface(ren, s);
    if (t) {
        SDL_Rect r = { x, y, s->w, s->h };
        SDL_RenderCopy(ren, t, NULL, &r);
        SDL_DestroyTexture(t);
    }
    SDL_FreeSurface(s);
}

static void draw_text_center(struct SDL_Renderer *ren, const char *text, int cx, int cy, SDL_Color c) {
    if (!g_font || !text) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, text, &tw, &th);
    draw_text(ren, text, cx - tw / 2, cy - th / 2, c);
}

static void draw_text_left(struct SDL_Renderer *ren, const char *text, int x, int cy, SDL_Color c) {
    if (!g_font || !text) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, text, &tw, &th);
    draw_text(ren, text, x, cy - th / 2, c);
}

static void draw_border(struct SDL_Renderer *ren, SDL_Rect r, int thickness) {
    for (int i = 0; i < thickness; i++) {
        SDL_Rect o = { r.x + i, r.y + i, r.w - 2 * i, r.h - 2 * i };
        if (o.w <= 0 || o.h <= 0) break;
        SDL_RenderDrawRect(ren, &o);
    }
}

/* Native main-menu buttons are rounded plates: a dark edge, a brushed grey
 * metal bezel, a dark recess, and a red glassy face. The version button
 * copies that recipe so it sits in the column like the game's own buttons. */
static int row_inset(int row, int h, int rad) {
    if (rad <= 0 || row < 0 || row >= h) return 0;
    int d = 0;
    if (row < rad) d = rad - row;
    else if (row >= h - rad) d = row - (h - rad) + 1;
    else return 0;
    if (d > rad) d = rad;
    double v = (double)(rad * rad - d * d);
    if (v < 0) v = 0;
    int inset = rad - (int)(sqrt(v) + 0.5);
    return inset < 0 ? 0 : inset;
}

static void fill_round_rect(struct SDL_Renderer *ren, SDL_Rect r, int rad,
                            Uint8 cr, Uint8 cg, Uint8 cb, Uint8 ca) {
    if (r.w <= 0 || r.h <= 0) return;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad > r.w / 2) rad = r.w / 2;
    SDL_SetRenderDrawColor(ren, cr, cg, cb, ca);
    if (rad <= 0) { SDL_RenderFillRect(ren, &r); return; }
    for (int y = 0; y < rad; y++) {
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_RenderFillRect(ren, &rr);
    }
    SDL_Rect mid = { r.x, r.y + rad, r.w, r.h - 2 * rad };
    if (mid.h > 0) SDL_RenderFillRect(ren, &mid);
    for (int y = r.h - rad; y < r.h; y++) {
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_RenderFillRect(ren, &rr);
    }
}

static void fill_round_vgrad(struct SDL_Renderer *ren, SDL_Rect r, int rad,
                             const Uint8 top[3], const Uint8 mid[3], const Uint8 bot[3]) {
    if (r.w <= 0 || r.h <= 0) return;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad > r.w / 2) rad = r.w / 2;
    for (int y = 0; y < r.h; y++) {
        float t = r.h > 1 ? (float)y / (float)(r.h - 1) : 0.5f;
        Uint8 c[3];
        if (t < 0.5f) {
            float u = t / 0.5f;
            for (int k = 0; k < 3; k++) c[k] = (Uint8)(top[k] + (mid[k] - top[k]) * u);
        } else {
            float u = (t - 0.5f) / 0.5f;
            for (int k = 0; k < 3; k++) c[k] = (Uint8)(mid[k] + (bot[k] - mid[k]) * u);
        }
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_SetRenderDrawColor(ren, c[0], c[1], c[2], 255);
        SDL_RenderFillRect(ren, &rr);
    }
}

static void fill_red_plate(struct SDL_Renderer *ren, SDL_Rect r, int rad) {
    if (r.w <= 0 || r.h <= 0) return;
    if (rad > r.h / 2) rad = r.h / 2;
    if (rad > r.w / 2) rad = r.w / 2;
    for (int y = 0; y < r.h; y++) {
        float t = r.h > 1 ? (float)y / (float)(r.h - 1) : 0.5f;
        int cr, cg, cb;
        if (t < 0.42f) {
            float u = t / 0.42f;
            cr = (int)(55 + (215 - 55) * u);
            cg = (int)(12 + (8 - 12) * u);
            cb = (int)(10 + (8 - 10) * u);
        } else if (t < 0.60f) {
            cr = 210; cg = 8; cb = 8;
        } else {
            float u = (t - 0.60f) / 0.40f;
            cr = (int)(205 + (48 - 205) * u);
            cg = (int)(8 + (12 - 8) * u);
            cb = (int)(8 + (10 - 8) * u);
        }
        int in = row_inset(y, r.h, rad);
        SDL_Rect rr = { r.x + in, r.y + y, r.w - 2 * in, 1 };
        SDL_SetRenderDrawColor(ren, (Uint8)cr, (Uint8)cg, (Uint8)cb, 255);
        SDL_RenderFillRect(ren, &rr);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    int sw = (int)(r.w * 0.16f);
    if (sw < 2) sw = 2;
    if (sw > r.w / 2) sw = r.w / 2;
    for (int i = 0; i < sw; i++) {
        float u = 1.0f - (float)i / (float)sw;
        Uint8 a = (Uint8)(135.0f * u * u);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, a);
        SDL_Rect le = { r.x + i, r.y, 1, r.h };
        SDL_Rect ri = { r.x + r.w - 1 - i, r.y, 1, r.h };
        SDL_RenderFillRect(ren, &le);
        SDL_RenderFillRect(ren, &ri);
    }
    for (int i = 0; i < 2; i++) {
        int a = i == 0 ? 95 : 45;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, (Uint8)a);
        int it = row_inset(i, r.h, rad);
        SDL_Rect rt = { r.x + it, r.y + i, r.w - 2 * it, 1 };
        SDL_RenderFillRect(ren, &rt);
        int yb = r.h - 1 - i;
        int ib = row_inset(yb, r.h, rad);
        SDL_Rect rb = { r.x + ib, r.y + yb, r.w - 2 * ib, 1 };
        SDL_RenderFillRect(ren, &rb);
    }
}

static void draw_native_button(struct SDL_Renderer *ren, SDL_Rect b, float sc) {
    int rad = (int)(5.0f * sc + 0.5f);
    if (rad < 2) rad = 2;
    if (rad > b.h / 2) rad = b.h / 2;
    int edge = (int)(1.0f * sc + 0.5f);
    if (edge < 1) edge = 1;
    int frame = (int)(3.0f * sc + 0.5f);
    if (frame < 2) frame = 2;
    int recess = (int)(1.0f * sc + 0.5f);
    if (recess < 1) recess = 1;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    fill_round_rect(ren, b, rad, 28, 22, 18, 255);
    SDL_Rect r1 = { b.x + edge, b.y + edge, b.w - 2 * edge, b.h - 2 * edge };
    if (r1.w > 0 && r1.h > 0) {
        const Uint8 top[3] = { 178, 176, 166 };
        const Uint8 mid[3] = { 120, 118, 112 };
        const Uint8 bot[3] = { 52, 44, 40 };
        fill_round_vgrad(ren, r1, rad - edge, top, mid, bot);
    }
    SDL_Rect r2 = { r1.x + frame, r1.y + frame, r1.w - 2 * frame, r1.h - 2 * frame };
    if (r2.w > 0 && r2.h > 0) {
        fill_round_rect(ren, r2, rad - edge - frame, 24, 10, 10, 255);
        SDL_Rect r3 = { r2.x + recess, r2.y + recess, r2.w - 2 * recess, r2.h - 2 * recess };
        if (r3.w > 0 && r3.h > 0) {
            int rad3 = rad - edge - frame - recess;
            if (rad3 < 0) rad3 = 0;
            fill_red_plate(ren, r3, rad3);
        }
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}

static void draw_gold_text_center(struct SDL_Renderer *ren, const char *text,
                                  int cx, int cy, float sc) {
    if (!g_font || !text) return;
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, text, &tw, &th);
    int ox = cx - tw / 2, oy = cy - th / 2;
    int ow = (int)(1.3f * sc + 0.5f);
    if (ow < 2) ow = 2;
    SDL_Color dark = { 40, 6, 6, 255 };
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (dx || dy) draw_text(ren, text, ox + dx * ow, oy + dy * ow, dark);
    draw_text(ren, text, ox, oy + ow, dark);
    draw_text(ren, text, ox, oy, (SDL_Color){ 255, 214, 92, 255 });
}

void hle_modeswitch_draw(struct SDL_Renderer *ren, int w, int h) {
    if (!ren) return;
    SDL_Rect d;
    float sc = shell_dst(w, h, &d);
    int fs = (int)(20.0f * sc + 0.5f);
    if (fs < 12) fs = 12;
    ensure_font(fs);
    if (!g_font) return;
    if (g_restarting) {
        SDL_Rect p;
        float psc;
        panel_rect(w, h, &p, &psc);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 10, 16, 26, 235);
        SDL_RenderFillRect(ren, &p);
        SDL_SetRenderDrawColor(ren, 210, 180, 90, 235);
        int pline = (int)(2.0f * psc + 0.5f);
        if (pline < 1) pline = 1;
        draw_border(ren, p, pline);
        char msg[128];
        snprintf(msg, sizeof msg, "已切换为：%s", g_switched_label);
        draw_text_center(ren, msg, p.x + p.w / 2, p.y + p.h / 2 - (int)(24.0f * psc),
                         (SDL_Color){ 255, 228, 150, 255 });
        draw_text_center(ren, "正在退出，请重新打开游戏", p.x + p.w / 2, p.y + p.h / 2 + (int)(24.0f * psc),
                         (SDL_Color){ 235, 238, 242, 255 });
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        if (hle_ticks_ms() - g_restart_tick > 1500) exit(0);
        return;
    }

    if (!g_panel_open) return;   /* native menu button is drawn by the game */

    SDL_Rect p;
    float psc;
    panel_rect(w, h, &p, &psc);
    int line = (int)(2.0f * psc + 0.5f);
    if (line < 1) line = 1;
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 14, 22, 34, 232);
    SDL_RenderFillRect(ren, &p);
    SDL_SetRenderDrawColor(ren, 210, 180, 90, 235);
    draw_border(ren, p, line);

    int head = (int)(56.0f * psc);
    int rh = (int)(46.0f * psc);
    int pad = (int)(6.0f * psc);
    int hlh = (int)(40.0f * psc);
    int lx = (int)(28.0f * psc);
    int rx = (int)(20.0f * psc);
    draw_text_center(ren, "选择游戏版本", p.x + p.w / 2, p.y + head / 2,
                     (SDL_Color){ 255, 228, 150, 255 });

    char current[32];
    hle_mode_read(current, sizeof current);
    for (int row = 0; row < MODE_COUNT; row++) {
        int cy = p.y + head + row * rh + rh / 2;
        int on = !strcmp(k_modes[row].id, current);
        int pressed = g_pressed == row;
        if (on || pressed) {
            SDL_Rect hl = { p.x + pad, cy - hlh / 2, p.w - 2 * pad, hlh };
            SDL_SetRenderDrawColor(ren, on ? 28 : 40, on ? 80 : 70, on ? 130 : 110, pressed ? 230 : 170);
            SDL_RenderFillRect(ren, &hl);
        }
        draw_text_left(ren, k_modes[row].label, p.x + lx, cy, (SDL_Color){ 235, 238, 242, 255 });
        if (on) {
            const char *mark = "当前";
            int mw = 0, mh = 0;
            TTF_SizeUTF8(g_font, mark, &mw, &mh);
            draw_text(ren, mark, p.x + p.w - mw - rx, cy - mh / 2,
                      (SDL_Color){ 255, 214, 80, 255 });
        }
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}
