/*
 * screen.c - the display and input for a DirectDraw game on win32hle: an SDL2
 * window showing the primary surface (ddraw.c), scaled to the window with its
 * aspect kept, and SDL's mouse and keyboard turned into the window messages
 * a game's windows get (user32.c's hle_input_*).
 *
 * It runs as user32's pump hook, on the thread that runs the game (SDL wants
 * its video calls on one thread, and the game's thread is the one that pumps
 * messages). A frame is shown when the primary has changed, at most 60 times
 * a second: from the pump, and as the game draws into the primary (ddraw.c's
 * hle_dd_primary_hook), since on Windows the primary is the screen. A game
 * that draws without pumping (a loading screen, a menu's transition) is seen
 * as it draws, as on Windows.
 *
 * Headless (hle_screen_open(..., headless)), there is no window: the pump
 * only paces, and input comes from a host's script.
 */
#define _GNU_SOURCE
#ifdef __APPLE__
#include <TargetConditionals.h>
#include <mach-o/dyld.h>
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <pthread.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "win32hle.h"
#include "cheats.h"

#define WM_MOUSEMOVE   0x0200u
#define WM_LBUTTONDOWN 0x0201u
#define WM_LBUTTONUP   0x0202u
#define WM_RBUTTONDOWN 0x0204u
#define WM_RBUTTONUP   0x0205u
#define WM_MBUTTONDOWN 0x0207u
#define WM_MBUTTONUP   0x0208u
#define WM_CLOSE       0x0010u

static SDL_Window *g_win;
static SDL_Renderer *g_ren;
static SDL_Texture *g_tex;
static int g_tex_w, g_tex_h, g_tex_fmt;
static unsigned g_shown_seq = ~0u;
static uint32_t g_last_present;
static int g_headless, g_fullscreen;
static SDL_Rect g_dst;                                   /* where the picture is in the window */
static SDL_Rect g_view;                                  /* the rect actually drawn (pinch zoom) */
static float g_zoom = 1.0f, g_zoom_cx = 0.5f, g_zoom_cy = 0.5f;
static int g_src_w, g_src_h;                             /* the picture last shown: what the window maps to */
static pthread_t g_video_thread;                         /* SDL's video calls stay on the thread that opened it */
static SDL_Texture *g_pre, *g_small;                     /* sharp's integer prescale; the bars' blur */
static int g_pre_w, g_pre_h;

#define ZOOM_UI_RIGHT  168                               /* RA2/YR sidebar width in game pixels */
#define ZOOM_UI_BOTTOM 32                                /* YR bottom command bar height */

#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
#define PRESENT_MIN_MS 7u                                /* ProMotion 120Hz present pacing */
#else
#define PRESENT_MIN_MS 15u
#endif

static int zoom_has_ui(void) {
    return g_src_w > ZOOM_UI_RIGHT + 64 && g_src_h > ZOOM_UI_BOTTOM + 64;
}

/* The battlefield area (everything except the sidebar and bottom bar). */
static void zoom_base_rect(SDL_Rect *b) {
    *b = g_dst;
    if (zoom_has_ui()) {
        b->w = (int)((long long)g_dst.w * (g_src_w - ZOOM_UI_RIGHT) / g_src_w);
        b->h = (int)((long long)g_dst.h * (g_src_h - ZOOM_UI_BOTTOM) / g_src_h);
    }
}

static void view_update(void) {
    if (g_dst.w <= 0 || g_dst.h <= 0) { g_view = g_dst; return; }
    if (g_zoom < 1.0f) g_zoom = 1.0f;
    if (g_zoom > 3.0f) g_zoom = 3.0f;
    if (g_zoom <= 1.001f) {
        g_zoom = 1.0f;
        g_zoom_cx = g_zoom_cy = 0.5f;
        g_view = g_dst;
        return;
    }
    SDL_Rect b;
    zoom_base_rect(&b);
    float minc = 0.5f / g_zoom, maxc = 1.0f - minc;
    if (g_zoom_cx < minc) g_zoom_cx = minc;
    if (g_zoom_cx > maxc) g_zoom_cx = maxc;
    if (g_zoom_cy < minc) g_zoom_cy = minc;
    if (g_zoom_cy > maxc) g_zoom_cy = maxc;
    int vw = (int)(b.w * g_zoom + 0.5f);
    int vh = (int)(b.h * g_zoom + 0.5f);
    g_view.w = vw;
    g_view.h = vh;
    g_view.x = (int)(b.x + b.w * 0.5f - g_zoom_cx * vw + 0.5f);
    g_view.y = (int)(b.y + b.h * 0.5f - g_zoom_cy * vh + 0.5f);
    if (g_view.x > b.x) g_view.x = b.x;
    if (g_view.y > b.y) g_view.y = b.y;
    if (g_view.x + g_view.w < b.x + b.w) g_view.x = b.x + b.w - g_view.w;
    if (g_view.y + g_view.h < b.y + b.h) g_view.y = b.y + b.h - g_view.h;
}

/* Scale/pan the zoomed view around the content point under (px,py) that was
 * under (prev_x,prev_y). Coordinates are renderer pixels. */
static void zoom_apply(float new_zoom, float px, float py, float prev_x, float prev_y) {
    if (g_dst.w <= 0 || g_dst.h <= 0) return;
    if (new_zoom < 1.0f) new_zoom = 1.0f;
    if (new_zoom > 3.0f) new_zoom = 3.0f;
    SDL_Rect b;
    zoom_base_rect(&b);
    float ow = b.w * g_zoom, oh = b.h * g_zoom;
    float ox = b.x + b.w * 0.5f - g_zoom_cx * ow;
    float oy = b.y + b.h * 0.5f - g_zoom_cy * oh;
    float nx = (prev_x - ox) / ow, ny = (prev_y - oy) / oh;
    float nw = b.w * new_zoom, nh = b.h * new_zoom;
    float cx = (b.x + b.w * 0.5f - px) / nw + nx;
    float cy = (b.y + b.h * 0.5f - py) / nh + ny;
    g_zoom = new_zoom;
    g_zoom_cx = cx;
    g_zoom_cy = cy;
    view_update();
    g_shown_seq = ~0u;
}

/* Game pixel -> renderer pixel, honoring the zoom and the fixed UI strips. */
static void game_to_screen(int gx, int gy, int *sx, int *sy) {
    int w = g_src_w, h = g_src_h;
    if (g_zoom > 1.001f && w > 0 && h > 0 && zoom_has_ui()) {
        if (gx >= w - ZOOM_UI_RIGHT || gy >= h - ZOOM_UI_BOTTOM) {
            *sx = g_dst.x + (int)((long long)gx * g_dst.w / w);
            *sy = g_dst.y + (int)((long long)gy * g_dst.h / h);
            return;
        }
        *sx = g_view.x + (int)((long long)gx * g_view.w / (w - ZOOM_UI_RIGHT));
        *sy = g_view.y + (int)((long long)gy * g_view.h / (h - ZOOM_UI_BOTTOM));
        return;
    }
    SDL_Rect v = g_view.w > 0 && g_view.h > 0 ? g_view : g_dst;
    if (w <= 0) w = 1;
    if (h <= 0) h = 1;
    *sx = v.x + (int)((long long)gx * v.w / w);
    *sy = v.y + (int)((long long)gy * v.h / h);
}

#include "mobile_touch_hud.h"
#include "mobile_touch_art.h"
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
#include "ios_display_bridge.h"
#endif
static MobileTouchHUD g_touch_hud;

static inline void update_touch_hud_layout(int rw, int rh) {
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    int sa_top = 0, sa_bottom = 0, sa_left = 0, sa_right = 0;
    ios_display_get_safe_area_pixels(rw, rh, &sa_top, &sa_bottom, &sa_left, &sa_right);
    MobileTouchHud_SetLayoutEx(&g_touch_hud, rw, rh, g_dst.x, sa_left);
#else
    MobileTouchHud_SetLayout(&g_touch_hud, rw, rh, g_dst.x);
#endif
}

/* How the picture is scaled, as the Windows presenter offers (F12 cycles):
 * sharp-bilinear (an integer prescale, nearest, then the rest bilinear),
 * smooth (bilinear), crt (sharp with scanlines), nearest, integer (whole
 * multiples only). The bars beside a letterboxed picture are a dark blur of
 * it, or black. */
