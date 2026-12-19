/*
 * In-game cheat menu: a small touch panel drawn over the picture, with
 * toggles that write the lifted Yuri's Revenge 1.001 game state directly
 * (offsets verified against YRpp and the lifted code).
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include "win32hle.h"
#include "cheats.h"

HleCheatState g_cheats;

/* Fixed guest addresses (YR 1.001) */
#define ADDR_PLAYER_HOUSE   0xA83D4Cu
#define ADDR_HOUSE_ARRAY    0xA80228u   /* DynamicVectorClass<HouseClass*> object */
#define ADDR_FACTORY_ARRAY  0xA83E30u
#define ADDR_SUPER_ARRAY    0xA83CB8u
#define ADDR_TECHNO_ARRAY   0xA8EC78u
#define ADDR_MAP_INSTANCE   0x87F7E8u

#define OFF_HOUSE_CREDITS       0x30C
#define OFF_HOUSE_POWER_OUT     0x53A4
#define OFF_HOUSE_POWER_DRAIN   0x53A8
#define OFF_HOUSE_DEFEATED      501
#define OFF_HOUSE_IS_WINNER     503
#define OFF_HOUSE_AIDIFFICULTY  0x184
#define OFF_HOUSE_MULT_FIREPOWER 0x188
#define OFF_HOUSE_MULT_GROUND   0x190
#define OFF_HOUSE_MULT_AIR      0x198
#define OFF_HOUSE_MULT_ARMOR    0x1A0
#define OFF_HOUSE_MULT_ROF      0x1A8
#define OFF_HOUSE_MULT_COST     0x1B0
#define OFF_HOUSE_MULT_BUILD    0x1B8
#define OFF_HOUSE_ISHUMAN       0x1EC
#define OFF_HOUSE_INPLAYERCTRL  0x1ED
#define OFF_HOUSE_PRODUCTION    0x1EE
#define OFF_HOUSE_AUTOCREATE    0x1EF
#define OFF_HOUSE_AITRIGGERS    0x1F2
#define OFF_HOUSE_AUTOBASE      0x1F3
#define FUNC_ASSIGN_HANDICAP    0x4F6EC0u

#define OFF_TECHNO_OWNER        0x21C
#define OFF_TECHNO_HEALTH       108
#define OFF_TECHNO_VETERANCY    336
#define OFF_TECHNO_IRON_TIMER   396

#define OFF_FACTORY_PRODUCTION  36
#define OFF_FACTORY_OBJECT      88
#define OFF_FACTORY_OWNER       108

#define OFF_SUPER_OWNER         44
#define OFF_SUPER_IS_READY      111

#define VEC_ITEMS               4
#define VEC_COUNT               16

#define FUNC_MAP_REVEAL         0x577D90u

static int vec_count(uint32_t obj) {
    int n = (int)MEM32(obj + VEC_COUNT);
    if (n < 0 || n > 8192) return 0;
    return n;
}
static uint32_t vec_item(uint32_t obj, int i) {
    uint32_t items = MEM32(obj + VEC_ITEMS);
    if (!items) return 0;
    return MEM32(items + (uint32_t)i * 4u);
}

extern __attribute__((weak)) int host_is_in_battle(void);
extern int hle_is_dialog_active(void);
extern const char *hle_font_file(const char *face, int bold, int italic);

static int in_battle(void) {
    if (host_is_in_battle && !host_is_in_battle()) return 0;
    if (hle_is_dialog_active && hle_is_dialog_active()) return 0;
    return 1;
}

static uint32_t player_house(void) {
    if (!in_battle()) return 0;
    return MEM32(ADDR_PLAYER_HOUSE);
}

static void reveal_map(uint32_t house) {
    uint32_t map = MEM32(ADDR_MAP_INSTANCE);
    if (!map || !house) return;
    uint32_t arg = house;
    hle_call_guest_method(FUNC_MAP_REVEAL, map, 1, &arg);
}

static int any_toggle_active(void) {
    return g_cheats.infinite_money || g_cheats.infinite_power || g_cheats.instant_build ||
           g_cheats.instant_supers || g_cheats.reveal_map || g_cheats.god_mode ||
           g_cheats.one_hit_kill || g_cheats.elite_units || g_cheats.instant_win;
}

