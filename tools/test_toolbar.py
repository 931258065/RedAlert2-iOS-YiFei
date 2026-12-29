from pathlib import Path
import tempfile,subprocess
src=Path(__file__).resolve().parents[1]/'src/win32hle'
code="""
#include <assert.h>
#include "mobile_touch_gesture.h"
int main(void){
 MobileTouchGesture t; MobileTouchGestureOutput o;
 MobileTouchGesture_Init(&t);
 MobileTouchGesture_Begin(&t,1,715,558,100,&o);
 t.score_tap=1;
 MobileTouchGesture_Update(&t,850,&o);
 MobileTouchGesture_EndAt(&t,1,720,560,900,&o);
 assert(o.count==3 && o.events[1].type==MOBILE_TOUCH_LEFT_DOWN && o.events[1].x==715);
 assert(!t.score_tap);
 for(int w=800;w<=1280;w+=480){
  for(int y=160;y<=228;y++) {
   MobileTouchGesture_Begin(&t,1,w-106,y,100,&o);
   MobileTouchGesture_TargetToolbar(&t,1,w,1);
   t.sidebar_down_ms=100;
   MobileTouchGesture_Update(&t,800,&o);
   MobileTouchGesture_EndAt(&t,1,w-102,y+2,820,&o);
   assert(o.count==3 && o.events[1].type==(y<228?MOBILE_TOUCH_LEFT_DOWN:MOBILE_TOUCH_RIGHT_DOWN));
  }
  for(unsigned ms=349;ms<=351;ms++){
   MobileTouchGesture_Begin(&t,1,w-88,360,100,&o);
   MobileTouchGesture_TargetToolbar(&t,1,w,0);
   t.sidebar_down_ms=UINT32_MAX-50;
   if(ms==349) MobileTouchGesture_Update(&t,700,&o);
   MobileTouchGesture_EndAt(&t,1,w-80,365,t.sidebar_down_ms+ms,&o);
   assert(o.count==3 && o.events[1].type==(ms<350?MOBILE_TOUCH_LEFT_DOWN:MOBILE_TOUCH_RIGHT_DOWN));
  }
  MobileTouchGesture_Begin(&t,1,w-88,360,100,&o);
  MobileTouchGesture_TargetToolbar(&t,1,w,0);
  MobileTouchGesture_Update(&t,500,&o);
  MobileTouchGesture_Move(&t,1,w-240,360,&o);
  assert(!t.box_select_active);
  MobileTouchGesture_EndAt(&t,1,w-240,360,600,&o);
  assert(!o.count);
  for(int drift=-14;drift<=14;drift++){
   MobileTouchGesture_Begin(&t,1,w-132,180,100,&o);
   MobileTouchGesture_TargetToolbar(&t,1,w,1);
   MobileTouchGesture_End(&t,1,w-132+drift,180, &o);
   assert(o.count==3 && o.events[1].type==MOBILE_TOUCH_LEFT_DOWN && o.events[1].x==w-132);
  }
  MobileTouchGesture_Begin(&t,1,w-88,360,100,&o);
  MobileTouchGesture_TargetToolbar(&t,1,w,1);
  MobileTouchGesture_Update(&t,500,&o);
  MobileTouchGesture_End(&t,1,w-80,365,&o);
  assert(o.count==3 && o.events[1].type==MOBILE_TOUCH_RIGHT_DOWN && o.events[1].x==w-88);
  MobileTouchGesture_Begin(&t,1,w-132,180,100,&o);
  MobileTouchGesture_TargetToolbar(&t,1,w,0);
  MobileTouchGesture_End(&t,1,w-80,180,&o);
  assert(!o.count);
  MobileTouchGesture_Begin(&t,1,300,200,100,&o);
  MobileTouchGesture_TargetToolbar(&t,1,w,1);
  MobileTouchGesture_End(&t,1,300,200,&o);
  assert(!o.count);
  MobileTouchGesture_Begin(&t,1,300,200,100,&o);
  MobileTouchGesture_TargetToolbar(&t,1,w,0);
  MobileTouchGesture_Update(&t,500,&o);
  MobileTouchGesture_End(&t,1,300,200,&o);
  assert(o.count==3 && o.events[1].type==MOBILE_TOUCH_RIGHT_DOWN);
 }
}
"""
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'test'
 subprocess.run(['cc','-I',str(src),'-x','c','-','-o',exe],input=code,text=True,check=True)
 subprocess.run([exe],check=True)
print('Toolbar and cancel checks passed')