static const char *const k_modes[] = { "sharp", "smooth", "crt", "nearest", "integer" };
static int g_mode, g_bars = 1;
void (*hle_screen_settings_hook)(const char *scale, int bars, int fullscreen);   /* to remember them */
int hle_screen_scale(const char *name) {
    for (int i = 0; i < 5; i++) if (name && !strcmp(name, k_modes[i])) return g_mode = i, 1;
    return 0;
}
void hle_screen_bars(int blur) { g_bars = blur != 0; }
static void settings_changed(void) {
    g_shown_seq = ~0u;
    if (hle_screen_settings_hook) hle_screen_settings_hook(k_modes[g_mode], g_bars, g_fullscreen);
}
static void menu_draw(void);
static int g_menu_depth;                                 /* hle_screen_menu's levels open; 0: closed */
static void set_fullscreen(int on) {
#if !defined(__IPHONEOS__) && !(defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    g_fullscreen = on, g_menu_depth = 0;
    if (g_win) SDL_SetWindowFullscreen(g_win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    settings_changed();
#else
    (void)on;
#endif
}
void hle_screen_fullscreen(int on) { set_fullscreen(on != 0); }
const char *hle_screen_settings(int *bars, int *fullscreen) {
    if (bars) *bars = g_bars;
    if (fullscreen) *fullscreen = g_fullscreen;
    return k_modes[g_mode];
}
static uint32_t *g_conv;                                 /* 8-bit frames converted */
static size_t g_conv_n;
void (*hle_screen_frame_hook)(const uint8_t *px, int w, int h, int pitch, int bpp);   /* a recorder, a checksum */
/* A host's own picture at twice the size (an HD layer): fills out with 2w x
 * 2h XRGB from the 16-bit frame and returns 1, or returns 0 for the 1x. */
int (*hle_screen_compose_hook)(const uint8_t *px16, int pitch, int w, int h, uint32_t *out);
static uint32_t *g_hd;
static size_t g_hd_n;

static int vk_of(SDL_Scancode s) {
    if (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) return 'A' + (s - SDL_SCANCODE_A);
    if (s >= SDL_SCANCODE_1 && s <= SDL_SCANCODE_9) return '1' + (s - SDL_SCANCODE_1);
    if (s >= SDL_SCANCODE_F1 && s <= SDL_SCANCODE_F12) return 0x70 + (s - SDL_SCANCODE_F1);
    if (s >= SDL_SCANCODE_KP_1 && s <= SDL_SCANCODE_KP_9) return 0x61 + (s - SDL_SCANCODE_KP_1);
    switch (s) {
    case SDL_SCANCODE_0: return '0';
    case SDL_SCANCODE_KP_0: return 0x60;
    case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: return 0x0D;
    case SDL_SCANCODE_ESCAPE: return 0x1B;
    case SDL_SCANCODE_BACKSPACE: return 0x08;
    case SDL_SCANCODE_TAB: return 0x09;
    case SDL_SCANCODE_SPACE: return 0x20;
    case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return 0x10;
    case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return 0x11;
    case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return 0x12;
    case SDL_SCANCODE_PAUSE: return 0x13;
    case SDL_SCANCODE_CAPSLOCK: return 0x14;
    case SDL_SCANCODE_PAGEUP: return 0x21;
    case SDL_SCANCODE_PAGEDOWN: return 0x22;
    case SDL_SCANCODE_END: return 0x23;
    case SDL_SCANCODE_HOME: return 0x24;
    case SDL_SCANCODE_LEFT: return 0x25;
    case SDL_SCANCODE_UP: return 0x26;
    case SDL_SCANCODE_RIGHT: return 0x27;
    case SDL_SCANCODE_DOWN: return 0x28;
    case SDL_SCANCODE_INSERT: return 0x2D;
    case SDL_SCANCODE_DELETE: return 0x2E;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x6A;
    case SDL_SCANCODE_KP_PLUS: return 0x6B;
    case SDL_SCANCODE_KP_MINUS: return 0x6D;
    case SDL_SCANCODE_KP_PERIOD: return 0x6E;
    case SDL_SCANCODE_KP_DIVIDE: return 0x6F;
    case SDL_SCANCODE_SEMICOLON: return 0xBA;
    case SDL_SCANCODE_EQUALS: return 0xBB;
    case SDL_SCANCODE_COMMA: return 0xBC;
    case SDL_SCANCODE_MINUS: return 0xBD;
    case SDL_SCANCODE_PERIOD: return 0xBE;
    case SDL_SCANCODE_SLASH: return 0xBF;
    case SDL_SCANCODE_GRAVE: return 0xC0;
    case SDL_SCANCODE_LEFTBRACKET: return 0xDB;
    case SDL_SCANCODE_BACKSLASH: return 0xDC;
    case SDL_SCANCODE_RIGHTBRACKET: return 0xDD;
    case SDL_SCANCODE_APOSTROPHE: return 0xDE;
    default: return 0;
    }
}
/* the PC/AT set-1 scan code, which lParam carries */
static uint32_t scan_of(SDL_Scancode s) {
    static const uint8_t t[SDL_NUM_SCANCODES] = {
        [SDL_SCANCODE_ESCAPE] = 0x01, [SDL_SCANCODE_1] = 2, [SDL_SCANCODE_2] = 3, [SDL_SCANCODE_3] = 4, [SDL_SCANCODE_4] = 5,
        [SDL_SCANCODE_5] = 6, [SDL_SCANCODE_6] = 7, [SDL_SCANCODE_7] = 8, [SDL_SCANCODE_8] = 9, [SDL_SCANCODE_9] = 10,
        [SDL_SCANCODE_0] = 11, [SDL_SCANCODE_MINUS] = 12, [SDL_SCANCODE_EQUALS] = 13, [SDL_SCANCODE_BACKSPACE] = 14,
        [SDL_SCANCODE_TAB] = 15, [SDL_SCANCODE_Q] = 16, [SDL_SCANCODE_W] = 17, [SDL_SCANCODE_E] = 18, [SDL_SCANCODE_R] = 19,
        [SDL_SCANCODE_T] = 20, [SDL_SCANCODE_Y] = 21, [SDL_SCANCODE_U] = 22, [SDL_SCANCODE_I] = 23, [SDL_SCANCODE_O] = 24,
        [SDL_SCANCODE_P] = 25, [SDL_SCANCODE_LEFTBRACKET] = 26, [SDL_SCANCODE_RIGHTBRACKET] = 27, [SDL_SCANCODE_RETURN] = 28,
        [SDL_SCANCODE_LCTRL] = 29, [SDL_SCANCODE_A] = 30, [SDL_SCANCODE_S] = 31, [SDL_SCANCODE_D] = 32, [SDL_SCANCODE_F] = 33,
        [SDL_SCANCODE_G] = 34, [SDL_SCANCODE_H] = 35, [SDL_SCANCODE_J] = 36, [SDL_SCANCODE_K] = 37, [SDL_SCANCODE_L] = 38,
        [SDL_SCANCODE_SEMICOLON] = 39, [SDL_SCANCODE_APOSTROPHE] = 40, [SDL_SCANCODE_GRAVE] = 41, [SDL_SCANCODE_LSHIFT] = 42,
        [SDL_SCANCODE_BACKSLASH] = 43, [SDL_SCANCODE_Z] = 44, [SDL_SCANCODE_X] = 45, [SDL_SCANCODE_C] = 46, [SDL_SCANCODE_V] = 47,
        [SDL_SCANCODE_B] = 48, [SDL_SCANCODE_N] = 49, [SDL_SCANCODE_M] = 50, [SDL_SCANCODE_COMMA] = 51, [SDL_SCANCODE_PERIOD] = 52,
        [SDL_SCANCODE_SLASH] = 53, [SDL_SCANCODE_RSHIFT] = 54, [SDL_SCANCODE_LALT] = 56, [SDL_SCANCODE_SPACE] = 57,
        [SDL_SCANCODE_CAPSLOCK] = 58, [SDL_SCANCODE_F1] = 59, [SDL_SCANCODE_F2] = 60, [SDL_SCANCODE_F3] = 61, [SDL_SCANCODE_F4] = 62,
        [SDL_SCANCODE_F5] = 63, [SDL_SCANCODE_F6] = 64, [SDL_SCANCODE_F7] = 65, [SDL_SCANCODE_F8] = 66, [SDL_SCANCODE_F9] = 67,
        [SDL_SCANCODE_F10] = 68, [SDL_SCANCODE_F11] = 87, [SDL_SCANCODE_F12] = 88, [SDL_SCANCODE_HOME] = 71, [SDL_SCANCODE_UP] = 72,
        [SDL_SCANCODE_PAGEUP] = 73, [SDL_SCANCODE_LEFT] = 75, [SDL_SCANCODE_RIGHT] = 77, [SDL_SCANCODE_END] = 79,
        [SDL_SCANCODE_DOWN] = 80, [SDL_SCANCODE_PAGEDOWN] = 81, [SDL_SCANCODE_INSERT] = 82, [SDL_SCANCODE_DELETE] = 83 };
    return (unsigned)s < SDL_NUM_SCANCODES ? t[s] : 0;
}

/* window points -> game pixels, clamped to the picture */
static void to_game_ex(int x, int y, int *gx, int *gy, int is_touch) {
    int w = g_src_w, h = g_src_h, bpp, pw, ph, ww, wh;
    if (w <= 0 || h <= 0) hle_dd_mode(&w, &h, &bpp);
    if (g_ren && g_win) {                                /* HiDPI: the renderer counts pixels, events points */
        SDL_GetRendererOutputSize(g_ren, &pw, &ph);
        SDL_GetWindowSize(g_win, &ww, &wh);
        if (ww > 0 && wh > 0) x = x * pw / ww, y = y * ph / wh;
    }
    if (g_zoom > 1.001f && w > 0 && h > 0 && zoom_has_ui()) {
        int side_x = g_dst.x + g_dst.w - (int)((long long)g_dst.w * ZOOM_UI_RIGHT / w);
        int bot_y  = g_dst.y + g_dst.h - (int)((long long)g_dst.h * ZOOM_UI_BOTTOM / h);
        if (x >= side_x || y >= bot_y) {
            *gx = (int)((long long)(x - g_dst.x) * w / g_dst.w);
            *gy = (int)((long long)(y - g_dst.y) * h / g_dst.h);
        } else if (g_view.w > 0 && g_view.h > 0) {
            *gx = (int)((long long)(x - g_view.x) * (w - ZOOM_UI_RIGHT) / g_view.w);
            *gy = (int)((long long)(y - g_view.y) * (h - ZOOM_UI_BOTTOM) / g_view.h);
            if (*gx < 0) *gx = 0;
            if (*gy < 0) *gy = 0;
            if (*gx > w - ZOOM_UI_RIGHT - 1) *gx = w - ZOOM_UI_RIGHT - 1;
            if (*gy > h - ZOOM_UI_BOTTOM - 1) *gy = h - ZOOM_UI_BOTTOM - 1;
        } else { *gx = x, *gy = y; return; }
    } else {
        SDL_Rect v = g_view.w > 0 && g_view.h > 0 ? g_view : g_dst;
        if (v.w <= 0 || v.h <= 0) { *gx = x, *gy = y; return; }
        *gx = (int)((long long)(x - v.x) * w / v.w);
        *gy = (int)((long long)(y - v.y) * h / v.h);
    }
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    if (is_touch) {
        /* Keep touch coordinates off the 1-pixel outer border so RA2 does not
         * trigger continuous edge-scrolling (AutoScroll) when tapping near edges. */
        int min_x = w > 4 ? 2 : 0, max_x = w > 4 ? w - 3 : w - 1;
        int min_y = h > 4 ? 2 : 0, max_y = h > 4 ? h - 3 : h - 1;
        if (*gx < min_x) *gx = min_x;
        if (*gy < min_y) *gy = min_y;
        if (*gx > max_x) *gx = max_x;
        if (*gy > max_y) *gy = max_y;
        return;
    }
    /* Physical mouse / trackpad on iPad: reaching or hovering near screen borders
     * must reach 0 / w-1 / h-1 to engage edge scrolling in ScrollClass. */
    if (w > 2) {
        if (*gx <= 1) *gx = 0;
        else if (*gx >= w - 2) *gx = w - 1;
    } else {
        if (*gx < 0) *gx = 0;
        else if (*gx >= w) *gx = w > 0 ? w - 1 : 0;
    }
    if (h > 2) {
        if (*gy <= 1) *gy = 0;
        else if (*gy >= h - 2) *gy = h - 1;
    } else {
        if (*gy < 0) *gy = 0;
        else if (*gy >= h) *gy = h > 0 ? h - 1 : 0;
    }
#else
    if (*gx < 0) *gx = 0;
    if (*gy < 0) *gy = 0;
    if (*gx >= w) *gx = w - 1;
    if (*gy >= h) *gy = h - 1;
#endif
}

static void to_game(int x, int y, int *gx, int *gy) {
    to_game_ex(x, y, gx, gy, 0);
}

static void to_game_touch(int x, int y, int *gx, int *gy) {
    to_game_ex(x, y, gx, gy, 1);
}

#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
static int is_touch_hud_active(void) {
    extern __attribute__((weak)) int host_is_in_battle(void);
    extern int hle_is_dialog_active(void);
    extern int (*hle_screen_cursor_hook)(void);
    extern int hle_bink_fullscreen_movie_playing(void);

    if (host_is_in_battle && !host_is_in_battle()) return 0;
    if (hle_is_dialog_active && hle_is_dialog_active()) return 0;
    if (g_menu_depth) return 0;
    if (hle_screen_cursor_hook && hle_screen_cursor_hook()) return 0;
    if (hle_bink_fullscreen_movie_playing && hle_bink_fullscreen_movie_playing()) return 0;
    return 1;
}

/* Version switch is a button inside the main menu (dialog 0xE2), drawn in the
 * menu's button column; it hides in a battle, movies and other dialogs. */
static int modeswitch_available(void) {
    extern __attribute__((weak)) int host_is_in_battle(void);
    extern int hle_bink_fullscreen_movie_playing(void);
    if (hle_bink_fullscreen_movie_playing && hle_bink_fullscreen_movie_playing()) return 0;
    if (host_is_in_battle && host_is_in_battle()) return 0;
    if (hle_active_dialog_resource() != 0xE2) return 0;
    return 1;
}
#else
static inline int is_touch_hud_active(void) { return 0; }
static inline int modeswitch_available(void) { return 0; }
#endif

/* ---- YiFei original-port signature ----
 * Drawn by the native renderer (not by game/mod files), so a repackaged IPA
 * cannot remove it by editing mix/ini data. The Info.plist marker is checked
 * at runtime too: if someone strips the credit from the bundle, the watermark
 * switches to the warning wording. */
static TTF_Font *g_brand_font, *g_brand_sub_font;
static int g_brand_font_px, g_brand_sub_px;
static SDL_Texture *g_brand_tex, *g_brand_sub_tex;
static int g_brand_tw, g_brand_th, g_brand_sw, g_brand_sh;
static int g_brand_cache_tampered = -1, g_brand_cache_main = -1;

static int brand_integrity_ok(void) {
    static int cached = -1;
    if (cached >= 0) return cached == 0;
    cached = 1;                                          /* 1 = signature missing/modified */
#if defined(__APPLE__) && (TARGET_OS_IPHONE)
    char exe[4096];
    uint32_t sz = sizeof exe;
    int got = _NSGetExecutablePath(exe, &sz);
    if (got == 0) {
        char *slash = strrchr(exe, '/');
        if (slash) {
            *slash = 0;
            char plist[4300];
            snprintf(plist, sizeof plist, "%s/Info.plist", exe);
            FILE *f = fopen(plist, "rb");
            if (f) {
                char buf[32768];
                size_t n = fread(buf, 1, sizeof buf - 1, f);
                fclose(f);
                /* Info.plist in the bundle is a binary plist: scan raw bytes,
                 * not a C string (it contains NULs before the values). */
                static const char marker[] = "YiFei-Original-Port-2026";
                if (n >= sizeof(marker) - 1 &&
                    memmem(buf, n, marker, sizeof(marker) - 1) &&
                    memmem(buf, n, "YiFei", 5)) cached = 0;
            }
        }
    }
    if (cached != 0)
        fprintf(stderr, "[brand] Info.plist signature missing or modified\n");
    fprintf(stderr, "[brand] %s\n", cached == 0 ? "YiFei original port signature OK" : "WARNING: YiFei signature missing/modified");
#else
    cached = 0;
#endif
    return cached == 0;
}

static SDL_Texture *brand_make_tex(const char *txt, int px, TTF_Font **font, int *cur_px, int *out_w, int *out_h) {
    if (!(TTF_WasInit() || TTF_Init() == 0)) return NULL;
    if (!*font || *cur_px != px) {
        const char *path = hle_font_file("MS Sans Serif", 0, 0);
        if (!path) return NULL;
        if (*font) TTF_CloseFont(*font);
        *font = TTF_OpenFont(path, px);
        *cur_px = px;
        if (!*font) return NULL;
    }
    SDL_Surface *s = TTF_RenderUTF8_Blended(*font, txt, (SDL_Color){ 255, 255, 255, 255 });
    if (!s) return NULL;
    SDL_Texture *t = SDL_CreateTextureFromSurface(g_ren, s);
    *out_w = s->w, *out_h = s->h;
    SDL_FreeSurface(s);
    return t;
}

static void brand_draw_one(SDL_Renderer *ren, SDL_Texture *t, int tw, int th, int x, int y,
                           Uint8 r, Uint8 g, Uint8 b, Uint8 a, int outline) {
    if (!t) return;
    SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    if (outline > 0) {
        static const int dirs[8][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 },
                                        { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
        SDL_SetTextureColorMod(t, 110, 0, 0);
        SDL_SetTextureAlphaMod(t, 235);
        for (int i = 0; i < 8; i++) {
            SDL_Rect o = { x + dirs[i][0] * outline, y + dirs[i][1] * outline, tw, th };
            SDL_RenderCopy(ren, t, NULL, &o);
        }
        SDL_SetTextureColorMod(t, 0, 0, 0);
        SDL_SetTextureAlphaMod(t, 255);
        for (int i = 0; i < 4; i++) {
            SDL_Rect o = { x + dirs[i][0] * (outline + 1), y + dirs[i][1] * (outline + 1), tw, th };
            SDL_RenderCopy(ren, t, NULL, &o);
        }
    }
    SDL_SetTextureColorMod(t, r, g, b);
    SDL_SetTextureAlphaMod(t, a);
    SDL_Rect dst = { x, y, tw, th };
    SDL_RenderCopy(ren, t, NULL, &dst);
    SDL_SetTextureColorMod(t, 255, 255, 255);
    SDL_SetTextureAlphaMod(t, 255);
}

static void brand_draw(SDL_Renderer *ren, int ww, int wh) {
    if (!ren) return;
    int ok = brand_integrity_ok();
    int main_menu = (hle_active_dialog_resource && hle_active_dialog_resource() == 0xE2);
    int px = main_menu ? wh / 13 : wh / 34;
    if (px < 22) px = 22;
    if (px > 150) px = 150;
    int subpx = px / 3;
    if (subpx < 11) subpx = 11;
    if (px != g_brand_font_px || subpx != g_brand_sub_px || ok != (g_brand_cache_tampered == 0) || main_menu != g_brand_cache_main || !g_brand_tex) {
        if (g_brand_tex) { SDL_DestroyTexture(g_brand_tex); g_brand_tex = NULL; }
        if (g_brand_sub_tex) { SDL_DestroyTexture(g_brand_sub_tex); g_brand_sub_tex = NULL; }
        g_brand_tex = brand_make_tex(ok ? "YiFei" : "YiFei ORIGINAL", px, &g_brand_font, &g_brand_font_px, &g_brand_tw, &g_brand_th);
        g_brand_sub_tex = brand_make_tex(ok ? "iOS PORT · ORIGINAL BY YIFEI" : "UNAUTHORIZED CREDIT MODIFICATION", subpx,
                                         &g_brand_sub_font, &g_brand_sub_px, &g_brand_sw, &g_brand_sh);
        g_brand_cache_tampered = ok ? 0 : 1;
        g_brand_cache_main = main_menu;
    }
    int x = ww / 55;
    int y = wh - g_brand_th - g_brand_sh - wh / 16 - 8;
    if (y < 8) y = 8;
    int outline = px / 12;
    if (outline < 2) outline = 2;
    brand_draw_one(ren, g_brand_tex, g_brand_tw, g_brand_th, x, y, 255, ok ? 255 : 210, ok ? 255 : 210, 245, outline);
    if (g_brand_sub_tex)
        brand_draw_one(ren, g_brand_sub_tex, g_brand_sw, g_brand_sh, x + 2, y + g_brand_th + 2,
                       ok ? 255 : 255, ok ? 230 : 190, ok ? 230 : 190, 225, 1);
}

/* Short click feedback shown at the virtual pointer for left / right click. */
static int g_fb_x, g_fb_y;
static uint32_t g_fb_until = 0;
static int g_fb_right = 0;

static void show_click_feedback(int gx, int gy, int right) {
    if (g_src_w <= 0 || g_src_h <= 0 || g_dst.w <= 0 || g_dst.h <= 0) return;
    game_to_screen(gx, gy, &g_fb_x, &g_fb_y);
    g_fb_right = right;
    g_fb_until = hle_ticks_ms() + 200;
    g_shown_seq = ~0u;
}

static void present(void) {
    const uint8_t *px;
    const uint32_t *pal;
    int w, h, pitch, bpp;
    unsigned seq;
    pal = NULL;
    if (!hle_dd_frame(&px, &w, &h, &pitch, &bpp, &pal, &seq) && !hle_gdi_window_frame(&px, &w, &h, &pitch, &bpp, &seq)) return;
    uint32_t now = hle_ticks_ms();
    g_src_w = w, g_src_h = h;
    if (seq == g_shown_seq && now - g_last_present < 250) return;
    if (now - g_last_present < PRESENT_MIN_MS) return;
    g_shown_seq = seq, g_last_present = now;
    if (hle_screen_frame_hook) hle_screen_frame_hook(px, w, h, pitch, bpp);
    if (!g_ren) return;
    int hd = 0;
    if (bpp == 16 && hle_screen_compose_hook) {
        if (g_hd_n < (size_t)w * h * 4) { free(g_hd); g_hd_n = (size_t)w * h * 4; g_hd = (uint32_t *)malloc(g_hd_n * 4); }
        hd = g_hd && hle_screen_compose_hook(px, pitch, w, h, g_hd);
    }
    int fmt = bpp == 16 && !hd ? SDL_PIXELFORMAT_RGB565 : SDL_PIXELFORMAT_RGB888;
    int tw = hd ? 2 * w : w, th = hd ? 2 * h : h;
    if (!g_tex || g_tex_w != tw || g_tex_h != th || g_tex_fmt != fmt) {
        if (g_tex) SDL_DestroyTexture(g_tex);
        g_tex = SDL_CreateTexture(g_ren, (Uint32)fmt, SDL_TEXTUREACCESS_STREAMING, tw, th);
        g_tex_w = tw, g_tex_h = th, g_tex_fmt = fmt;
    }
    if (hd) {
        SDL_UpdateTexture(g_tex, NULL, g_hd, tw * 4);
    } else if (bpp == 8) {
        if (g_conv_n < (size_t)w * h) { free(g_conv); g_conv_n = (size_t)w * h; g_conv = (uint32_t *)malloc(g_conv_n * 4); }
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                uint32_t e = pal ? pal[px[(size_t)y * pitch + x]] : 0;   /* PALETTEENTRY r, g, b */
                g_conv[(size_t)y * w + x] = 0xFF000000u | (e & 0xFF) << 16 | (e & 0xFF00) | (e >> 16 & 0xFF);
            }
        SDL_UpdateTexture(g_tex, NULL, g_conv, w * 4);
    } else {
        SDL_UpdateTexture(g_tex, NULL, px, pitch);
    }
    int ww, wh;
    SDL_GetRendererOutputSize(g_ren, &ww, &wh);
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    if (ios_display_is_duo_closed()) return;
    {
        static int last_ww, last_wh, last_gw, last_gh;
        int winw = 0, winh = 0;
        if (g_win) SDL_GetWindowSize(g_win, &winw, &winh);
        if (ww != last_ww || wh != last_wh || w != last_gw || h != last_gh) {
            fprintf(stderr, "[screen] fill: window %dx%d, renderer %dx%d, game %dx%d\n", winw, winh, ww, wh, w, h);
            last_ww = ww; last_wh = wh; last_gw = w; last_gh = h;
        }
    }

    /* Dynamic device-agnostic aspect ratio handling:
     * If the DirectDraw buffer aspect ratio matches the window within 8%,
     * this is native in-game widescreen: fill the whole display (zero distortion, zero bars).
     * Otherwise (e.g. 4:3 menus or classic 640x400 cutscenes), center with pillarbox. */
    double buf_ratio = (double)w / (double)h;
    double win_ratio = (double)ww / (double)wh;
    double ratio_diff = buf_ratio > win_ratio ? (buf_ratio - win_ratio) : (win_ratio - buf_ratio);

    if (ratio_diff < 0.08) {
        g_dst.x = 0;
        g_dst.y = 0;
        g_dst.w = ww;
        g_dst.h = wh;
    } else {
        if ((long long)ww * h > (long long)wh * w) g_dst.h = wh, g_dst.w = (int)((long long)wh * w / h);
        else g_dst.w = ww, g_dst.h = (int)((long long)ww * h / w);
        g_dst.x = (ww - g_dst.w) / 2;
        g_dst.y = (wh - g_dst.h) / 2;
    }
#else
    if ((long long)ww * h > (long long)wh * w) g_dst.h = wh, g_dst.w = (int)((long long)wh * w / h);
    else g_dst.w = ww, g_dst.h = (int)((long long)ww * h / w);
    if (g_mode == 4) {                                   /* integer: whole multiples of the game's size */
        int k = ww / w < wh / h ? ww / w : wh / h;
        if (k < 1) k = 1;
        g_dst.w = w * k, g_dst.h = h * k;
    }
    g_dst.x = (ww - g_dst.w) / 2, g_dst.y = (wh - g_dst.h) / 2;
#endif
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    if (g_zoom > 1.001f && !is_touch_hud_active()) { g_zoom = 1.0f; g_zoom_cx = g_zoom_cy = 0.5f; }
#endif
    view_update();
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    SDL_RenderSetClipRect(g_ren, NULL);
    SDL_Rect vpr = { 0, 0, ww, wh };
    SDL_RenderSetViewport(g_ren, &vpr);
#else
    SDL_RenderSetViewport(g_ren, NULL);
#endif
    SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 255);
    SDL_RenderClear(g_ren);
#if !(defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE))
    if (g_bars && (g_view.w < ww || g_view.h < wh)) {     /* the bars: the picture, tiny then stretched, dark */
        if (!g_small) g_small = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, 24, 15);
        if (g_small) {
            SDL_SetTextureScaleMode(g_tex, SDL_ScaleModeLinear);
            SDL_SetRenderTarget(g_ren, g_small);
            SDL_RenderCopy(g_ren, g_tex, NULL, NULL);
            SDL_SetRenderTarget(g_ren, NULL);
            SDL_SetTextureScaleMode(g_small, SDL_ScaleModeLinear);
            SDL_SetTextureColorMod(g_small, 90, 90, 90);
            SDL_RenderCopy(g_ren, g_small, NULL, NULL);
        }
    }