/* ---- AI takeover ---------------------------------------------------------
 * Flipping the house from human to AI lets the engine's own HouseClass::AI
 * run its production, base building and attack logic for the player's side.
 * Flags and handicap are saved/restored so turning it off gives control back. */
typedef struct {
    uint32_t house;
    int saved;
    int applied_level;
    unsigned char is_human, in_ctrl, production, autocr, aitrig, autobase;
    uint32_t difficulty;
    double firepower, ground, air, armor, rof, cost, build;
} AiTakeoverState;
static AiTakeoverState g_ai;

static void ai_save(uint32_t h) {
    g_ai.house = h;
    g_ai.is_human = MEM8(h + OFF_HOUSE_ISHUMAN);
    g_ai.in_ctrl = MEM8(h + OFF_HOUSE_INPLAYERCTRL);
    g_ai.production = MEM8(h + OFF_HOUSE_PRODUCTION);
    g_ai.autocr = MEM8(h + OFF_HOUSE_AUTOCREATE);
    g_ai.aitrig = MEM8(h + OFF_HOUSE_AITRIGGERS);
    g_ai.autobase = MEM8(h + OFF_HOUSE_AUTOBASE);
    g_ai.difficulty = MEM32(h + OFF_HOUSE_AIDIFFICULTY);
    g_ai.firepower = MEMD(h + OFF_HOUSE_MULT_FIREPOWER);
    g_ai.ground = MEMD(h + OFF_HOUSE_MULT_GROUND);
    g_ai.air = MEMD(h + OFF_HOUSE_MULT_AIR);
    g_ai.armor = MEMD(h + OFF_HOUSE_MULT_ARMOR);
    g_ai.rof = MEMD(h + OFF_HOUSE_MULT_ROF);
    g_ai.cost = MEMD(h + OFF_HOUSE_MULT_COST);
    g_ai.build = MEMD(h + OFF_HOUSE_MULT_BUILD);
    g_ai.saved = 1;
    g_ai.applied_level = -1;
    if (getenv("RA2_CHEAT_AI_DEBUG")) {
        uint32_t ht = MEM32(h + 0x34);
        uint32_t rules = MEM32(0x8871E0u);
        uint32_t vec = rules + 0xB20u;
        uint32_t items = MEM32(vec + 4), cnt = MEM32(vec + 16);
        uint32_t side = 0;
        if (ht) {
            side = hle_call_guest_method(0x5117D0u, ht + 0x98u, 0, NULL);
            fprintf(stderr, "[ai] house=%08X type=%08X name='%s' side=%u(count=%u items=%u rules=%08X)\n",
                    h, ht, (const char *)ADDR(ht + 0x98u), side, cnt, items, rules);
            for (uint32_t i = 0; i < cnt && i < 6; i++) {
                uint32_t bt = MEM32(items + i * 4u);
                fprintf(stderr, "[ai]   bt[%u]=%08X mask=%08X\n", i, bt, bt ? MEM32(bt + 0x6CCu) : 0);
            }
        }
        fprintf(stderr, "[ai] counts: gather=%d dest=%d warf=%d infheal=%d\n",
                (int)MEM32(h + 0x154), (int)MEM32(h + 0x158), (int)MEM32(h + 0x15C), (int)MEM32(h + 0x160));
        uint32_t hcnt = MEM32(0xA83D60u), hitems = MEM32(0xA83D54u);
        fprintf(stderr, "[ai] houses count=%u items=%08X\n", hcnt, hitems);
        for (uint32_t i = 0; i < hcnt && i < 12; i++) {
            uint32_t hp = MEM32(hitems + i * 4u);
            uint32_t tp = hp ? MEM32(hp + 0x34u) : 0;
            fprintf(stderr, "[ai]   house[%u]=%08X human=%u type=%08X name='%s'\n",
                    i, hp, hp ? MEM8(hp + OFF_HOUSE_ISHUMAN) : 0, tp,
                    tp ? (const char *)ADDR(tp + 0x98u) : "");
        }
    }
}

