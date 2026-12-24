/* PC test harness: runs frames, writes screenshots, sound and a log */
#include "hw.h"
#include <stdarg.h>
#include "state.h"
extern u16 present_buf[2][640*512]; extern GpuDisp present_disp[2]; extern volatile int present_idx; int game_boot(void);
#ifdef TRACE_FN
u32 fn_ring[4096]; unsigned fn_ri;
#endif
static int fr;
#ifdef PROF
__attribute__((noinline)) void prof_mark(void){__asm__ volatile("nop");}
#endif
void lg(const char*f,...){va_list a;va_start(a,f);fprintf(stderr,"[%d] ",fr);vfprintf(stderr,f,a);fputc('\n',stderr);va_end(a);}
void psx_die(const char*f,...){va_list a;va_start(a,f);fprintf(stderr,"[%d] DIE: ",fr);vfprintf(stderr,f,a);fputc('\n',stderr);va_end(a);
#ifdef TRACE_FN
    for(int i=48;i>0;i--)fprintf(stderr,"%08x ",fn_ring[(fn_ri-i)&4095]); fputc('\n',stderr);
#endif
    {FILE*r=fopen("/tmp/ram.bin","wb");fwrite(ram,1,RAM_SIZE,r);fclose(r);} for(int i=0;i<32;i++)fprintf(stderr,"r%d=%08x ",i,cpu.r[i]); fputc('\n',stderr);
    exit(2);}