#endif
    if (g_zoom > 1.001f && zoom_has_ui()) {
        /* Pinch zoom: scale only the battlefield; keep the sidebar and bottom
         * command bar unscaled and clickable in their original positions. */
        int ui_r = ZOOM_UI_RIGHT, ui_b = ZOOM_UI_BOTTOM;
        int tx = w > 0 ? tw / w : 1; if (tx < 1) tx = 1;
        int ty = h > 0 ? th / h : 1; if (ty < 1) ty = 1;
        SDL_Rect st = { 0, 0, (w - ui_r) * tx, (h - ui_b) * ty };
        SDL_SetTextureScaleMode(g_tex, SDL_ScaleModeLinear);
        SDL_RenderCopy(g_ren, g_tex, &st, &g_view);
        int split_x = g_dst.x + (int)((long long)g_dst.w * (w - ui_r) / w);
        int split_y = g_dst.y + (int)((long long)g_dst.h * (h - ui_b) / h);
        SDL_Rect sb = { 0, (h - ui_b) * ty, (w - ui_r) * tx, ui_b * ty };
        SDL_Rect db = { g_dst.x, split_y, split_x - g_dst.x, g_dst.y + g_dst.h - split_y };
        SDL_RenderCopy(g_ren, g_tex, &sb, &db);
        SDL_Rect ss = { (w - ui_r) * tx, 0, ui_r * tx, h * ty };
        SDL_Rect ds = { split_x, g_dst.y, g_dst.x + g_dst.w - split_x, g_dst.h };
        SDL_RenderCopy(g_ren, g_tex, &ss, &ds);
    } else {
        int sharp = g_mode == 0 || g_mode == 2;
        int k = g_view.w / tw < g_view.h / th ? g_view.w / tw : g_view.h / th;
        if (sharp && k >= 1 && (tw * k != g_view.w || th * k != g_view.h)) {
            if (!g_pre || g_pre_w != tw * k || g_pre_h != th * k) {
                if (g_pre) SDL_DestroyTexture(g_pre);
                g_pre = SDL_CreateTexture(g_ren, SDL_PIXELFORMAT_RGB888, SDL_TEXTUREACCESS_TARGET, tw * k, th * k);
                g_pre_w = tw * k, g_pre_h = th * k;
            }
        }
        if (sharp && k >= 1 && g_pre && (tw * k != g_view.w || th * k != g_view.h)) {
            SDL_SetTextureScaleMode(g_tex, SDL_ScaleModeNearest);
            SDL_SetRenderTarget(g_ren, g_pre);
            SDL_RenderCopy(g_ren, g_tex, NULL, NULL);
            SDL_SetRenderTarget(g_ren, NULL);
            SDL_SetTextureScaleMode(g_pre, SDL_ScaleModeLinear);
            SDL_RenderCopy(g_ren, g_pre, NULL, &g_view);
        } else {
            SDL_SetTextureScaleMode(g_tex, (g_mode == 1 || (g_mode == 0 && k < 1)) ? SDL_ScaleModeLinear : SDL_ScaleModeNearest);
            SDL_RenderCopy(g_ren, g_tex, NULL, &g_view);
        }
    }
    if (g_zoom <= 1.001f && g_mode == 2 && g_view.h >= 2 * h) {                /* crt: the lower third of every game row darker */
        SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(g_ren, 0, 0, 0, 96);
        for (int y = 0; y < h; y++) {
            int y0 = g_view.y + (int)((long long)(3 * y + 2) * g_view.h / (3 * h)), y1 = g_view.y + (int)((long long)(y + 1) * g_view.h / h);
            SDL_Rect r = { g_view.x, y0, g_view.w, y1 > y0 ? y1 - y0 : 1 };
            SDL_RenderFillRect(g_ren, &r);
        }
        SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_NONE);
    }
    if (g_menu_depth) menu_draw();
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    int hud_active = is_touch_hud_active();
    if (hud_active && g_ren && g_win) {
        update_touch_hud_layout(ww, wh);
        int scale = (ww >= 2000 || wh >= 1500) ? 3 : (ww >= 1000 ? 2 : 1);
        MobileTouchHud_Draw(g_ren, &g_touch_hud, scale);
    }
    if (g_ren) {
        hle_cheats_draw(g_ren, ww, wh);
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
        if (modeswitch_available())
            hle_modeswitch_draw(g_ren, ww, wh);
#endif
        brand_draw(g_ren, ww, wh);
    }
    if (g_fb_until && g_ren) {
        if (hle_ticks_ms() < g_fb_until) {
            int rad = (ww >= 2000 || wh >= 1500) ? 22 : (ww >= 1000 ? 15 : 10);
            int cx = g_fb_x, cy = g_fb_y;
            int pts[10] = { cx, cy - rad, cx + rad, cy, cx, cy + rad, cx - rad, cy, cx, cy - rad };
            SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_BLEND);
            if (g_fb_right) SDL_SetRenderDrawColor(g_ren, 255, 200, 64, 235);
            else SDL_SetRenderDrawColor(g_ren, 255, 255, 255, 235);
            for (int pass = 0; pass < 2; pass++)
                SDL_RenderDrawLines(g_ren, (SDL_Point[]){
                    { pts[0], pts[1] + pass }, { pts[2], pts[3] + pass },
                    { pts[4], pts[5] + pass }, { pts[6], pts[7] + pass },
                    { pts[8], pts[9] + pass } }, 5);
            SDL_SetRenderDrawBlendMode(g_ren, SDL_BLENDMODE_NONE);
            g_shown_seq = ~0u;
        } else {
            g_fb_until = 0;
            g_shown_seq = ~0u;
        }
    }