static void ai_write_flags(uint32_t h) {
    MEM8(h + OFF_HOUSE_ISHUMAN) = 0;
    MEM8(h + OFF_HOUSE_INPLAYERCTRL) = 0;
    MEM8(h + OFF_HOUSE_PRODUCTION) = g_cheats.ai_produce ? 1 : 0;
    MEM8(h + OFF_HOUSE_AUTOCREATE) = g_cheats.ai_produce ? 1 : 0;
    MEM8(h + OFF_HOUSE_AITRIGGERS) = g_cheats.ai_attack ? 1 : 0;
    MEM8(h + OFF_HOUSE_AUTOBASE) = g_cheats.ai_expand ? 1 : 0;
}

static void ai_apply_strength(uint32_t h, int level) {
    /* AssignHandicap wants the reverse order: 0 Hard, 1 Normal, 2 Easy. */
    uint32_t diff = level <= 0 ? 2u : level == 1 ? 1u : 0u;
    hle_call_guest_method(FUNC_ASSIGN_HANDICAP, h, 1, &diff);
    if (level >= 3) {
        MEMD(h + OFF_HOUSE_MULT_FIREPOWER) *= 1.5;
        MEMD(h + OFF_HOUSE_MULT_ARMOR) *= 1.6;
        MEMD(h + OFF_HOUSE_MULT_ROF) *= 1.25;
        MEMD(h + OFF_HOUSE_MULT_COST) *= 0.5;
        MEMD(h + OFF_HOUSE_MULT_BUILD) *= 0.5;
    }
}

static void ai_restore(void) {
    if (!g_ai.saved) return;
    uint32_t h = g_ai.house;
    if (h && MEM32(ADDR_PLAYER_HOUSE) == h) {
        MEM32(h + OFF_HOUSE_AIDIFFICULTY) = g_ai.difficulty;
        MEMD(h + OFF_HOUSE_MULT_FIREPOWER) = g_ai.firepower;
        MEMD(h + OFF_HOUSE_MULT_GROUND) = g_ai.ground;
        MEMD(h + OFF_HOUSE_MULT_AIR) = g_ai.air;
        MEMD(h + OFF_HOUSE_MULT_ARMOR) = g_ai.armor;
        MEMD(h + OFF_HOUSE_MULT_ROF) = g_ai.rof;
        MEMD(h + OFF_HOUSE_MULT_COST) = g_ai.cost;
        MEMD(h + OFF_HOUSE_MULT_BUILD) = g_ai.build;
        MEM8(h + OFF_HOUSE_ISHUMAN) = g_ai.is_human;
        MEM8(h + OFF_HOUSE_INPLAYERCTRL) = g_ai.in_ctrl;
        MEM8(h + OFF_HOUSE_PRODUCTION) = g_ai.production;
        MEM8(h + OFF_HOUSE_AUTOCREATE) = g_ai.autocr;
        MEM8(h + OFF_HOUSE_AITRIGGERS) = g_ai.aitrig;
        MEM8(h + OFF_HOUSE_AUTOBASE) = g_ai.autobase;
    }
    g_ai.saved = 0;
    g_ai.house = 0;
    g_ai.applied_level = -1;
}

