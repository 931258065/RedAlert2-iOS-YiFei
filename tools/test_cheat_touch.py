"""Exercise menu input with stub game actions and a deterministic clock."""
from pathlib import Path
import subprocess, tempfile
root=Path(__file__).resolve().parents[1]/'src/win32hle'
s=(root/'cheats.c').read_text()
h=(root/'cheats.h').read_text()
code = """
#include <assert.h>
#include <stdint.h>
static unsigned faction=1;
static int stock_yuri,plant;
#define yuri_has_building(p,id) plant
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {int x,y,w,h;} SDL_Rect;
typedef struct {int x,y;} SDL_Point;
static int SDL_PointInRect(SDL_Point *p,SDL_Rect *r) {
 return p->x>=r->x && p->x<r->x+r->w && p->y>=r->y && p->y<r->y+r->h;
}
static uint32_t ticks;
#define SDL_GetTicks() ticks
#define in_battle() 1
#define player_house() 1
#define reveal_map(x)
#define credit_bonus(x,y)
#define rush_player_production(x)
#define grant_specials(x,n) ((n)?1:6)
#define ready_player_supers(x)
#define damage_all_enemies(x) nukes++
int nukes, order;
#define send_idle_tanks(p) 3
#define queue_order(p,i) (order=(i))
""" + h[h.index("typedef struct"):h.index("extern HleCheatState")] + "HleCheatState g_cheats;\n"
code += s[s.index("static const char *order_ids"):s.index("static const char *order_zh")]
code += s[s.index("static uint32_t repeat_house"):s.index("static int factory_busy(")]
code += s[s.index("enum {",s.index("touch UI")):s.index("/* ---------------------------------------------------------------- drawing")]
code += """
void tap(int x,int y) {
 assert(hle_cheats_touch_down(x,y,800,600));
 hle_cheats_touch_up(x,y);
}
int main(void) {
 tap(15,15); assert(g_panel_open);
 tap(350,502); assert(g_page==1);
 tap(400,145); assert(g_cheats.ai_takeover);
 hle_cheats_touch_down(400,326,800,600); ticks+=700; hle_cheats_touch_up(400,326);
 assert(hunt_sent==3 && !g_cheats.ai_attack);
 tap(400,326); assert(g_cheats.ai_attack);
 hle_cheats_touch_down(400,238,800,600); ticks+=650; hle_cheats_touch_up(400,238);
 assert(order==8 && !g_cheats.ai_produce);
 tap(484,502); assert(g_page==3);
 tap(400,150); assert(!order_missing_plant);
 stock_yuri=1;
 tap(400,150); assert(order_missing_plant);
 tap(400,194); assert(!order_missing_plant);
 plant=1;
 tap(400,150); assert(!order_missing_plant);
 stock_yuri=0;
 for(int i=0;i<8;i++){tap(400,150+i*44); assert(order==i);}
 for(int j=0;j<5;j++){
    int i=(int[]){0,4,2,2,6}[j];
    hle_cheats_touch_down(400,150+i*44,800,600);
    ticks+=601; hle_cheats_touch_up(400,150+i*44);
    assert(repeat_choice[0]==((int[]){1,1,3,0,7})[j]);
    assert(repeat_choice[1]==(j?5:0));
 }
 ticks=0;
 faction=4;assert(!strcmp(order_name(0),"CLTNK") && order_lane(6)==2 && order_lane(4)==0);
 faction=5;assert(!strcmp(order_name(0),"CHTNK") && !strcmp(order_name(7),"CMCV"));
 faction=6;assert(!strcmp(order_name(0),"CBLTNK") && !strcmp(order_name(7),"CBMCV"));
 assert(!strcmp(order_name(6),"CCPLA") && !strcmp(order_name(8),"CCENG") && order_lane(6)==2);
 faction=3;assert(order_lane(4)==0 && order_lane(5)==0);
 assert(!strcmp(order_name(0),"LTNK") && !strcmp(order_name(7),"PCV"));
 faction=1;
 tap(568,502); assert(g_page==4); tap(400,145); assert(special_count==1 && !nukes); tap(400,414); assert(special_count==6);
 tap(400,502); assert(g_page==2);
 hle_cheats_touch_down(400,282,800,600); ticks+=700; hle_cheats_touch_up(400,282);
 assert(special_count==6);
 hle_cheats_touch_down(400,325,800,600); ticks+=700; hle_cheats_touch_up(400,325);
 assert(special_count==1 && !nukes);
 for(int i=1;i<=5;i++){tap(400,457); assert(g_cheats.production_focus==i%5);}
 tap(400,325); assert(!nukes);
 ticks+=3100;
 tap(400,325); assert(!nukes);
 tap(400,325); assert(nukes==1);
 tap(400,365); assert(!g_cheats.instant_win);
 tap(400,365); assert(g_cheats.instant_win);
 tap(400,410); assert(!g_panel_open && !g_cheats.ai_takeover && !g_cheats.production_focus);
 assert(!repeat_choice[0] && !repeat_choice[1]);
 assert(g_cheats.ai_attack && g_cheats.ai_produce && g_cheats.ai_expand);
 tap(15,15); hle_cheats_touch_down(400,145,800,600);
 hle_cheats_touch_move(400,200); hle_cheats_touch_up(400,145);
 assert(!g_cheats.infinite_money);
 tap(400,145); assert(g_cheats.infinite_money);
}
"""
with tempfile.TemporaryDirectory() as d:
    exe=Path(d)/'test'
    subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
    subprocess.run([exe],check=True)
print("menu input checks passed")