#endif
    SDL_RenderPresent(g_ren);
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    static int s_mobile_frames = 0;
    s_mobile_frames++;
    const char *ss_path = getenv("RA2_SCREENSHOT_PATH");
    const char *ss_frame_str = getenv("RA2_SCREENSHOT_FRAME");
    int target_frame = ss_frame_str ? atoi(ss_frame_str) : 100;
    if (ss_path && s_mobile_frames == target_frame) {
        ios_display_save_screenshot(ss_path);
    }
#endif
}

/* Who shows the cursor. A DirectDraw game draws its own into the picture, so
 * by default the window has none. A game whose menus are Win32 dialogs (Red
 * Alert 2) uses the Windows cursor there: its host's hook says when, and the
 * window shows the cursor the game set, built from its resources. */
int (*hle_screen_cursor_hook)(void);
int (*hle_screen_key_hook)(int sdl_scancode, int down);
int (*hle_screen_pan_hook)(float dx, float dy);

/* The window's title, for a host that shows what is playing (a mod). */
void hle_screen_title(const char *title) { if (g_win) SDL_SetWindowTitle(g_win, title); }

static SDL_Cursor *sdl_cursor_from(const hle_cursor_image_t *img) {
    /* Windows' AND/XOR masks to SDL's mask/data: AND 0 is opaque (XOR 0 black,
     * 1 white); AND 1 is transparent (XOR 1 inverts). */
    uint8_t data[128], mask[128];
    for (int i = 0; i < 128; i++) {
        mask[i] = (uint8_t)~img->and_mask[i];
        data[i] = (uint8_t)((~img->xor_mask[i] & mask[i]) | (img->xor_mask[i] & img->and_mask[i]));
    }
    return SDL_CreateCursor(data, mask, 32, 32, img->hot_x, img->hot_y);
}

static void update_cursor(void) {
    static int was_shown = 0;
    static uint32_t was_handle;
    static SDL_Cursor *made;
    int show = g_menu_depth || (hle_screen_cursor_hook && hle_screen_cursor_hook());
    uint32_t handle = g_menu_depth ? 0 : hle_current_cursor();   /* over a menu, the system arrow */
    if (show == was_shown && (!show || handle == was_handle)) return;
    if (show && handle != was_handle) {
        const hle_cursor_image_t *img = hle_cursor_image(handle);
        SDL_Cursor *c = img ? sdl_cursor_from(img) : NULL;
        SDL_SetCursor(c ? c : SDL_GetDefaultCursor());
        if (made) SDL_FreeCursor(made);
        made = c;
        was_handle = handle;
    }
    if (show != was_shown) SDL_ShowCursor(show ? SDL_ENABLE : SDL_DISABLE);
    fprintf(stderr, "[screen] cursor: %s\n", !show ? "drawn by the game" : made ? "the game's, from its resources" : "the system arrow");
    was_shown = show;
}

/* ---- the popup menu (hle_screen_menu) ----
 * Drawn over the picture in the renderer's pixels, in a desktop menu's look:
 * light rows, a blue highlight, a check mark, a submenu's arrow. */
#define MENU_LEVELS 4
static struct { const hle_menu_item_t *items; int n, x, y, w, h, sel; } g_menu[MENU_LEVELS];
static void (*g_menu_chosen)(int id);
static TTF_Font *g_menu_font;
static int g_menu_scale, g_menu_eat_up;                  /* renderer pixels per window point; the closing click's release */

static int menu_ok(const hle_menu_item_t *it) { return it->label && (it->sub || it->id); }
static int menu_item_h(const hle_menu_item_t *it) {
    return it->label ? TTF_FontHeight(g_menu_font) + 8 * g_menu_scale : 7 * g_menu_scale;
}
static int menu_text_w(const char *s) {
    int w = 0, h;
    if (s && *s) TTF_SizeUTF8(g_menu_font, s, &w, &h);
    return w;
}
static void menu_dirty(void) { g_shown_seq = ~0u; }
static void menu_close(void) { g_menu_depth = 0; menu_dirty(); }

/* Level l at (x, y), kept inside the window: a submenu that would leave it
 * on the right opens to its parent's left instead. */
