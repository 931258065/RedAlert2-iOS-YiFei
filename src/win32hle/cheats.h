#ifndef HLE_CHEATS_H
#define HLE_CHEATS_H

#include <stdint.h>
#include <SDL2/SDL.h>

typedef struct {
    int infinite_money;
    int infinite_power;
    int instant_build;
    int instant_supers;
    int reveal_map;
    int god_mode;
    int one_hit_kill;
    int elite_units;
    int instant_win;     /* one-shot action, cleared after it runs */
    int ai_takeover;     /* AI plays the player's house */
    int ai_level;        /* 0 easy, 1 normal, 2 hard, 3 brutal */
    int ai_produce;      /* AI auto production / unit creation */
    int ai_expand;       /* AI auto base building */
    int ai_attack;       /* AI attack triggers */
} HleCheatState;

extern HleCheatState g_cheats;

void hle_cheats_tick(void);
void hle_cheats_draw(SDL_Renderer *ren, int w, int h);
int  hle_cheats_touch_down(int x, int y, int w, int h);   /* 1 if the touch belongs to the cheat UI */
void hle_cheats_touch_move(int x, int y);
void hle_cheats_touch_up(int x, int y);

#endif