static void shot(const char*n){GpuDisp*d=&present_disp[present_idx];FILE*o=fopen(n,"wb");fprintf(o,"P6\n%d %d\n255\n",d->w,d->h);for(int i=0;i<d->w*d->h;i++){u16 p=d->off?0:present_buf[present_idx][i];u8 c[3]={(u8)((p&31)*255/31),(u8)((p>>5&31)*255/31),(u8)((p>>10&31)*255/31)};fwrite(c,1,3,o);}fclose(o);}
/* script: lines "frame button-mask-hex(active high) frames" */
int main(int c,char**v){
    int n=600,every=60,rs=0; const char*dir="/tmp/shots",*disc=0,*script=0,*wav=0,*card=0; for(int i=1;i<c;i++){if(!strcmp(v[i],"-n"))n=atoi(v[++i]);else if(!strcmp(v[i],"-e"))every=atoi(v[++i]);else if(!strcmp(v[i],"-v"))g_verbose++;else if(!strcmp(v[i],"-s"))script=v[++i];else if(!strcmp(v[i],"-o"))dir=v[++i];else if(!strcmp(v[i],"-w"))wav=v[++i];else if(!strcmp(v[i],"-c"))card=v[++i];else if(!strcmp(v[i],"-r"))rs=atoi(v[++i]);else disc=v[i];}
    if(disc_open(disc)){puts("no disc");return 1;} {extern int fake_lag;fake_lag=getenv("LAG")?atoi(getenv("LAG")):0;} {extern int quick_steps;if(getenv("QUICK"))quick_steps=atoi(getenv("QUICK"));} int e=game_boot(); if(e){printf("boot %d\n",e);return 1;}
    if(card){FILE*f=fopen(card,"rb");if(f){if(fread(card_img[0],1,0x20000,f)!=0x20000)lg("short card");fclose(f);}else{void card_format(int);card_format(0);}}else{void card_format(int);card_format(0);}
    struct{int f,m,n;}sc[400];int ns=0; if(script){FILE*f=fopen(script,"r");while(ns<400&&fscanf(f,"%d %x %d",&sc[ns].f,&sc[ns].m,&sc[ns].n)==3)ns++;fclose(f);}
    FILE*w=wav?fopen(wav,"wb"):0; static s16 a[735*2]; s64 pk=0;
    for(fr=0;fr<n;fr++){ u16 b=0;for(int i=0;i<ns;i++)if(fr>=sc[i].f&&fr<sc[i].f+sc[i].n)b|=sc[i].m; if(rs&&fr>1700){static u16 cur;static u32 q;if(!q)q=rs*7919+1;if(fr%7==0){q=q*1664525+1013904223;u32 x=q>>8;cur=0;static const u16 k[16]={0x4000,0x4000,0x2000,0x8000,0x1000,0x4000,0,0,0x20,0x80,0x20,0x80,0x10,0x40,0x4000,0};cur|=k[x&15]|k[x>>4&15];if((x>>8&63)==0)cur|=8;if((x>>14&7)==0)cur|=(x>>17&1)?0x800:0x400;}b|=cur;} pad_btn[0]=~b; {extern int gpu_trace;static int tf=-2;if(tf==-2)tf=getenv("GT")?atoi(getenv("GT")):-1;gpu_trace=fr==tf||fr==tf+1; extern int gte_dbg;extern u32 gte_cnt[64]; if(tf>0&&fr==tf){gte_dbg=12;memset(gte_cnt,0,256);} if(tf>0&&fr==tf+2)for(int i=0;i<64;i++)if(gte_cnt[i])lg("gte op %02x x%u",i,gte_cnt[i]);} {static int sg=-2;if(sg==-2)sg=getenv("STAGE")?atoi(getenv("STAGE")):-1;if(sg>=0)RAMP(u32,0x8005f8b8)=sg;} {static int S0=-2,L0;if(S0==-2){S0=getenv("SAVEAT")?atoi(getenv("SAVEAT")):-1;L0=getenv("LOADAT")?atoi(getenv("LOADAT")):-1;} if(fr==S0){int p=state_pack(); lg("save %d %d",p,state_write("/tmp/st.bin"));} if(fr==L0)lg("load %d",state_load("/tmp/st.bin"));} 
#ifdef PROF
        {static int P[16],np=-1;if(np<0){np=0;char*q=getenv("MARK");while(q&&*q&&np<16){P[np++]=strtol(q,&q,10);if(*q==',')q++;}} for(int i=0;i<np;i++)if(fr==P[i]||fr==P[i]+4)prof_mark();}
#endif
        game_resume();
#ifdef GPROF
        {extern u32 gp_px[4][3][5][2],gp_n;static u32 af,an;af++;an++; if(every&&fr%every==0){char t[900];int l=0;u32 tot=0;for(int i=0;i<120;i++){u32 q=((u32*)gp_px)[i]/an;tot+=q;if(q>2000)l+=sprintf(t+l," T%dC%dS%dQ%d:%u",i/30,i/10%3,i/2%5,i&1,q);}lg("PX per vbl %u spans %u:%s",tot,gp_n/an,t);memset(gp_px,0,sizeof gp_px);gp_n=an=0;}}
#endif
        spu_mix(a,735); for(int i=0;i<1470;i++)pk+=abs(a[i]); if(w)fwrite(a,1,sizeof a,w);
        if(every&&fr%every==0){char t[200];snprintf(t,200,"%s/f%05d.ppm",dir,fr);shot(t);} if(fr%300==0){extern int gpu_bars,gpu_jobs;{extern volatile u32 gpu_skips;lg("left out %u",gpu_skips);gpu_skips=0;} lg("jobs %d bars %d",gpu_jobs/300,gpu_bars/300);gpu_jobs=gpu_bars=0;lg("audio avg %d  overlay %u/%u",(int)(pk/(300*1470)),RAMP(u32,0x800643c0),RAMP(u32,0x800d3b00));pk=0;} }
#ifdef TRACE_FN
    if(g_verbose>2){ u32 seen[600];int n2=0; for(int i=4095;i>0;i--){u32 f=fn_ring[(fn_ri-i)&4095];int k;for(k=0;k<n2&&seen[k]!=f;k++);if(k==n2&&n2<600)seen[n2++]=f;} fprintf(stderr,"pc %08x ra %08x cyc %d\n",cpu.pc,cpu.r[31],cpu.cyc);fprintf(stderr,"FNS:");for(int i=0;i<n2;i++)fprintf(stderr," %08x",seen[i]);fputc('\n',stderr); FILE*r=fopen("/tmp/ram.bin","wb");fwrite(ram,1,RAM_SIZE,r);fclose(r);r=fopen("/tmp/vram.bin","wb");fwrite(vram,2,1024*512,r);fclose(r); }
#endif
    if(w)fclose(w); if(card){FILE*f=fopen(card,"wb");fwrite(card_img[0],1,0x20000,f);fclose(f);} return 0; }