static void menu_place(int l, int x, int y) {
    int pw, ph, s = g_menu_scale, w = 0, h = 2 * s;
    SDL_GetRendererOutputSize(g_ren, &pw, &ph);
    for (int i = 0; i < g_menu[l].n; i++) {
        const hle_menu_item_t *it = &g_menu[l].items[i];
        int iw = menu_text_w(it->label) + (it->hint ? menu_text_w(it->hint) + 32 * s : 0);
        if (iw > w) w = iw;
        h += menu_item_h(it);
    }
    w += 2 * 26 * s;                                     /* the check's column and the arrow's */
    if (x + w > pw) x = l ? g_menu[l - 1].x - w : pw - w;
    if (y + h > ph) y = ph - h;
    g_menu[l].x = x < 0 ? 0 : x, g_menu[l].y = y < 0 ? 0 : y, g_menu[l].w = w, g_menu[l].h = h, g_menu[l].sel = -1;
}
static int menu_row_y(int l, int row) {
    int y = g_menu[l].y + g_menu_scale;
    for (int i = 0; i < row; i++) y += menu_item_h(&g_menu[l].items[i]);
    return y;
}
static int menu_first(int l, int from, int step) {      /* the next item that can be chosen, or -1 */
    for (int k = 0, i = from; k < g_menu[l].n; k++) {
        i = (i + step + g_menu[l].n) % g_menu[l].n;
        if (menu_ok(&g_menu[l].items[i])) return i;
    }
    return -1;
}
/* Row `row` of level l is highlighted: its submenu opens, any deeper closes. */
static void menu_select(int l, int row) {
    const hle_menu_item_t *it = &g_menu[l].items[row];
    g_menu[l].sel = row, g_menu_depth = l + 1;
    if (it->sub && it->nsub > 0 && l + 1 < MENU_LEVELS) {
        g_menu[l + 1].items = it->sub, g_menu[l + 1].n = it->nsub;
        menu_place(l + 1, g_menu[l].x + g_menu[l].w - 2 * g_menu_scale, menu_row_y(l, row) - g_menu_scale);
        g_menu_depth = l + 2;
    }
    menu_dirty();
}
static void menu_choose(int l, int row) {
    const hle_menu_item_t *it = &g_menu[l].items[row];
    if (!menu_ok(it)) return;
    if (it->sub) {                                       /* into the submenu, its first item */
        menu_select(l, row);
        if (g_menu_depth == l + 2) g_menu[l + 1].sel = menu_first(l + 1, -1, 1);
        return;
    }
    void (*chosen)(int) = g_menu_chosen;
    menu_close();
    fprintf(stderr, "[screen] menu: %s\n", it->label);
    if (chosen) chosen(it->id);
}
static int menu_hit(int x, int y, int *row) {           /* the deepest level under (x, y), or -1 */
    for (int l = g_menu_depth - 1; l >= 0; l--) {
        if (x < g_menu[l].x || x >= g_menu[l].x + g_menu[l].w || y < g_menu[l].y || y >= g_menu[l].y + g_menu[l].h) continue;
        int ry = g_menu[l].y + g_menu_scale;
        *row = -1;
        for (int i = 0; i < g_menu[l].n && *row < 0; i++) {
            ry += menu_item_h(&g_menu[l].items[i]);
            if (y < ry) *row = i;
        }
        return l;
    }
    return -1;
}
static void menu_key(SDL_Scancode sc) {
    int l = g_menu_depth - 1, sel = g_menu[l].sel;
    if (sc == SDL_SCANCODE_ESCAPE) { if (l) g_menu_depth = l, menu_dirty(); else menu_close(); }
    else if (sc == SDL_SCANCODE_F10) menu_close();
    else if (sc == SDL_SCANCODE_UP || sc == SDL_SCANCODE_DOWN) {
        int to = menu_first(l, sel < 0 && sc == SDL_SCANCODE_UP ? 0 : sel, sc == SDL_SCANCODE_UP ? -1 : 1);
        if (to >= 0) g_menu[l].sel = to, g_menu_depth = l + 1, menu_dirty();
    }
    else if (sc == SDL_SCANCODE_LEFT && l) g_menu_depth = l, menu_dirty();
    else if (sel >= 0 && ((sc == SDL_SCANCODE_RIGHT && g_menu[l].items[sel].sub) ||
                          sc == SDL_SCANCODE_RETURN || sc == SDL_SCANCODE_KP_ENTER || sc == SDL_SCANCODE_SPACE))
        menu_choose(l, sel);
}
/* An event while the menu is open: the menu's, never the game's. */
static int menu_event(const SDL_Event *e) {
    int x, y, row = -1, l, pw, ph, ww, wh;
    switch (e->type) {
    case SDL_MOUSEMOTION: case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
        x = e->type == SDL_MOUSEMOTION ? e->motion.x : e->button.x;
        y = e->type == SDL_MOUSEMOTION ? e->motion.y : e->button.y;
        SDL_GetRendererOutputSize(g_ren, &pw, &ph);
        SDL_GetWindowSize(g_win, &ww, &wh);
        if (ww > 0 && wh > 0) x = x * pw / ww, y = y * ph / wh;
        l = menu_hit(x, y, &row);
        if (e->type == SDL_MOUSEMOTION) { if (l >= 0 && row >= 0 && g_menu[l].sel != row) menu_select(l, row); }
        else if (e->type == SDL_MOUSEBUTTONDOWN) {
            g_menu_eat_up = 1;                           /* a click that closes the menu: its release isn't the game's */
            if (l < 0) menu_close(); else if (row >= 0) menu_choose(l, row);
        } else g_menu_eat_up = 0;
        return 1;
    case SDL_KEYDOWN: menu_key(e->key.keysym.scancode); return 1;
    case SDL_KEYUP: case SDL_TEXTINPUT: case SDL_MOUSEWHEEL: return 1;
    default: return 0;
    }
}

static void menu_text(const char *s, int x, int y, SDL_Color c) {
    SDL_Surface *t = s && *s ? TTF_RenderUTF8_Blended(g_menu_font, s, c) : NULL;
    if (!t) return;
    SDL_Texture *tx = SDL_CreateTextureFromSurface(g_ren, t);   /* ponytail: made each frame; a cache if a menu ever grows long */
    SDL_Rect r = { x, y, t->w, t->h };
    if (tx) SDL_RenderCopy(g_ren, tx, NULL, &r), SDL_DestroyTexture(tx);
    SDL_FreeSurface(t);
}
static void menu_lines(const int *pts, int n, int dx, int dy) {   /* a stroke two pixels wide per scale */
    for (int t = 0; t < 2 * g_menu_scale; t++)
        for (int i = 0; i + 3 < 2 * n; i += 2)
            SDL_RenderDrawLine(g_ren, dx + pts[i] * g_menu_scale, dy + pts[i + 1] * g_menu_scale + t,
                               dx + pts[i + 2] * g_menu_scale, dy + pts[i + 3] * g_menu_scale + t);
}
static void menu_draw(void) {
    int s = g_menu_scale, fh = TTF_FontHeight(g_menu_font);
    for (int l = 0; l < g_menu_depth; l++) {
        SDL_Rect box = { g_menu[l].x, g_menu[l].y, g_menu[l].w, g_menu[l].h };
        SDL_SetRenderDrawColor(g_ren, 242, 242, 242, 255);
        SDL_RenderFillRect(g_ren, &box);
        SDL_SetRenderDrawColor(g_ren, 150, 150, 150, 255);
        SDL_RenderDrawRect(g_ren, &box);
        int y = g_menu[l].y + s;
        for (int i = 0; i < g_menu[l].n; i++) {
            const hle_menu_item_t *it = &g_menu[l].items[i];
            int h = menu_item_h(it), x = g_menu[l].x;
            if (!it->label) {
                SDL_SetRenderDrawColor(g_ren, 200, 200, 200, 255);
                SDL_Rect sep = { x + 8 * s, y + h / 2, g_menu[l].w - 16 * s, s };
                SDL_RenderFillRect(g_ren, &sep);
                y += h;
                continue;
            }
            int lit = i == g_menu[l].sel && menu_ok(it);
            SDL_Color c = lit ? (SDL_Color){ 255, 255, 255, 255 } : menu_ok(it) ? (SDL_Color){ 20, 20, 20, 255 }
                                                                               : (SDL_Color){ 150, 150, 150, 255 };
            if (lit) {
                SDL_Rect r = { x + 2 * s, y, g_menu[l].w - 4 * s, h };
                SDL_SetRenderDrawColor(g_ren, 0, 103, 192, 255);
                SDL_RenderFillRect(g_ren, &r);
            }
            SDL_SetRenderDrawColor(g_ren, c.r, c.g, c.b, 255);
            int mid = y + h / 2;
            if (it->checked) { static const int tick[] = { 9, 0, 12, 3, 18, -4 }; menu_lines(tick, 3, x, mid - s); }
            if (it->sub) { static const int arrow[] = { 0, -4, 4, 0, 0, 4 }; menu_lines(arrow, 3, x + g_menu[l].w - 16 * s, mid - s); }
            menu_text(it->label, x + 26 * s, y + (h - fh) / 2, c);
            if (it->hint) menu_text(it->hint, x + g_menu[l].w - 26 * s - menu_text_w(it->hint), y + (h - fh) / 2, c);
            y += h;
        }
    }
}

int hle_screen_menu_open(void) { return g_menu_depth > 0; }

/* The size of the display the window is on (the first, before it opens):
 * SDL's desktop mode, in points, so a Retina Mac's logical size. */
int hle_screen_desktop(int *w, int *h) {
    SDL_DisplayMode m;
    int i = g_win ? SDL_GetWindowDisplayIndex(g_win) : 0;
    if (!SDL_WasInit(SDL_INIT_VIDEO) || SDL_GetDesktopDisplayMode(i < 0 ? 0 : i, &m) != 0) return 0;
    *w = m.w, *h = m.h;
    return 1;
}
void hle_screen_menu(const hle_menu_item_t *items, int n, void (*chosen)(int id)) {
    int pw, ph, ww, wh, mx, my;
    if (!g_ren || !items || n <= 0) return;
    SDL_GetRendererOutputSize(g_ren, &pw, &ph);
    SDL_GetWindowSize(g_win, &ww, &wh);
    int scale = ww > 0 && pw >= 2 * ww ? 2 : 1;          /* ponytail: 1x or 2x; a fractional HiDPI scale gets 1x */
    if (!g_menu_font || scale != g_menu_scale) {
        const char *path = TTF_WasInit() || TTF_Init() == 0 ? hle_font_file("MS Sans Serif", 0, 0) : NULL;
        if (g_menu_font) TTF_CloseFont(g_menu_font);
        g_menu_font = path ? TTF_OpenFont(path, 16 * scale) : NULL;
        g_menu_scale = scale;
        if (!g_menu_font) { fprintf(stderr, "[screen] no font for the menu: install fonts-liberation\n"); return; }
    }
    SDL_GetMouseState(&mx, &my);
    if (ww > 0 && wh > 0) mx = mx * pw / ww, my = my * ph / wh;
    g_menu[0].items = items, g_menu[0].n = n;
    menu_place(0, mx, my);
    g_menu_depth = 1, g_menu_chosen = chosen, g_menu_eat_up = 0;
    menu_dirty();
}

/* Mobile Multitouch and Tactical HUD System */
#include "mobile_touch_gesture.h"
#include "mobile_rubber_band.h"
#include "mobile_pan.h"

static MobileTouchGesture g_touch_gesture;
static MobilePanState g_touch_pan;
static int g_touch_inited = 0;
typedef struct { int64_t id; float x, y; } ScreenTouch;
static ScreenTouch g_touch_pts[8];
static int g_touch_n;
/* Two-finger gestures are deliberate actions:
 *  - both fingers must start on the battlefield (not on HUD/sidebar/menu) and
 *    be at least ~36pt apart;
 *  - neither pan nor zoom starts until both fingers have really moved;
 *  - a short dead-zone must be crossed before the gesture arms;
 *  - one gesture is either PAN or PINCH for its whole lifetime, never both,
 *    and PINCH never pans the viewport.
 * This prevents small accidental two-finger contacts from moving the map or
 * jittering the zoom. */
enum { TWO_NONE = 0, TWO_PAN = 1, TWO_PINCH = 2 };
static int g_two_mode;
static int g_two_allowed;
static int64_t g_two_f1 = -1, g_two_f2 = -1;
static float g_two_sx1, g_two_sy1, g_two_sx2, g_two_sy2;
static float g_two_start_mx, g_two_start_my, g_two_start_dist;
static float g_two_prev_mx, g_two_prev_my;
static float g_two_pinch_base_dist, g_two_pinch_base_zoom;
static float g_two_pinch_anchor_x, g_two_pinch_anchor_y;
static int screen_pan_delta_emit(void *ctx, float dx, float dy);
static void mobile_pan_emit(void *ctx, int vk);

