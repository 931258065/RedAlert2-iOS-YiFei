"""Check scoreboard timer fairness under repeated late frames."""
from pathlib import Path
import subprocess, tempfile
s=(Path(__file__).resolve().parents[1]/'src/win32hle/user32.c').read_text()
block=s[s.index('    if (!(lo || hi) || (WM_TIMER'):s.index('static void put_msg(')]
code="""
#include <stdint.h>
#include <assert.h>
#include <string.h>
#define MAX_TIMERS 64
#define WM_TIMER 275
typedef struct {unsigned dlgproc;} win_t;
typedef struct {unsigned hwnd,message,wParam,lParam,time;} msg_t;
static win_t dialog;
static unsigned now_ms;
#define W(x) (&dialog)
#define is_descendant(x,y) 0
#define hle_ticks_ms() now_ms
static struct {unsigned hwnd,id,elapse,due,proc,used;} g_timer[MAX_TIMERS];
static int next(msg_t *out,unsigned hwnd,int remove){
    unsigned lo=0,hi=0;
""" + block + """
int main(void){
 msg_t m;
 dialog.dlgproc=0x005C9B10;
 for(unsigned i=0;i<8;i++){
  g_timer[i].hwnd=i+1;g_timer[i].used=1;g_timer[i].elapse=1;
 }
 for(unsigned i=0;i<80;i++){
  now_ms+=33;
  assert(next(&m,0,0) && m.hwnd==i%8+1);
  assert(next(&m,0,1) && m.hwnd==i%8+1);
 }
 now_ms+=33;
 assert(next(&m,5,1) && m.hwnd==5);
 dialog.dlgproc=0;
 assert(next(&m,0,1) && m.hwnd==1);
}
"""
with tempfile.TemporaryDirectory() as d:
 exe=Path(d)/'timer'
 subprocess.run(['cc','-x','c','-','-o',exe],input=code,text=True,check=True)
 subprocess.run([exe],check=True)
print('Score timer fairness, peek, filtering and non-score checks passed')
