/*
 * In-game version switcher: pick which 共和国之辉/尤里的复仇 rule package is
 * active. The choice is written to Documents/mode.txt and applied on the next
 * launch by hle_mode_apply_overrides(); the app exits after choosing so the
 * engine reloads the selected mixes cleanly.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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

void hle_mode_apply_overrides(const char *game_root) {
    char id[32];
    hle_mode_read(id, sizeof id);
    char path[PATH_MAX];

    hle_file_override_clear();

    /* expandmd97.mix: the selected mode's rule package; ZDYT uses expandmd02.mix
     * instead, so hide the bundle's GH expandmd97. */
    if (!strcmp(id, "ZDYT")) {
        hle_file_override_set("expandmd97.mix", NULL);
    } else {
        snprintf(path, sizeof path, "%s/mode_%s.mix", game_root, id);
        if (access(path, R_OK) == 0) hle_file_override_set("expandmd97.mix", path);
    }

    /* expandmd02.mix: only 防守模式1 uses it. */
    if (!strcmp(id, "ZDYT")) {
        snprintf(path, sizeof path, "%s/mode_ZDYT.mix", game_root);
        if (access(path, R_OK) == 0) hle_file_override_set("expandmd02.mix", path);
    } else {
        hle_file_override_set("expandmd02.mix", NULL);
    }

    /* expandmd94.mix: the base rule package (RA2_Main / YR_Main). */
    const char *main_pkg = (!strcmp(id, "RA2") || !strcmp(id, "GH")) ? "RA2" : "YR";
    snprintf(path, sizeof path, "%s/mode_main_%s.mix", game_root, main_pkg);
    if (access(path, R_OK) == 0) hle_file_override_set("expandmd94.mix", path);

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