static void touch_pt_update(int64_t id, float x, float y) {
    for (int i = 0; i < g_touch_n; i++) if (g_touch_pts[i].id == id) { g_touch_pts[i].x = x; g_touch_pts[i].y = y; return; }
    if (g_touch_n < 8) { g_touch_pts[g_touch_n].id = id; g_touch_pts[g_touch_n].x = x; g_touch_pts[g_touch_n].y = y; g_touch_n++; }
}
static void touch_pt_remove(int64_t id) {
    for (int i = 0; i < g_touch_n; i++) if (g_touch_pts[i].id == id) { g_touch_pts[i] = g_touch_pts[--g_touch_n]; return; }
}
static int touch_pt_get(int64_t id, float *x, float *y) {
    for (int i = 0; i < g_touch_n; i++) if (g_touch_pts[i].id == id) { *x = g_touch_pts[i].x; *y = g_touch_pts[i].y; return 1; }
    return 0;
}
static int touch_in_battle_map(float x, float y) {
    if (!is_touch_hud_active()) return 0;
    if (g_dst.w <= 0 || g_dst.h <= 0 || g_src_w <= 0 || g_src_h <= 0) return 0;
    if (!zoom_has_ui()) return 1;
    int split_x = g_dst.x + (int)((long long)g_dst.w * (g_src_w - ZOOM_UI_RIGHT) / g_src_w);
    int split_y = g_dst.y + (int)((long long)g_dst.h * (g_src_h - ZOOM_UI_BOTTOM) / g_src_h);
    return x >= (float)g_dst.x && x < (float)split_x && y >= (float)g_dst.y && y < (float)split_y;
}
static void two_gesture_reset(void) {
    g_two_mode = TWO_NONE;
    g_two_allowed = 0;
    g_two_f1 = g_two_f2 = -1;
    g_two_start_dist = 0.0f;
    g_two_prev_mx = g_two_prev_my = 0.0f;
}
static void two_gesture_begin(int rw, int rh) {
    two_gesture_reset();
    if (!g_touch_gesture.pan_active) return;
    g_two_f1 = g_touch_gesture.primary_finger;
    g_two_f2 = g_touch_gesture.secondary_finger;
    float x1, y1, x2, y2;
    if (!touch_pt_get(g_two_f1, &x1, &y1) || !touch_pt_get(g_two_f2, &x2, &y2)) return;
    float dx = x2 - x1, dy = y2 - y1;
    float dist = sqrtf(dx * dx + dy * dy);
    float short_side = (float)(rw < rh ? rw : rh);
    if (short_side < 1.0f) short_side = 1.0f;
    float min_sep = short_side * 0.035f;
    if (min_sep < 48.0f) min_sep = 48.0f;
    if (dist < min_sep) return;                          /* fingers resting together */
    if (!touch_in_battle_map(x1, y1) || !touch_in_battle_map(x2, y2)) return;
    g_two_allowed = 1;
    g_two_sx1 = x1; g_two_sy1 = y1;
    g_two_sx2 = x2; g_two_sy2 = y2;
    g_two_start_dist = dist;
    g_two_start_mx = g_two_prev_mx = (x1 + x2) * 0.5f;
    g_two_start_my = g_two_prev_my = (y1 + y2) * 0.5f;
}
/* Returns 1 when this motion was consumed by a two-finger gesture (or its
 * dead-zone), 0 when normal one-finger/camera handling should continue. */
static int two_gesture_motion(int rw, int rh, float x1, float y1, float x2, float y2) {
    if (!g_two_allowed || g_two_f1 < 0) return 1;       /* ignore disallowed two-finger gestures */
    float ddx = x2 - x1, ddy = y2 - y1;
    float dist = sqrtf(ddx * ddx + ddy * ddy);
    float mx = (x1 + x2) * 0.5f, my = (y1 + y2) * 0.5f;
    float short_side = (float)(rw < rh ? rw : rh);
    if (short_side < 1.0f) short_side = 1.0f;
    float finger_slop = short_side * 0.010f;            /* ~10pt: both fingers must move */
    if (finger_slop < 10.0f) finger_slop = 10.0f;
    float deadzone = short_side * 0.035f;               /* ~36pt (or ~31pt radius) */
    if (deadzone < 48.0f) deadzone = 48.0f;

    if (g_two_mode == TWO_NONE) {
        float m1 = hypotf(x1 - g_two_sx1, y1 - g_two_sy1);
        float m2 = hypotf(x2 - g_two_sx2, y2 - g_two_sy2);
        float mdx = mx - g_two_start_mx, mdy = my - g_two_start_my;
        float md = hypotf(mdx, mdy);
        float ratio = g_two_start_dist > 1.0f ? dist / g_two_start_dist : 1.0f;
        float dd = fabsf(dist - g_two_start_dist);
        if (m1 < finger_slop || m2 < finger_slop) return 1;
        /* PINCH: distance change dominates and clears both the dead-zone and 8%. */
        if (dd > deadzone && fabsf(ratio - 1.0f) > 0.08f && dd > md) {
            g_two_mode = TWO_PINCH;
            g_two_pinch_base_dist = dist;
            g_two_pinch_base_zoom = g_zoom;
            g_two_pinch_anchor_x = mx;
            g_two_pinch_anchor_y = my;
            g_two_prev_mx = mx;
            g_two_prev_my = my;
            return 1;
        }
        /* PAN: midpoint movement dominates, separation stays steady, and both
         * fingers actually travel along the midpoint direction. */
        if (md > deadzone && dd <= deadzone * 0.65f && fabsf(ratio - 1.0f) <= 0.15f) {
            float d1x = x1 - g_two_sx1, d1y = y1 - g_two_sy1;
            float d2x = x2 - g_two_sx2, d2y = y2 - g_two_sy2;
            float along1 = (d1x * mdx + d1y * mdy) / (md > 1.0f ? md : 1.0f);
            float along2 = (d2x * mdx + d2y * mdy) / (md > 1.0f ? md : 1.0f);
            if (along1 > md * 0.35f && along2 > md * 0.35f) {
                g_two_mode = TWO_PAN;
                g_two_prev_mx = mx;
                g_two_prev_my = my;
                if (g_zoom <= 1.001f) MobilePan_BeginDrag(&g_touch_pan, hle_ticks_ms());
                return 1;
            }
        }
        return 1;                                        /* still inside dead-zone */
    }

    if (g_two_mode == TWO_PAN) {
        float dmx = mx - g_two_prev_mx, dmy = my - g_two_prev_my;
        g_two_prev_mx = mx;
        g_two_prev_my = my;
        if (dmx != 0.0f || dmy != 0.0f) {
            if (g_zoom > 1.001f) {
                zoom_apply(g_zoom, mx, my, mx - dmx, my - dmy);
            } else {
                int gw = g_src_w, gh = g_src_h, bpp;
                if (gw <= 0 || gh <= 0) hle_dd_mode(&gw, &gh, &bpp);
                if (gw <= 0) gw = 640;
                if (gh <= 0) gh = 480;
                float sx = g_view.w > 0 ? (float)gw / (float)g_view.w : 1.0f;
                float sy = g_view.h > 0 ? (float)gh / (float)g_view.h : 1.0f;
                MobilePan_OnMove(&g_touch_pan, -dmx * sx, -dmy * sy, hle_ticks_ms(),
                                 screen_pan_delta_emit, NULL, mobile_pan_emit);
            }
        }
        return 1;
    }

    /* TWO_PINCH: zoom around the fixed pinch anchor; midpoint motion does not pan. */
    if (g_two_pinch_base_dist > 1.0f) {
        float ratio = dist / g_two_pinch_base_dist;
        if (ratio < 0.2f) ratio = 0.2f;
        if (ratio > 5.0f) ratio = 5.0f;
        float new_zoom = g_two_pinch_base_zoom * ratio;
        if (new_zoom < 1.0f) new_zoom = 1.0f;
        if (new_zoom > 3.0f) new_zoom = 3.0f;
        if (fabsf(new_zoom - g_zoom) > 0.0005f)
            zoom_apply(new_zoom, g_two_pinch_anchor_x, g_two_pinch_anchor_y,
                       g_two_pinch_anchor_x, g_two_pinch_anchor_y);
    }
    return 1;
}
static uint32_t g_ctrl_release_tick = 0;
static int64_t g_movie_skip_finger = -1;
static int g_movie_skip_mouse = 0;
static int64_t g_cheat_finger = -1;
static int64_t g_mode_finger = -1;
static int g_mode_mouse = 0;
static int g_cheat_mouse = 0;

static uint32_t scan_from_vk(uint32_t vk) {
    if (vk >= '1' && vk <= '9') return 2 + (vk - '1');
    if (vk == '0') return 11;
    switch (vk) {
    case 'D': return 32;
    case 'S': return 31;
    case 'X': return 45;
    case VK_LEFT: return 75;
    case VK_RIGHT: return 77;
    case VK_UP: return 72;
    case VK_DOWN: return 80;
    case VK_CONTROL: return 29;
    case VK_MENU: return 56;
    default: return 0;
    }
}

static void apply_hud_action(const MobileTouchHudAction *act) {
    if (!act || act->type == HUD_ACTION_NONE) return;
    switch (act->type) {
    case HUD_ACTION_FORCE_ATTACK_CHANGED: {
        int active = MobileTouchHud_IsForceAttackActive(&g_touch_hud);
        hle_input_key_state(VK_CONTROL, active);
        hle_input_key(active, VK_CONTROL, 29);
        break;
    }
    case HUD_ACTION_FORCE_MOVE_CHANGED: {
        int active = MobileTouchHud_IsForceMoveActive(&g_touch_hud);
        hle_input_key_state(VK_MENU, active);
        hle_input_key(active, VK_MENU, 56);
        break;
    }
    case HUD_ACTION_KEY_PULSE: {
        uint32_t scan = scan_from_vk((uint32_t)act->vk);
        hle_input_key(1, (uint32_t)act->vk, scan);
        hle_input_key(0, (uint32_t)act->vk, scan);
        break;
    }
    case HUD_ACTION_GROUP_SELECT: {
        uint32_t vk = '0' + act->param;
        uint32_t scan = scan_from_vk(vk);
        hle_input_key(1, vk, scan);
        hle_input_key(0, vk, scan);
        break;
    }
    case HUD_ACTION_GROUP_CENTER: {
        uint32_t vk = '0' + act->param;
        uint32_t scan = scan_from_vk(vk);
        hle_input_key(1, vk, scan);
        hle_input_key(0, vk, scan);
        hle_input_key(1, vk, scan);
        hle_input_key(0, vk, scan);
        break;
    }
    case HUD_ACTION_GROUP_ASSIGN: {
        uint32_t vk = '0' + act->param;
        uint32_t scan = scan_from_vk(vk);
        hle_input_key_state(VK_CONTROL, 1);
        hle_input_key(1, VK_CONTROL, 29);
        hle_input_key(1, vk, scan);
        hle_input_key(0, vk, scan);
        /* Hold Ctrl across subsequent message pump cycles so GetKeyState reads it as pressed */
        g_ctrl_release_tick = hle_ticks_ms() + 150;
        break;
    }
    default:
        break;
    }
}

/* Virtual pointer position in game pixels, moved by touch only. */
static int g_pointer_gx, g_pointer_gy, g_pointer_valid;

static void pointer_ensure(void) {
    if (g_pointer_valid) return;
    int w = 640, h = 480, bpp;
    hle_dd_mode(&w, &h, &bpp);
    g_pointer_gx = w > 0 ? w / 2 : 320;
    g_pointer_gy = h > 0 ? h / 2 : 240;
    g_pointer_valid = 1;
}

static void pointer_set_game(int gx, int gy) {
    g_pointer_gx = gx;
    g_pointer_gy = gy;
    g_pointer_valid = 1;
}

static void pointer_warp_system_if_needed(void) {
    if (!g_win || !g_ren || g_src_w <= 0 || g_src_h <= 0 || g_dst.w <= 0 || g_dst.h <= 0) return;
    if (!(hle_screen_cursor_hook && hle_screen_cursor_hook())) return;
    int rw = 0, rh = 0, ww = 0, wh = 0;
    SDL_GetRendererOutputSize(g_ren, &rw, &rh);
    SDL_GetWindowSize(g_win, &ww, &wh);
    if (rw <= 0 || rh <= 0 || ww <= 0 || wh <= 0) return;
    int rx, ry;
    game_to_screen(g_pointer_gx, g_pointer_gy, &rx, &ry);
    SDL_WarpMouseInWindow(g_win, rx * ww / rw, ry * wh / rh);
}

static void pointer_move_to(int gx, int gy) {
    pointer_set_game(gx, gy);
    hle_input_mouse(WM_MOUSEMOVE, gx, gy);
    pointer_warp_system_if_needed();
}

static void on_left_button_up(void) {
    if (g_touch_hud.force_attack_latched) {
        MobileTouchHudAction act;
        MobileTouchHud_OnAttackFired(&g_touch_hud, &act);
        apply_hud_action(&act);
    }
    if (g_touch_hud.force_move_latched) {
        MobileTouchHudAction act;
        MobileTouchHud_OnMoveFired(&g_touch_hud, &act);
        apply_hud_action(&act);
    }
}

static void mobile_pan_emit(void *ctx, int vk) {
    (void)ctx;
    MobileTouchGesture_NotifyPan(&g_touch_gesture);
    uint32_t scan = scan_from_vk((uint32_t)vk);
    hle_input_key(1, (uint32_t)vk, scan);
    hle_input_key(0, (uint32_t)vk, scan);
}

