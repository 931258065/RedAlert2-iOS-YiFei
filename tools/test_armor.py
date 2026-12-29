"""Verify that automatic tank orders respect the human queue."""
from pathlib import Path
import tempfile,subprocess
s=(Path(__file__).resolve().parents[1]/'src/win32hle/cheats.c').read_text()
screen=(Path(__file__).resolve().parents[1]/'src/win32hle/screen.c').read_text()
release=screen[screen.index('            int production = g_touch_gesture.sidebar_button'):screen.index('            process_gesture_output(&out);',screen.index('            int production = g_touch_gesture.sidebar_button'))]
code="""
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <assert.h>
static int stock_yuri, rushed;
#define rush_matching(player,focus) do { assert((focus)==1); ++rushed; } while(0)
#define order_name(i) order_ids[i]
static unsigned faction=2,repeat_choice[2],ticks=10000,busy,calls,kind;
static const char *order_ids[]={"HTNK","MTNK","","MIND","","","DISK"};
static struct {int ai_takeover,ai_level,ai_produce,ai_attack,production_focus,instant_build,ai_expand;} g_cheats={1,3,1,1,0};
#define SDL_GetTicks() ticks
#define factory_busy(p,l) busy
static int miners, lab, needs_pcv;
#define yuri_needs_pcv(p) needs_pcv
#define yuri_lab_ready(p) lab
static unsigned recoveries;
#define recover_yuri_plant(p) (++recoveries)
#define advance_yuri_vehicle(p) (++miners)
#define queue_order(p,k) (calls++,kind=k,1)
"""+s[s.index('/* Use idle factory time'):s.index('/* ---------------------------------------------------------------- touch UI')]+"""
#include "mobile_touch_gesture.h"
static void gesture(int y,int drift,unsigned duration,int button){
 MobileTouchGesture g_touch_gesture;
 MobileTouchGestureOutput out;
 int fid=1,gx=1164+drift,gy=y,g_src_h=960;
 struct {struct {unsigned timestamp;} tfinger;} e={{100+duration}};
 MobileTouchGesture_Init(&g_touch_gesture);
 MobileTouchGesture_Begin(&g_touch_gesture,fid,1164,y,100,&out);
 MobileTouchGesture_TargetToolbar(&g_touch_gesture,1,1280,0);
 """+release+"""
 if(button<0) assert(!out.count);
 else assert(out.count==3 && out.events[1].type==button);
}
int main(void){
 reinforce_armor(1);assert(calls==1 && kind==0);
 reinforce_armor(1);assert(calls==1);
 ticks+=5000;busy=1;reinforce_armor(1);assert(calls==1);
 ticks+=5000;busy=0;repeat_choice[0]=8;reinforce_armor(1);assert(calls==1);
 repeat_choice[0]=0;faction=3;reinforce_armor(1);assert(calls==1);
 faction=1;g_cheats.ai_level=2;reinforce_armor(1);assert(calls==1);
 g_cheats.ai_level=3;g_cheats.ai_attack=0;reinforce_armor(1);assert(calls==1);
 g_cheats.ai_attack=1;g_cheats.production_focus=2;reinforce_armor(1);assert(calls==1);
 g_cheats.production_focus=0;reinforce_armor(1);assert(calls==2 && kind==1);
 ticks+=4900;
 gesture(180,0,100,MOBILE_TOUCH_LEFT_DOWN);assert(armor_interval==5000);
 gesture(248,20,400,-1);assert(armor_interval==5000);
 gesture(248,3,349,MOBILE_TOUCH_LEFT_DOWN);assert(armor_interval==8000);
 ticks+=4000;gesture(248,4,350,MOBILE_TOUCH_RIGHT_DOWN);
 ticks+=7999;reinforce_armor(1);assert(calls==2);
 ticks++;reinforce_armor(1);assert(calls==3);
 ticks=UINT32_MAX-2000;hle_cheats_manual_production();
 ticks+=7999;reinforce_armor(1);assert(calls==3);
 ticks++;reinforce_armor(1);assert(calls==4);
 faction=3;stock_yuri=1;
 ticks+=5000;reinforce_armor(1);assert(calls==5 && kind==0 && rushed==1 && armor_interval==3000);
 ticks+=5000;busy=1;reinforce_armor(1);assert(calls==5 && rushed==1 && armor_interval==1000 && miners==1);
 busy=0;ticks+=1000;reinforce_armor(1);assert(calls==5 && armor_interval==500);
 ticks+=499;reinforce_armor(1);assert(calls==5);
 busy=1;ticks++;reinforce_armor(1);assert(calls==5 && armor_interval==1000 && miners==2);
 busy=0;ticks+=1000;reinforce_armor(1);assert(calls==5 && armor_interval==500);
 ticks+=500;reinforce_armor(1);assert(calls==6 && kind==1 && rushed==2);
 hle_cheats_manual_production();ticks+=6000;reinforce_armor(1);assert(calls==6 && rushed==2);
 ticks+=2000;g_cheats.production_focus=1;reinforce_armor(1);assert(calls==7 && rushed==2);
 busy=1;ticks+=5000;reinforce_armor(1);assert(miners==2);
 g_cheats.production_focus=0;hle_cheats_manual_production();
 ticks+=7999;reinforce_armor(1);assert(miners==2);
 busy=0;lab=1;ticks++;reinforce_armor(1);assert(kind==6);
 for(int i=0;i<4;i++){ticks+=3000;reinforce_armor(1);}
 assert(kind==3);
 lab=0;
 for(int i=0;i<4;i++){ticks+=3000;reinforce_armor(1);}
 assert(kind==1);
 ticks+=3000;reinforce_armor(1);assert(kind==0);
 hle_cheats_manual_production();
 reset_armor_schedule();
 assert(armor_interval==0 && armor_last_order==0 && yuri_next==0);
 reinforce_armor(1);assert(kind==0 && yuri_next==1);
 assert(recoveries==0);
 g_cheats.ai_expand=1;busy=1;
 hle_cheats_manual_production();
 ticks+=7999;reinforce_armor(1);assert(recoveries==0);
 ticks++;reinforce_armor(1);assert(recoveries==1);
 g_cheats.instant_build=1;
 ticks+=5000;reinforce_armor(1);assert(recoveries==1);
 g_cheats.instant_build=0;g_cheats.production_focus=1;
 ticks+=5000;reinforce_armor(1);assert(recoveries==1);
 g_cheats.production_focus=0;repeat_choice[0]=2;
 ticks+=5000;reinforce_armor(1);assert(recoveries==1);
 repeat_choice[0]=0;stock_yuri=0;faction=1;
 ticks+=5000;reinforce_armor(1);assert(recoveries==1);
 stock_yuri=1;faction=3;g_cheats.ai_takeover=0;
 ticks+=5000;reinforce_armor(1);assert(recoveries==1);
 g_cheats.ai_takeover=1;needs_pcv=1;busy=0;
 unsigned before=calls;
 hle_cheats_manual_production();ticks+=7999;reinforce_armor(1);assert(calls==before);
 ticks++;reinforce_armor(1);assert(calls==before+1 && kind==7);
 g_cheats.ai_expand=0;ticks+=5000;reinforce_armor(1);assert(kind!=7);
}
"""
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'armor'
 subprocess.run(['cc','-I',str(Path(__file__).resolve().parents[1]/'src/win32hle'),'-x','c','-','-o',exe],input=code.encode(),check=True)
 subprocess.run([exe],check=True)
print('Armor queue checks passed')