void hle_cheats_tick(void) {
    static int ai_env_done;
    if (!ai_env_done) {
        ai_env_done = 1;
        g_cheats.ai_produce = 1;
        g_cheats.ai_expand = 1;
        g_cheats.ai_attack = 1;
        const char *v = getenv("RA2_CHEAT_AI");
        if (v && *v) {
            int lv = atoi(v);
            if (lv < 0) lv = 0;
            if (lv > 3) lv = 3;
            g_cheats.ai_takeover = 1;
            g_cheats.ai_level = lv;
            fprintf(stderr, "[cheat] AI takeover enabled from env, level %d\n", lv);
        }
    }
    int in_b = (!host_is_in_battle || host_is_in_battle());
    uint32_t battle_player = in_b ? MEM32(ADDR_PLAYER_HOUSE) : 0;
    if (g_cheats.ai_takeover) {
        if (battle_player) {
            if (!g_ai.saved || g_ai.house != battle_player) {
                if (g_ai.saved) { g_ai.saved = 0; g_ai.house = 0; g_ai.applied_level = -1; }
                ai_save(battle_player);
            }
            if (g_ai.applied_level != g_cheats.ai_level) {
                ai_apply_strength(battle_player, g_cheats.ai_level);
                g_ai.applied_level = g_cheats.ai_level;
            }
            ai_write_flags(battle_player);
        } else if (!in_b && (g_ai.saved || g_ai.house)) {
            g_ai.saved = 0;
            g_ai.house = 0;
            g_ai.applied_level = -1;
        }
    } else if (g_ai.saved) {
        ai_restore();
    }

    if (!any_toggle_active()) return;
    uint32_t player = player_house();
    if (!player) return;

    if (g_cheats.infinite_money) {
        MEM32(player + OFF_HOUSE_CREDITS) = 99999;
    }
    if (g_cheats.infinite_power) {
        MEM32(player + OFF_HOUSE_POWER_OUT) = 50000;
        MEM32(player + OFF_HOUSE_POWER_DRAIN) = 0;
    }
    if (g_cheats.instant_build) {
        int n = vec_count(ADDR_FACTORY_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t f = vec_item(ADDR_FACTORY_ARRAY, i);
            if (!f || MEM32(f + OFF_FACTORY_OWNER) != player) continue;
            if (MEM32(f + OFF_FACTORY_OBJECT)) {
                MEM32(f + OFF_FACTORY_PRODUCTION) = 54;
            }
        }
    }
    if (g_cheats.instant_supers) {
        int n = vec_count(ADDR_SUPER_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t sc = vec_item(ADDR_SUPER_ARRAY, i);
            if (!sc || MEM32(sc + OFF_SUPER_OWNER) != player) continue;
            MEM8(sc + OFF_SUPER_IS_READY) = 1;
        }
    }
    if (g_cheats.god_mode || g_cheats.one_hit_kill || g_cheats.elite_units || g_cheats.instant_win) {
        int n = vec_count(ADDR_TECHNO_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t t = vec_item(ADDR_TECHNO_ARRAY, i);
            if (!t) continue;
            uint32_t owner = MEM32(t + OFF_TECHNO_OWNER);
            if (owner == player) {
                if (g_cheats.god_mode) MEM32(t + OFF_TECHNO_IRON_TIMER) = 100;
                if (g_cheats.elite_units) MEM32(t + OFF_TECHNO_VETERANCY) = 0x40000000u; /* float 2.0f: elite */
            } else if (owner && (g_cheats.one_hit_kill || g_cheats.instant_win)) {
                MEM32(t + OFF_TECHNO_HEALTH) = 0;
            }
        }
    }
    if (g_cheats.instant_win) {
        int n = vec_count(ADDR_HOUSE_ARRAY);
        for (int i = 0; i < n; i++) {
            uint32_t h = vec_item(ADDR_HOUSE_ARRAY, i);
            if (!h || h == player) continue;
            MEM8(h + OFF_HOUSE_DEFEATED) = 1;
        }
        MEM8(player + OFF_HOUSE_IS_WINNER) = 1;
        g_cheats.instant_win = 0;
    }
    if (g_cheats.reveal_map) {
        static int rev_tick;
        if (++rev_tick >= 30) { rev_tick = 0; reveal_map(player); }
    }
}

/* ---------------------------------------------------------------- touch UI */

enum {
    CHEAT_ROW_MONEY = 0,
    CHEAT_ROW_POWER,
    CHEAT_ROW_BUILD,
    CHEAT_ROW_SUPER,
    CHEAT_ROW_REVEAL,
    CHEAT_ROW_GOD,
    CHEAT_ROW_KILL,
    CHEAT_ROW_ELITE,
    CHEAT_ROW_AI,
    CHEAT_ROW_AI_LEVEL,
    CHEAT_ROW_AI_PRODUCE,
    CHEAT_ROW_AI_EXPAND,
    CHEAT_ROW_AI_ATTACK,
    CHEAT_ROW_ADD_MONEY,
    CHEAT_ROW_WIN,
    CHEAT_ROW_COUNT
};

static const char *ai_level_zh(int lv) {
    switch (lv) {
    case 0: return "简单";
    case 1: return "普通";
    case 2: return "困难";
    default: return "变态";
    }
}
static const char *ai_level_en(int lv) {
    switch (lv) {
    case 0: return "Easy";
    case 1: return "Normal";
    case 2: return "Hard";
    default: return "Brutal";
    }
}