static int screen_pan_delta_emit(void *ctx, float dx, float dy) {
    (void)ctx;
    if (hle_screen_pan_hook) {
        MobileTouchGesture_NotifyPan(&g_touch_gesture);
        return hle_screen_pan_hook(dx, dy);
    }
    return 0;
}

static void process_gesture_output(const MobileTouchGestureOutput *out) {
    if (!out) return;
    for (int i = 0; i < out->count; i++) {
        const MobileTouchGestureEvent *ev = &out->events[i];
        switch (ev->type) {
        case MOBILE_TOUCH_MOUSE_MOVE:
            pointer_move_to(ev->x, ev->y);
            break;
        case MOBILE_TOUCH_LEFT_DOWN:
            pointer_move_to(ev->x, ev->y);
            hle_input_mouse(WM_LBUTTONDOWN, ev->x, ev->y);
            show_click_feedback(ev->x, ev->y, 0);
            break;
        case MOBILE_TOUCH_LEFT_UP:
            hle_input_mouse(WM_LBUTTONUP, ev->x, ev->y);
            on_left_button_up();
            break;
        case MOBILE_TOUCH_RIGHT_DOWN:
            pointer_move_to(ev->x, ev->y);
            hle_input_mouse(WM_RBUTTONDOWN, ev->x, ev->y);
            show_click_feedback(ev->x, ev->y, 1);
            break;
        case MOBILE_TOUCH_RIGHT_UP:
            hle_input_mouse(WM_RBUTTONUP, ev->x, ev->y);
            break;
        case MOBILE_TOUCH_PAN_END:
            if (g_two_mode == TWO_PAN && g_zoom <= 1.001f) {
                MobilePan_EndDrag(&g_touch_pan, hle_ticks_ms());
            } else {
                MobilePan_StopInertia(&g_touch_pan);
            }
            MobilePan_Reset(&g_touch_pan);
            break;
        }
    }
}

void hle_screen_pump(void) {
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    ios_display_poll();
    if (ios_display_is_duo_closed()) {
        SDL_Delay(50);
        return;
    }
#endif
    if (!g_touch_inited) {
        MobileTouchHud_Init(&g_touch_hud);
        MobileTouchGesture_Init(&g_touch_gesture);
        MobilePan_Init(&g_touch_pan);
        g_pointer_valid = 0;
        g_touch_inited = 1;
    }

    uint32_t now = hle_ticks_ms();
#if defined(__APPLE__) && TARGET_OS_SIMULATOR
    /* Opt-in simulator regression input, in game coordinates. */
    static uint32_t next_poll;
    static char script[4096];
    static int initialized;
    if (!initialized) {
        const char *home = getenv("HOME");
        if (home && getenv("RA2_TEST_INPUT"))
            snprintf(script, sizeof script, "%s/Documents/hjtest", home);
        initialized = 1;
    }
    if (script[0] && now >= next_poll) {
        next_poll = now + 60;
        FILE *in = fopen(script, "r");
        if (in) {
            int x, y, action;
            int ok = fscanf(in, "%d %d %d", &action, &x, &y);
            fclose(in);
            remove(script);
            if (ok == 3) {
                /* Simulator only. Screen fractions in ten-thousandths, using
                 * the normal SDL touch path and actual time between events. */
                if ((action == 9 || action == 10) && x >= 0 && x <= 10000 &&
                    y >= 0 && y <= 10000) {
                    SDL_Event ev = {0};
                    ev.type = action == 9 ? SDL_FINGERDOWN : SDL_FINGERUP;
                    ev.tfinger.fingerId = 9001;
                    ev.tfinger.touchId = 9001;
                    ev.tfinger.x = x / 10000.0f;
                    ev.tfinger.y = y / 10000.0f;
                    SDL_PushEvent(&ev);
                } else if (action == 8) {
                    extern void hj_picker_probe(int,int);
                    hj_picker_probe(x,y);
                } else if (action == 7) {
                    hle_cheats_touch_up(x,y);
                } else if ((action == 5 || action == 6) && g_ren) {
                    int rw, rh;
                    if (!SDL_GetRendererOutputSize(g_ren, &rw, &rh) &&
                        hle_cheats_touch_down(x, y, rw, rh) && action == 5)
                        hle_cheats_touch_up(x, y);
                } else if (action == 3 || action == 4) {
                    hle_input_key(action == 3, x, scan_from_vk(x));
                } else if (action >= 0 && action <= 2) {
                    pointer_set_game(x,y);
                    hle_input_mouse(action == 0 ? WM_MOUSEMOVE :
                                    action == 1 ? WM_LBUTTONDOWN : WM_LBUTTONUP,x,y);
                }
            }
        }
    }
#endif
    if (g_ctrl_release_tick && now >= g_ctrl_release_tick) {
        g_ctrl_release_tick = 0;
        hle_input_key(0, VK_CONTROL, 29);
        hle_input_key_state(VK_CONTROL, MobileTouchHud_IsForceAttackActive(&g_touch_hud));
    }

    MobileTouchHudAction hud_act;
    MobileTouchHud_Update(&g_touch_hud, now, &hud_act);
    apply_hud_action(&hud_act);
    hle_cheats_tick();

    MobileTouchGestureOutput gest_out;
    MobileTouchGesture_Update(&g_touch_gesture, now, &gest_out);
    process_gesture_output(&gest_out);

    if (MobilePan_IsCoasting(&g_touch_pan)) {
        if (g_touch_gesture.primary_active && (now - g_touch_pan.last_move_tick > 60)) {
            MobilePan_StopInertia(&g_touch_pan);
        } else {
            MobilePan_UpdateInertia(&g_touch_pan, now, screen_pan_delta_emit, NULL);
        }
    }

    SDL_Event e;
    if (g_win) update_cursor();
    while (g_win && SDL_PollEvent(&e)) {
        if (g_menu_depth && menu_event(&e)) continue;
        if (g_menu_eat_up && e.type == SDL_MOUSEBUTTONUP) { g_menu_eat_up = 0; continue; }
        switch (e.type) {
        case SDL_QUIT: {
            uint32_t h = hle_first_hwnd();
            if (h) hle_post_message(h, WM_CLOSE, 0, 0); else hle_exit(0);
            break;
        }
        case SDL_FINGERDOWN: {
            if (hle_bink_fullscreen_movie_playing()) {
                g_movie_skip_finger = (int64_t)e.tfinger.fingerId;
                hle_input_key(1, 0x1Bu, 1);
                hle_input_key(0, 0x1Bu, 1);
                break;
            }
            int ww = 1280, wh = 960;
            if (g_win) SDL_GetWindowSize(g_win, &ww, &wh);
            int rw = ww, rh = wh;
            if (g_ren) SDL_GetRendererOutputSize(g_ren, &rw, &rh);
            int px = (int)(e.tfinger.x * (float)ww);
            int py = (int)(e.tfinger.y * (float)wh);
            int hx = (int)(e.tfinger.x * (float)rw);
            int hy = (int)(e.tfinger.y * (float)rh);
            touch_pt_update((int64_t)e.tfinger.fingerId, (float)hx, (float)hy);
            update_touch_hud_layout(rw, rh);

            if (g_cheat_finger < 0 && hle_cheats_touch_down(hx, hy, rw, rh)) {
                g_cheat_finger = (int64_t)e.tfinger.fingerId;
                g_shown_seq = ~0u;
                break;
            }
            if (g_mode_finger < 0 && modeswitch_available() &&
                hle_modeswitch_touch_down(hx, hy, rw, rh)) {
                g_mode_finger = (int64_t)e.tfinger.fingerId;
                g_shown_seq = ~0u;
                break;
            }

            int hud_active = is_touch_hud_active();
            if (hud_active && MobileTouchHud_HitTest(&g_touch_hud, hx, hy) != HUD_BTN_NONE) {
                MobileTouchHudAction act;
                MobileTouchHud_FingerDown(&g_touch_hud, (int64_t)e.tfinger.fingerId, hx, hy, hle_ticks_ms(), &act);
                apply_hud_action(&act);
                break;
            }

            int was_coasting = MobilePan_IsCoasting(&g_touch_pan);
            if (was_coasting) {
                MobilePan_StopInertia(&g_touch_pan);
            }

            int gx, gy;
            to_game_touch(px, py, &gx, &gy);
            MobileTouchGestureOutput out;
            MobileTouchGesture_Begin(&g_touch_gesture, (int64_t)e.tfinger.fingerId, gx, gy, hle_ticks_ms(), &out);
            if (g_touch_gesture.primary_finger == (int64_t)e.tfinger.fingerId)
                g_touch_gesture.sidebar_down_ms = e.tfinger.timestamp;
            /* Scores have no contextual right-click. Keep slower taps as clicks. */
            if (hle_active_dialog_resource && hle_active_dialog_resource() == 0x108)
                g_touch_gesture.score_tap = 1;
            else
                MobileTouchGesture_TargetToolbar(&g_touch_gesture, hud_active, g_src_w, was_coasting);
            process_gesture_output(&out);
            if (g_touch_gesture.pan_active && g_two_f1 < 0) two_gesture_begin(rw, rh);
            break;
        }
        case SDL_FINGERMOTION: {
            if (g_movie_skip_finger == (int64_t)e.tfinger.fingerId) {
                break;
            }
            int ww = 1280, wh = 960;
            if (g_win) SDL_GetWindowSize(g_win, &ww, &wh);
            int rw = ww, rh = wh;
            if (g_ren) SDL_GetRendererOutputSize(g_ren, &rw, &rh);
            int px = (int)(e.tfinger.x * (float)ww);
            int py = (int)(e.tfinger.y * (float)wh);
            int hx = (int)(e.tfinger.x * (float)rw);
            int hy = (int)(e.tfinger.y * (float)rh);
            touch_pt_update((int64_t)e.tfinger.fingerId, (float)hx, (float)hy);

            if (g_cheat_finger == (int64_t)e.tfinger.fingerId) {
                hle_cheats_touch_move(hx, hy);
                break;
            }
            if (g_mode_finger == (int64_t)e.tfinger.fingerId) {
                hle_modeswitch_touch_move(hx, hy);
                break;
            }
            int64_t fid = (int64_t)e.tfinger.fingerId;
            if (MobileTouchHud_IsFingerActive(&g_touch_hud, fid)) {
                MobileTouchHud_FingerMove(&g_touch_hud, fid, hx, hy);
                break;
            }

            int gx, gy;
            /* Dragging moves the virtual pointer; raw coords let it reach the
             * screen edge for the game's own edge scrolling. */
            to_game(px, py, &gx, &gy);

            if (MobileTouchGesture_IsPanFinger(&g_touch_gesture, (int64_t)e.tfinger.fingerId)) {
                MobileTouchGesture_NotifyPanMotion(&g_touch_gesture, (int64_t)e.tfinger.fingerId, gx, gy);
                if (g_touch_gesture.two_finger_panned) {
                    float x1, y1, x2, y2;
                    if (g_two_f1 >= 0 && touch_pt_get(g_two_f1, &x1, &y1) &&
                        touch_pt_get(g_two_f2, &x2, &y2)) {
                        two_gesture_motion(rw, rh, x1, y1, x2, y2);
                    }
                }
                break;
            }

            MobileTouchGestureOutput out;
            MobileTouchGesture_Move(&g_touch_gesture, (int64_t)e.tfinger.fingerId, gx, gy, &out);
            process_gesture_output(&out);
            break;
        }
        case SDL_FINGERUP: {
            if (g_movie_skip_finger == (int64_t)e.tfinger.fingerId || hle_bink_fullscreen_movie_playing()) {
                if (g_movie_skip_finger == (int64_t)e.tfinger.fingerId) g_movie_skip_finger = -1;
                break;
            }
            int ww = 1280, wh = 960;
            if (g_win) SDL_GetWindowSize(g_win, &ww, &wh);
            int rw = ww, rh = wh;
            if (g_ren) SDL_GetRendererOutputSize(g_ren, &rw, &rh);
            int px = (int)(e.tfinger.x * (float)ww);
            int py = (int)(e.tfinger.y * (float)wh);
            int hx = (int)(e.tfinger.x * (float)rw);
            int hy = (int)(e.tfinger.y * (float)rh);
            touch_pt_remove((int64_t)e.tfinger.fingerId);
            update_touch_hud_layout(rw, rh);

            if (g_cheat_finger == (int64_t)e.tfinger.fingerId) {
                hle_cheats_touch_up(hx, hy);
                g_cheat_finger = -1;
                g_shown_seq = ~0u;
                break;
            }
            if (g_mode_finger == (int64_t)e.tfinger.fingerId) {
                hle_modeswitch_touch_up(hx, hy, rw, rh);
                g_mode_finger = -1;
                g_shown_seq = ~0u;
                break;
            }
            int64_t fid = (int64_t)e.tfinger.fingerId;
            if (MobileTouchHud_IsFingerActive(&g_touch_hud, fid)) {
                MobileTouchHudAction act;
                MobileTouchHud_FingerUp(&g_touch_hud, fid, hx, hy, hle_ticks_ms(), &act);
                apply_hud_action(&act);
                break;
            }

            int gx, gy;
            to_game_touch(px, py, &gx, &gy);
            MobileTouchGestureOutput out;
            int was_pan = g_touch_gesture.pan_active;
            int production = g_touch_gesture.sidebar_button &&
                             g_touch_gesture.start_y >= 228 &&
                             g_touch_gesture.start_y < g_src_h - 48;
            MobileTouchGesture_EndAt(&g_touch_gesture, fid, gx, gy, e.tfinger.timestamp, &out);
            if (production && out.count == 3 &&
                (out.events[1].type == MOBILE_TOUCH_LEFT_DOWN ||
                 out.events[1].type == MOBILE_TOUCH_RIGHT_DOWN))
                hle_cheats_manual_production();
            process_gesture_output(&out);
            if (was_pan) two_gesture_reset();
            /* Park the pointer just inside the border so letting go at an edge
             * does not leave the game scrolling forever. */
            if (!g_touch_gesture.primary_active && !g_touch_gesture.swallow_active) {
                pointer_set_game(gx, gy);
                hle_input_mouse(WM_MOUSEMOVE, gx, gy);
            }
            break;
        }
        case SDL_KEYDOWN: case SDL_KEYUP: {
            SDL_Scancode sc = e.key.keysym.scancode;
            /* a key the host keeps for itself (a mod switch): the game never sees it */
            if (hle_screen_key_hook && hle_screen_key_hook((int)sc, e.type == SDL_KEYDOWN)) break;
            /* the presenter's keys, the Windows build's: they do not reach the game */
            if ((sc == SDL_SCANCODE_RETURN && (e.key.keysym.mod & KMOD_ALT)) || sc == SDL_SCANCODE_F11) {
                if (e.type == SDL_KEYDOWN) set_fullscreen(!g_fullscreen);
                break;
            }
            if (sc == SDL_SCANCODE_F12) {
                if (e.type == SDL_KEYDOWN) {
                    g_mode = (g_mode + 1) % 5;
                    fprintf(stderr, "[screen] scaling: %s\n", k_modes[g_mode]);
                    settings_changed();
                }
                break;
            }
            int vk = vk_of(e.key.keysym.scancode);
            if (vk) hle_input_key(e.type == SDL_KEYDOWN, (uint32_t)vk, scan_of(e.key.keysym.scancode));
            break;
        }
        case SDL_TEXTINPUT: {
            hle_input_text(e.text.text);
            break;
        }
        case SDL_MOUSEMOTION: {
            if (e.motion.which == SDL_TOUCH_MOUSEID) break;
            int gx, gy;
            to_game(e.motion.x, e.motion.y, &gx, &gy);
            hle_input_mouse(WM_MOUSEMOVE, gx, gy);
            break;
        }
        case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP: {
            if (e.button.which == SDL_TOUCH_MOUSEID) break;
            int rw = 1280, rh = 960, ww = 1280, wh = 960;
            if (g_win) SDL_GetWindowSize(g_win, &ww, &wh);
            if (g_ren) SDL_GetRendererOutputSize(g_ren, &rw, &rh);
            int hx = ww > 0 ? e.button.x * rw / ww : e.button.x;
            int hy = wh > 0 ? e.button.y * rh / wh : e.button.y;
            if (g_mode_mouse || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
                                 modeswitch_available() &&
                                 hle_modeswitch_touch_down(hx, hy, rw, rh))) {
                if (e.type == SDL_MOUSEBUTTONDOWN) {
                    g_mode_mouse = 1;
                } else if (e.button.button == SDL_BUTTON_LEFT) {
                    hle_modeswitch_touch_up(hx, hy, rw, rh);
                    g_mode_mouse = 0;
                }
                g_shown_seq = ~0u;
                break;
            }
            if (g_cheat_mouse || (e.type == SDL_MOUSEBUTTONDOWN && e.button.button == SDL_BUTTON_LEFT &&
                                  hle_cheats_touch_down(hx, hy, rw, rh))) {
                if (e.type == SDL_MOUSEBUTTONDOWN) {
                    g_cheat_mouse = 1;
                } else if (e.button.button == SDL_BUTTON_LEFT) {
                    hle_cheats_touch_up(hx, hy);
                    g_cheat_mouse = 0;
                }
                g_shown_seq = ~0u;
                break;
            }
            int gx, gy, down = e.type == SDL_MOUSEBUTTONDOWN;
            if (down && hle_bink_fullscreen_movie_playing()) {
                g_movie_skip_mouse = 1;
                hle_input_key(1, 0x1Bu, 1);
                hle_input_key(0, 0x1Bu, 1);
                break;
            }
            if (!down && g_movie_skip_mouse) {
                g_movie_skip_mouse = 0;
                break;
            }
            to_game(e.button.x, e.button.y, &gx, &gy);
            uint32_t m = e.button.button == SDL_BUTTON_RIGHT ? (down ? WM_RBUTTONDOWN : WM_RBUTTONUP)
                       : e.button.button == SDL_BUTTON_MIDDLE ? (down ? WM_MBUTTONDOWN : WM_MBUTTONUP)
                       : (down ? WM_LBUTTONDOWN : WM_LBUTTONUP);
            hle_input_mouse(m, gx, gy);
            break;
        }
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED) g_menu_depth = 0;   /* placed for the old size */
            if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_EXPOSED) g_shown_seq = ~0u;
            break;
        default: break;
        }
    }
    present();
}

