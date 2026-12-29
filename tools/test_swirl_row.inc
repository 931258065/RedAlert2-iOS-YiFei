static uint32_t results[2][16],yields;
static uint16_t pixels[1284*960];
static void tick(void){ yields++; }
static void check(int w,int h,float angle,int fade,int rounding) {
 const int stride=w+4;
 assert((size_t)stride*h<=sizeof pixels/sizeof *pixels);
 for(int i=0;i<stride*h;i++) MEM16(0xb00000+2*i)=(uint16_t)(i*31337);
 *(float*)ADDR(0xa9faa0)=angle;
 for(int j=0;j<2;j++) {
  memset((void*)ADDR(0xe00000),0,2*stride*h);
  g_esp=0x40000;g_ecx=0xe00000;g_edx=0xb00000;
  g_ebx=g_edi=g_esi=g_ebp=g_eax=0;
  g_fpu_cw=0x37f;MEM32(0x822d80)=0x37f|(rounding<<10);
  g_backedges=65535-(w%64);yields=0;
  MEM32(g_esp+4)=fade;MEM32(g_esp+8)=w;MEM32(g_esp+12)=h;MEM32(g_esp+16)=4;MEM32(g_esp+20)=stride;
  clock_t t=clock();
  if(j)sub_0053C0A0();else reference();
  if(w>=640)printf("%dx%d %s %.3f ms\n",w,h,j?"optimized":"reference",1000.0*(clock()-t)/CLOCKS_PER_SEC);
  uint32_t v[]={g_eax,g_ebx,g_ecx,g_edx,g_esp,g_ebp,g_esi,g_edi,g_flag_k,g_flag_a,g_flag_b,g_flag_cf,g_backedges,yields,g_fpu_cw,g_fp_top};
  memcpy(results[j],v,sizeof v);
  if(!j)memcpy(pixels,(void*)ADDR(0xe00000),2*stride*h);
  else {
   assert(!memcmp(results[0],results[1],sizeof v));
   assert(!memcmp(pixels,(void*)ADDR(0xe00000),2*stride*h));
  }
 }
}
int main(void) {
 g_mem_base=(ptrdiff_t)memory; recomp_yield_hook=tick;
 *(float*)ADDR(0x7e2ac8)=1;*(float*)ADDR(0x7eaa00)=5.0f;
 *(float*)ADDR(0x8223b0)=2607.594482421875f;*(float*)ADDR(0x8223b4)=2607.594482421875f;
 for(int i=0;i<10240;i++)*(float*)ADDR(0x84f084+i*4)=sin(i*6.283185307/8192);
 for(int i=0;i<128;i++)check(17+i,9+i%31,(i-64)*0.25f,i*2,i%4);
 for(int rc=0;rc<4;rc++) {
  check(1,12,0.0f,0,rc);
  check(2,1,-0.001f,256,rc);
  check(101,61,6.283185f,257,rc);
  check(257,193,-9.12f,256,rc);
  check(320,240,3.14159f,127,rc);
 }
 check(640,480,0.65f,128,3);
 check(1280,960,0.65f,128,3);
}