static int g_panel_open = 0;
static int g_pressed = -2;   /* -2 none, -1 main button, >=0 row */

static int ui_scale(int w, int h) {
    int short_side = w < h ? w : h;
    return short_side >= 1000 ? 2 : 1;
}
static void button_rect(int w, int h, SDL_Rect *r) {
    int s = ui_scale(w, h);
    (void)h;
    /* small translucent corner handle instead of a big labelled box */
    r->x = 8 * s; r->y = 8 * s; r->w = 40 * s; r->h = 28 * s;
}
static void panel_rect(int w, int h, SDL_Rect *r) {
    int s = ui_scale(w, h);
    r->w = 400 * s;
    r->h = (CHEAT_ROW_COUNT * 46 + 56) * s;
    r->x = (w - r->w) / 2;
    r->y = (h - r->h) / 2;
}
static int row_at(int x, int y, int w, int h) {
    SDL_Rect p;
    int s = ui_scale(w, h);
    panel_rect(w, h, &p);
    if (x < p.x || x >= p.x + p.w || y < p.y || y >= p.y + p.h) return -1;
    int ry = p.y + 56 * s;
    if (y < ry) return -2;
    int row = (y - ry) / (46 * s);
    return row >= 0 && row < CHEAT_ROW_COUNT ? row : -2;
}

int hle_cheats_touch_down(int x, int y, int w, int h) {
    if (!in_battle()) return 0;
    if (!g_panel_open) {
        SDL_Rect b;
        button_rect(w, h, &b);
        if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) {
            g_pressed = -1;
            return 1;
        }
        return 0;
    }
    int row = row_at(x, y, w, h);
    if (row == -1) { g_panel_open = 0; g_pressed = -2; return 1; }
    g_pressed = row;
    return 1;
}

void hle_cheats_touch_move(int x, int y) {
    (void)x; (void)y;
}

void hle_cheats_touch_up(int x, int y) {
    (void)x; (void)y;
    if (g_pressed == -1) {
        g_panel_open = !g_panel_open;
    } else if (g_panel_open && g_pressed >= 0) {
        switch (g_pressed) {
        case CHEAT_ROW_MONEY:  g_cheats.infinite_money = !g_cheats.infinite_money; break;
        case CHEAT_ROW_POWER:  g_cheats.infinite_power = !g_cheats.infinite_power; break;
        case CHEAT_ROW_BUILD:  g_cheats.instant_build = !g_cheats.instant_build; break;
        case CHEAT_ROW_SUPER:  g_cheats.instant_supers = !g_cheats.instant_supers; break;
        case CHEAT_ROW_REVEAL: g_cheats.reveal_map = !g_cheats.reveal_map;
                               if (g_cheats.reveal_map) reveal_map(player_house()); break;
        case CHEAT_ROW_GOD:    g_cheats.god_mode = !g_cheats.god_mode; break;
        case CHEAT_ROW_KILL:   g_cheats.one_hit_kill = !g_cheats.one_hit_kill; break;
        case CHEAT_ROW_ELITE:  g_cheats.elite_units = !g_cheats.elite_units; break;
        case CHEAT_ROW_AI:     g_cheats.ai_takeover = !g_cheats.ai_takeover; break;
        case CHEAT_ROW_AI_LEVEL: g_cheats.ai_level = (g_cheats.ai_level + 1) & 3; break;
        case CHEAT_ROW_AI_PRODUCE: g_cheats.ai_produce = !g_cheats.ai_produce; break;
        case CHEAT_ROW_AI_EXPAND:  g_cheats.ai_expand = !g_cheats.ai_expand; break;
        case CHEAT_ROW_AI_ATTACK:  g_cheats.ai_attack = !g_cheats.ai_attack; break;
        case CHEAT_ROW_ADD_MONEY: {
            uint32_t player = player_house();
            if (player) MEM32(player + OFF_HOUSE_CREDITS) += 10000;
            break;
        }
        case CHEAT_ROW_WIN:    g_cheats.instant_win = 1; break;
        }
    }
    g_pressed = -2;
}