void hle_screen_text_input_start(int gx, int gy, int gw, int gh) {
    if (!g_win) return;
    if (!SDL_IsTextInputActive()) {
        SDL_StartTextInput();
    }
    int w = 0, h = 0, bpp = 0;
    hle_dd_mode(&w, &h, &bpp);
    if (w <= 0) w = 800;
    if (h <= 0) h = 600;
    int rx = gx, ry = gy, rw = gw, rh = gh;
    if (g_view.w > 0 && g_view.h > 0) {
        int pw = 0, ph = 0, ww = 0, wh = 0;
        if (g_ren) SDL_GetRendererOutputSize(g_ren, &pw, &ph);
        SDL_GetWindowSize(g_win, &ww, &wh);
        rx = g_view.x + (int)((long long)gx * g_view.w / w);
        ry = g_view.y + (int)((long long)gy * g_view.h / h);
        rw = (int)((long long)gw * g_view.w / w);
        rh = (int)((long long)gh * g_view.h / h);
        if (pw > 0 && ph > 0 && ww > 0 && wh > 0) {
            rx = rx * ww / pw;
            ry = ry * wh / ph;
            rw = rw * ww / pw;
            rh = rh * wh / ph;
        }
        SDL_Rect r = { rx, ry, rw, rh };
        SDL_SetTextInputRect(&r);
    }
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    ios_display_show_keyboard(rx, ry, rw, rh);
#endif
}

void hle_screen_pencil_hover_norm(float nx, float ny) {
    if (!g_win) return;
    if (nx < 0.0f) nx = 0.0f;
    if (nx > 1.0f) nx = 1.0f;
    if (ny < 0.0f) ny = 0.0f;
    if (ny > 1.0f) ny = 1.0f;
    int ww = 1280, wh = 960;
    SDL_GetWindowSize(g_win, &ww, &wh);
    if (ww <= 0 || wh <= 0) return;
    int px = (int)(nx * (float)ww);
    int py = (int)(ny * (float)wh);
    int gx, gy;
    to_game_touch(px, py, &gx, &gy);
    pointer_move_to(gx, gy);
}

void hle_screen_pencil_right_click(void) {
    if (!g_win) return;
    pointer_ensure();
    int gx = g_pointer_gx, gy = g_pointer_gy;
    hle_input_mouse(WM_RBUTTONDOWN, gx, gy);
    show_click_feedback(gx, gy, 1);
    hle_input_mouse(WM_RBUTTONUP, gx, gy);
}

void hle_screen_text_input_stop(void) {
    if (!g_win) return;
    if (SDL_IsTextInputActive()) {
        SDL_StopTextInput();
    }
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    ios_display_hide_keyboard();
#endif
}

/* The guest moved the cursor (SetCursorPos): move the real one with it. */
static void warp(int x, int y) {
    int w, h, bpp;
    hle_dd_mode(&w, &h, &bpp);
    if (!g_win || g_dst.w <= 0 || w <= 0 || h <= 0) return;
    int sx, sy;
    game_to_screen(x, y, &sx, &sy);
    SDL_WarpMouseInWindow(g_win, sx, sy);
}

/* The game drew into the primary. On the window's thread, show it (present
 * keeps to 60 a second), and keep the window's own events moving: a load
 * that does not pump for seconds would otherwise look hung to the desktop
 * (macOS's spinning cursor). The events wait in SDL's queue for the pump. */
static void primary_changed(void) {
    static uint32_t last_events;
    if (!g_ren || !pthread_equal(pthread_self(), g_video_thread)) return;
    uint32_t now = hle_ticks_ms();
    if (now - g_last_present < PRESENT_MIN_MS) return;
    if (now - last_events >= 100) SDL_PumpEvents(), last_events = now;
    present();
}

int hle_screen_open(const char *title, int fullscreen, int headless) {
    g_headless = headless, g_fullscreen = fullscreen;
    hle_set_pump_hook(hle_screen_pump);
    hle_gdi_window_hook = present;                       /* a GDI game's blit shows, pumping or not (a loading bar) */
    if (headless) return 0;
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");      /* SIGINT and SIGTERM end the process: SDL would make them a close the game can refuse */
    SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_ENABLE_SCREEN_KEYBOARD, "1");
    SDL_SetHint(SDL_HINT_RETURN_KEY_HIDES_IME, "1");
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) { fprintf(stderr, "[screen] SDL: %s\n", SDL_GetError()); return -1; }
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    g_bars = 0;
    g_fullscreen = 1;
    Uint32 win_flags = SDL_WINDOW_FULLSCREEN | SDL_WINDOW_BORDERLESS | SDL_WINDOW_ALLOW_HIGHDPI;
#else
    Uint32 win_flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
#endif
    g_win = SDL_CreateWindow(title, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960, win_flags);
    if (!g_win) { fprintf(stderr, "[screen] window: %s\n", SDL_GetError()); return -1; }
    g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_PRESENTVSYNC);
    if (!g_ren) g_ren = SDL_CreateRenderer(g_win, -1, SDL_RENDERER_SOFTWARE);
    if (!g_ren) { fprintf(stderr, "[screen] renderer: %s\n", SDL_GetError()); return -1; }
#if defined(__IPHONEOS__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    ios_display_init(g_win);
#endif
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_ShowCursor(SDL_DISABLE);                         /* the game draws its own */
    hle_cursor_hook = warp;
    SDL_RendererInfo ri;
    SDL_GetRendererInfo(g_ren, &ri);
    g_video_thread = pthread_self();
    hle_dd_primary_hook = primary_changed;
    fprintf(stderr, "[screen] %s, renderer %s, scaling %s (F12), fullscreen F11\n", SDL_GetCurrentVideoDriver(), ri.name, k_modes[g_mode]);
    return 0;
}