/* ---------------------------------------------------------------- drawing */

static TTF_Font *g_font;
static int g_font_size;
static int g_cjk;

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
    g_cjk = 0;
    for (int i = 0; font_candidates[i]; i++) {
        if (access(font_candidates[i], R_OK) == 0) {
            g_font = TTF_OpenFont(font_candidates[i], size);
            if (g_font) { g_cjk = 1; return; }
        }
    }
    const char *p = hle_font_file("MS Sans Serif", 0, 0);
    if (p) g_font = TTF_OpenFont(p, size);
}

static void draw_text(SDL_Renderer *ren, const char *text, int x, int y, SDL_Color c) {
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

static const char *row_label_zh(int row) {
    switch (row) {
    case CHEAT_ROW_MONEY: return "无限金钱";
    case CHEAT_ROW_POWER: return "无限电力";
    case CHEAT_ROW_BUILD: return "瞬间建造";
    case CHEAT_ROW_SUPER: return "无限超武";
    case CHEAT_ROW_REVEAL: return "全图视野";
    case CHEAT_ROW_GOD: return "单位无敌";
    case CHEAT_ROW_KILL: return "秒杀敌军";
    case CHEAT_ROW_ELITE: return "单位三星";
    case CHEAT_ROW_AI_PRODUCE: return "AI自动造兵";
    case CHEAT_ROW_AI_EXPAND: return "AI自动扩建";
    case CHEAT_ROW_AI_ATTACK: return "AI自动进攻";
    case CHEAT_ROW_ADD_MONEY: return "+10000 金钱";
    case CHEAT_ROW_WIN: return "立即获胜";
    }
    return "";
}
static const char *row_label_en(int row) {
    switch (row) {
    case CHEAT_ROW_MONEY: return "Infinite Money";
    case CHEAT_ROW_POWER: return "Infinite Power";
    case CHEAT_ROW_BUILD: return "Instant Build";
    case CHEAT_ROW_SUPER: return "Instant Superweapon";
    case CHEAT_ROW_REVEAL: return "Reveal Map";
    case CHEAT_ROW_GOD: return "Invincible Units";
    case CHEAT_ROW_KILL: return "One-hit Kill";
    case CHEAT_ROW_ELITE: return "Elite Units";
    case CHEAT_ROW_AI_PRODUCE: return "AI Auto Produce";
    case CHEAT_ROW_AI_EXPAND: return "AI Auto Expand";
    case CHEAT_ROW_AI_ATTACK: return "AI Auto Attack";
    case CHEAT_ROW_ADD_MONEY: return "+10000 Money";
    case CHEAT_ROW_WIN: return "Instant Win";
    }
    return "";
}
static int row_checked(int row) {
    switch (row) {
    case CHEAT_ROW_MONEY: return g_cheats.infinite_money;
    case CHEAT_ROW_POWER: return g_cheats.infinite_power;
    case CHEAT_ROW_BUILD: return g_cheats.instant_build;
    case CHEAT_ROW_SUPER: return g_cheats.instant_supers;
    case CHEAT_ROW_REVEAL: return g_cheats.reveal_map;
    case CHEAT_ROW_GOD: return g_cheats.god_mode;
    case CHEAT_ROW_KILL: return g_cheats.one_hit_kill;
    case CHEAT_ROW_ELITE: return g_cheats.elite_units;
    case CHEAT_ROW_AI: return g_cheats.ai_takeover;
    case CHEAT_ROW_AI_LEVEL: return g_cheats.ai_takeover;
    case CHEAT_ROW_AI_PRODUCE: return g_cheats.ai_produce;
    case CHEAT_ROW_AI_EXPAND: return g_cheats.ai_expand;
    case CHEAT_ROW_AI_ATTACK: return g_cheats.ai_attack;
    }
    return 0;
}

void hle_cheats_draw(SDL_Renderer *ren, int w, int h) {
    if (!ren || !in_battle()) return;
    int s = ui_scale(w, h);

    if (!g_panel_open) {
        SDL_Rect b;
        button_rect(w, h, &b);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        SDL_SetRenderDrawColor(ren, 18, 34, 58, 115);
        SDL_RenderFillRect(ren, &b);
        SDL_SetRenderDrawColor(ren, 210, 180, 90, 150);
        SDL_RenderDrawRect(ren, &b);
        int bx = b.x + 8 * s, bw = b.w - 16 * s;
        SDL_SetRenderDrawColor(ren, 255, 228, 150, 190);
        SDL_Rect l1 = { bx, b.y + 7 * s, bw, 2 * s };
        SDL_Rect l2 = { bx, b.y + 13 * s, bw, 2 * s };
        SDL_Rect l3 = { bx, b.y + 19 * s, bw, 2 * s };
        SDL_RenderFillRect(ren, &l1);
        SDL_RenderFillRect(ren, &l2);
        SDL_RenderFillRect(ren, &l3);
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
        if (g_cheats.ai_takeover) {
            ensure_font(16 * s);
            if (g_font) {
                char buf[96];
                snprintf(buf, sizeof(buf), g_cjk ? "AI接管中 · %s" : "AI ON · %s",
                         g_cjk ? ai_level_zh(g_cheats.ai_level) : ai_level_en(g_cheats.ai_level));
                draw_text(ren, buf, b.x, b.y + b.h + 6 * s, (SDL_Color){ 255, 224, 130, 235 });
            }
        }
        return;
    }

    ensure_font(20 * s);
    if (!g_font) return;

    SDL_Rect p;
    panel_rect(w, h, &p);
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(ren, 14, 22, 34, 232);
    SDL_RenderFillRect(ren, &p);
    SDL_SetRenderDrawColor(ren, 210, 180, 90, 235);
    SDL_RenderDrawRect(ren, &p);

    const char *title = g_cjk ? "作弊菜单" : "CHEATS";
    int tw = 0, th = 0;
    TTF_SizeUTF8(g_font, title, &tw, &th);
    draw_text(ren, title, p.x + (p.w - tw) / 2, p.y + (56 * s - th) / 2, (SDL_Color){ 255, 228, 150, 255 });

    for (int row = 0; row < CHEAT_ROW_COUNT; row++) {
        int y = p.y + (56 + row * 46) * s;
        int on = row_checked(row);
        int pressed = g_pressed == row;
        if (on || pressed) {
            SDL_Rect hl = { p.x + 6 * s, y + 3 * s, p.w - 12 * s, 40 * s };
            SDL_SetRenderDrawColor(ren, on ? 28 : 40, on ? 80 : 70, on ? 130 : 110, pressed ? 230 : 170);
            SDL_RenderFillRect(ren, &hl);
        }
        int bx = p.x + 18 * s, by = y + 11 * s, bs = 18 * s;
        SDL_Rect box = { bx, by, bs, bs };
        SDL_SetRenderDrawColor(ren, 200, 200, 200, 240);
        SDL_RenderDrawRect(ren, &box);
        if (on) {
            SDL_Rect in = { bx + 4 * s, by + 4 * s, bs - 8 * s, bs - 8 * s };
            SDL_SetRenderDrawColor(ren, 120, 235, 140, 255);
            SDL_RenderFillRect(ren, &in);
        }
        char label_buf[96];
        const char *label = g_cjk ? row_label_zh(row) : row_label_en(row);
        if (row == CHEAT_ROW_AI) {
            label = g_cjk ? (g_cheats.ai_takeover ? "AI接管：开启中" : "AI接管：关闭")
                          : (g_cheats.ai_takeover ? "AI Takeover: ON" : "AI Takeover: OFF");
        } else if (row == CHEAT_ROW_AI_LEVEL) {
            snprintf(label_buf, sizeof(label_buf), g_cjk ? "AI强度：%s" : "AI Strength: %s",
                     g_cjk ? ai_level_zh(g_cheats.ai_level) : ai_level_en(g_cheats.ai_level));
            label = label_buf;
        }
        SDL_Color col = (SDL_Color){ 235, 238, 242, 255 };
        if (row >= CHEAT_ROW_ADD_MONEY && !g_cjk) col = (SDL_Color){ 255, 228, 150, 255 };
        draw_text(ren, label, p.x + 52 * s, y + (46 * s - th) / 2, col);
    }
    SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
}
