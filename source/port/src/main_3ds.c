/* Digimon Rumble Arena on the Nintendo 3DS: screen, sound, buttons and the touch screen
   around the game's own code, which was turned into C ahead of time. The player's disc
   image is read from sdmc:/3ds/DigimonRumbleArena/ . */
#include <3ds.h>
#include <citro2d.h>
#include <dirent.h>
#include <malloc.h>
#include <stdarg.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "hw.h"
#include "state.h"
#ifndef VERSION
#define VERSION "v0.4"
#endif
#define TITLE "Digimon Rumble Arena"
#define DIR_BASE "sdmc:/3ds/DigimonRumbleArena"
u32 __stacksize__=256*1024;
int game_boot(void); void disc_thread(void); void disc_close(void); void card_format(int);
void gpu_thread(void*); void gpu_thread_init(void); void gpu_thread_stop(void); void gpu_helper_thread(void*); void gpu_helper_stop(int); int gpu_probe(void); void gpu_idle_thread(void*); void gpu_idle_begin(u32); void gpu_idle_end(void); void gpu_idle_stop(void); extern volatile int gpu_core,gpu_helper_core; extern volatile u32 gpu_idle_ticks; void gpu_sync(void);
extern u16*present_lin[3]; extern GpuDisp present_disp[3]; extern volatile int present_idx; extern volatile u32 present_seq; extern volatile int gpu_helper; extern volatile u32 gpu_skips,gpu_wait_ticks; extern u32 gpu_reads,disc_seeks; extern volatile u32 gpu_busy_ticks,gpu_help_ticks;

/* ---- log: kept in memory, written when there is time */
static char log_b[32768]; static int log_n; static LightLock log_l; static int logopen; static u32 frame_no;
static void vlog_(const char*f,va_list a){ LightLock_Lock(&log_l); if(log_n<(int)sizeof log_b-400){ log_n+=snprintf(log_b+log_n,16,"[%lu] ",frame_no); int k=vsnprintf(log_b+log_n,300,f,a); log_n+=k>299?299:k; log_b[log_n++]='\n'; } LightLock_Unlock(&log_l); }
void lg(const char*f,...){ if(!strncmp(f,"tty",3)&&!g_verbose)return; va_list a;va_start(a,f);vlog_(f,a);va_end(a); }
static void log_flush(void){ LightLock_Lock(&log_l); if(log_n){ FILE*o=fopen(DIR_BASE "/log.txt",logopen?"a":"w"); if(o){fwrite(log_b,1,log_n,o);fclose(o);logopen=1;} log_n=0; } LightLock_Unlock(&log_l); }

/* ---- screens */
static C3D_RenderTarget*top,*bottom; static C2D_TextBuf tbuf;
static void text(const char*s,float x,float y,float z,u32 col,int mid){ C2D_Text t; C2D_TextParse(&t,tbuf,s); C2D_TextOptimize(&t); if(mid){float w,h;C2D_TextGetDimensions(&t,z,z,&w,&h);x-=w/2;y-=h/2;}
    C2D_DrawText(&t,C2D_WithColor,x+1,y+1,0.5f,z,z,C2D_Color32(0,0,0,160)); C2D_DrawText(&t,C2D_WithColor,x,y,0.5f,z,z,col); }
#define WHITE C2D_Color32(255,255,255,255)
#define GOLD C2D_Color32(0xff,0xd0,0x28,255)
#define PALE C2D_Color32(0xb0,0xbc,0xe0,255)
static void message(const char*a,const char*b,const char*c,const char*d,const char*e){ /* full-screen text until START or HOME > Close */
    while(aptMainLoop()){ hidScanInput(); if(hidKeysDown()&KEY_START)break; C3D_FrameBegin(C3D_FRAME_SYNCDRAW); C2D_TextBufClear(tbuf); C2D_TargetClear(top,C2D_Color32(0,0,0,255)); C2D_SceneBegin(top); C2D_TargetClear(bottom,C2D_Color32(0x10,0x14,0x38,255)); C2D_SceneBegin(bottom);
        text(TITLE " " VERSION,10,10,0.6f,GOLD,0); text(a,10,50,0.48f,WHITE,0); text(b,10,74,0.48f,WHITE,0); text(c,10,96,0.52f,C2D_Color32(0x80,0xe0,0xff,255),0); text(d,10,128,0.42f,WHITE,0); text(e,10,148,0.42f,PALE,0); text("START: quit",10,206,0.5f,WHITE,0); C3D_FrameEnd(0); } }
void psx_die(const char*f,...){ static int once; va_list a; char m[200]; va_start(a,f); vsnprintf(m,sizeof m,f,a); va_end(a); lg("STOPPED: %s",m); for(int i=0;i<32;i+=8)lg("r%d %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx",i,cpu.r[i],cpu.r[i+1],cpu.r[i+2],cpu.r[i+3],cpu.r[i+4],cpu.r[i+5],cpu.r[i+6],cpu.r[i+7]); lg("near %08lx",cpu.pc); log_flush();
    if(!once){once=1; ndspChnWaveBufClear(0); message("The game stopped because of a fault in this port.","The details are in log.txt in",DIR_BASE+5,m,"Your save slots are fine: start again and tap Load.");} 
    svcExitProcess(); }

/* ---- sound: one buffer per game frame, 735 samples at 44100 Hz for 60 frames a second;
   the screen runs at 59.83, so the buffers play at 735*59.83 Hz and stay in step with it */
#define BUFS 10
#define SPF 735
static ndspWaveBuf wb[BUFS]; static s16*wmem; static int wnext,snd; static u32 dry,qmin=99;
static void sound_init(void){ Result r=ndspInit(); if(R_FAILED(r)){lg("no sound: ndspInit %08lx (is sdmc:/3ds/dspfirm.cdc there?)",r);return;}
    wmem=linearAlloc(BUFS*SPF*4); if(!wmem){ndspExit();return;} memset(wmem,0,BUFS*SPF*4); ndspSetOutputMode(NDSP_OUTPUT_STEREO); ndspChnReset(0); ndspChnSetInterp(0,NDSP_INTERP_LINEAR); ndspChnSetRate(0,735.0f*59.8261f); ndspChnSetFormat(0,NDSP_FORMAT_STEREO_PCM16);
    float mix[12]={1,1}; ndspChnSetMix(0,mix); memset(wb,0,sizeof wb); for(int i=0;i<BUFS;i++){wb[i].data_pcm16=wmem+i*SPF*2;wb[i].nsamples=SPF;wb[i].status=NDSP_WBUF_DONE;} DSP_FlushDataCache(wmem,BUFS*SPF*4); snd=1; lg("sound on"); }
static int queued(void){int q=0;for(int i=0;i<BUFS;i++)q+=wb[i].status==NDSP_WBUF_QUEUED||wb[i].status==NDSP_WBUF_PLAYING;return q;}
static void sound_frame(void){ static s16 scrap[SPF*2]; if(!snd){spu_mix(scrap,SPF);return;} int q=queued(); if((u32)q<qmin)qmin=q;
    if(q==0){ dry++; for(int i=0;i<4;i++){ndspWaveBuf*w=&wb[wnext];memset(w->data_pcm16,0,SPF*4);DSP_FlushDataCache(w->data_pcm16,SPF*4);ndspChnWaveBufAdd(0,w);wnext=(wnext+1)%BUFS;} q=4; }   /* start, or start again, with a cushion */
    ndspWaveBuf*w=&wb[wnext]; if(q>=8||(w->status!=NDSP_WBUF_DONE&&w->status!=NDSP_WBUF_FREE)){spu_mix(scrap,SPF);return;}
    spu_mix(w->data_pcm16,SPF); DSP_FlushDataCache(w->data_pcm16,SPF*4); ndspChnWaveBufAdd(0,w); wnext=(wnext+1)%BUFS; }

/* ---- files written on a second thread so the game never waits on the SD card */
static LightEvent wgo; static volatile int wbusy,wres,wquit; static Thread wth; static char wpath[80]; static u8 card_copy[0x20000];
static int card_write(void){ FILE*f=fopen(DIR_BASE "/card.tmp","wb"); if(!f)return 1; int ok=fwrite(card_copy,1,sizeof card_copy,f)==sizeof card_copy; ok=fclose(f)==0&&ok; if(!ok)return 1; remove(DIR_BASE "/card.mcr"); return rename(DIR_BASE "/card.tmp",DIR_BASE "/card.mcr")!=0; }
static void writer(void*a){ (void)a; for(;;){ LightEvent_Wait(&wgo); if(wquit)return; if(wbusy==1)wres=state_write(wpath); else if(wbusy==2){if(card_write())lg("memory card file could not be written");} log_flush(); __dsb(); wbusy=0; } }
static void wsettle(void){while(wbusy)svcSleepThread(1000000);}
static void kick(int what){wbusy=what;LightEvent_Signal(&wgo);}
static void card_load(void){ FILE*f=fopen(DIR_BASE "/card.mcr","rb"); if(!f)f=fopen(DIR_BASE "/card.tmp","rb"); int ok=0; if(f){ok=fread(card_img[0],1,0x20000,f)==0x20000&&card_img[0][0]=='M'&&card_img[0][1]=='C';fclose(f);} if(!ok)card_format(0); lg("memory card: %s",ok?"loaded":"new"); card_dirty=0; }

/* ---- the touch screen: Save, Load and three slots */
static int slot,sst[3],saving,wide; static char note[64]; static int note_n;
static void say(const char*s){snprintf(note,sizeof note,"%s",s);note_n=150;}
static void spath(char*o,int s){sprintf(o,DIR_BASE "/state%d.bin",s+1);}
static void check(void){char p[80];for(int i=0;i<3;i++){spath(p,i);sst[i]=state_check(p);}}
static void set_load(void){FILE*f=fopen(DIR_BASE "/settings.txt","r");if(!f)return;int a=0,b=0;if(fscanf(f,"slot %d wide %d",&a,&b)>=1&&a>=0&&a<3){slot=a;wide=b==1;}fclose(f);}
static void set_save(void){FILE*f=fopen(DIR_BASE "/settings.txt","w");if(f){fprintf(f,"slot %d wide %d\n",slot,wide);fclose(f);}}
typedef struct{float x,y,w,h;}Box; static const Box bs={8,48,149,112},bl={163,48,149,112},bn[3]={{8,170,98,60},{111,170,98,60},{214,170,98,60}};
static u32 shade(u32 c,float k){int r=(c>>16&255)*k,g=(c>>8&255)*k,b=(c&255)*k;return C2D_Color32(r>255?255:r,g>255?255:g,b>255?255:b,255);}
static void button(Box b,u32 c,const char*l,float z,int dn){float k=dn?0.7f:1;u32 t=shade(c,1.12f*k),u=shade(c,0.78f*k);C2D_DrawRectangle(b.x,b.y,0,b.w,b.h,t,t,u,u);C2D_DrawRectSolid(b.x,b.y,0,b.w,1,shade(c,1.4f*k));C2D_DrawRectSolid(b.x,b.y+b.h-2,0,b.w,2,shade(c,0.55f*k));text(l,b.x+b.w/2,b.y+b.h/2,z,WHITE,1);}
static int in(Box b,touchPosition t){return t.px>=b.x&&t.px<b.x+b.w&&t.py>=b.y&&t.py<b.y+b.h;}
static void panel(touchPosition t,int tch){ u32 a=C2D_Color32(0x1c,0x24,0x66,255),z=C2D_Color32(0x07,0x08,0x20,255); C2D_DrawRectangle(0,0,0,320,240,a,a,z,z); text(TITLE,8,4,0.62f,GOLD,0); text(note_n?note:"SELECT + R: screen shape    HOME: quit",8,26,0.46f,note_n?WHITE:PALE,0);
    button(bs,0x4aa43a,"Save",0.75f,tch&&in(bs,t)); button(bl,0x2f9cbc,"Load",0.75f,tch&&in(bl,t));
    for(int i=0;i<3;i++){char s[32];snprintf(s,sizeof s,"Slot %d: %s",i+1,sst[i]==STATE_OK?"saved":sst[i]==STATE_NONE?"empty":"old");button(bn[i],i==slot?0xc8921e:0x3c4058,s,0.48f,tch&&in(bn[i],t));} }
static void do_save(void){ if(wbusy){say("Still saving, one moment.");return;} gpu_sync(); if(!state_pack()){say("Could not save.");lg("state pack failed");return;} spath(wpath,slot); saving=slot+1; kick(1); say("Saving..."); }
static void do_load(void){ char p[80]; wsettle(); if(saving){check();saving=0;} gpu_sync(); spath(p,slot); int r=state_load(p); lg("load slot %d: %d",slot+1,r); say(r==STATE_OK?"Loaded.":r==STATE_NONE?"This slot is empty.":r==STATE_OTHER?"Made by another version, can't load.":"This save is damaged."); }
static void tap(touchPosition t){ if(in(bs,t))do_save(); else if(in(bl,t))do_load(); else for(int i=0;i<3;i++)if(in(bn[i],t)&&slot!=i){slot=i;set_save();} }

/* ---- buttons: each 3DS button is the PlayStation button in the same place */
static void pad(void){ u32 k=hidKeysHeld(); u16 b=0; circlePosition c; hidCircleRead(&c);
    if(k&KEY_DUP||c.dy>70)b|=0x10; if(k&KEY_DDOWN||c.dy<-70)b|=0x40; if(k&KEY_DLEFT||c.dx<-50)b|=0x80; if(k&KEY_DRIGHT||c.dx>50)b|=0x20;
    if(k&KEY_B)b|=0x4000; if(k&KEY_A)b|=0x2000; if(k&KEY_Y)b|=0x8000; if(k&KEY_X)b|=0x1000; if(k&KEY_L)b|=0x400; if(k&KEY_R&&!(k&KEY_SELECT))b|=0x800; if(k&KEY_ZL)b|=0x100; if(k&KEY_ZR)b|=0x200; if(k&KEY_START)b|=8; if(k&KEY_SELECT)b|=1;
    if((b&0x50)==0x50)b&=~0x50; if((b&0xa0)==0xa0)b&=~0xa0; pad_btn[0]=~b; }

static int find_disc(void){ int last=-1; DIR*d=opendir(DIR_BASE); if(!d)return -1; struct dirent*e; while((e=readdir(d))){ int n=strlen(e->d_name); if(n<5||e->d_name[0]=='.'||(strcasecmp(e->d_name+n-4,".bin")&&strcasecmp(e->d_name+n-4,".img"))||!strncmp(e->d_name,"state",5))continue;
        char p[400]; snprintf(p,sizeof p,DIR_BASE "/%s",e->d_name); int r=disc_open(p); if(!r)r=game_boot(); lg("%s: %d",e->d_name,r); if(!r){last=0;break;} last=r==-1?-2:r; } closedir(d); return last; }

int main(void){
    osSetSpeedupEnable(true); LightLock_Init(&log_l); gfxInitDefault(); C3D_Init(C3D_DEFAULT_CMDBUF_SIZE); C2D_Init(C2D_DEFAULT_MAX_OBJECTS); C2D_Prepare(); top=C2D_CreateScreenTarget(GFX_TOP,GFX_LEFT); bottom=C2D_CreateScreenTarget(GFX_BOTTOM,GFX_LEFT); tbuf=C2D_TextBufNew(1024);
    mkdir("sdmc:/3ds",0777); mkdir(DIR_BASE,0777); bool n3=false; APT_CheckNew3DS(&n3); lg(TITLE " " VERSION " (" BUILD_ID ") New 3DS: %d, free %lu KB + linear %lu KB",n3,(u32)(envGetHeapSize()/1024),linearSpaceFree()/1024); log_flush();
    gpu_thread_init(); Thread gt=0,ht=0,it=0; C3D_Tex tex[2]; int shown=-1;
    for(int i=0;i<3;i++){present_lin[i]=linearAlloc(512*256*2);if(!present_lin[i]){message("Not enough memory.","","","","");goto out;}memset(present_lin[i],0,512*256*2);GSPGPU_FlushDataCache(present_lin[i],512*256*2);}
    for(int i=0;i<2;i++){if(!C3D_TexInitVRAM(&tex[i],512,256,GPU_RGBA5551)&&!C3D_TexInit(&tex[i],512,256,GPU_RGBA5551)){message("Not enough memory.","","","","");goto out;}C3D_TexSetWrap(&tex[i],GPU_CLAMP_TO_EDGE,GPU_CLAMP_TO_EDGE);}
    /* graphics chip on core 2; its helper on core 1 (as much of it as the system gives), or core 0 */
    s32 pr=0x30; svcGetThreadPriority(&pr,CUR_THREAD_HANDLE); Result lim=APT_SetAppCpuTimeLimit(80);
    if(n3)gt=threadCreate(gpu_thread,0,32768,0x18,2,false); if(!gt)gt=threadCreate(gpu_thread,0,32768,pr+1,0,false);
    if(!gt){message("Could not start the graphics thread.","","","","");goto out;}
    /* a helper is only of use where it runs at the same time as the graphics thread: try the cores and measure */
    static const s8 cores[3]={1,3,2}; for(int i=0;i<3&&!gpu_helper&&n3;i++){ if(cores[i]==1&&R_FAILED(lim))continue; ht=threadCreate(gpu_helper_thread,0,32768,0x18,cores[i],false); if(!ht){lg("helper on core %d: not allowed",cores[i]);continue;}
        int us=gpu_probe(); lg("graphics on core %d, helper asked for core %d is on %d: ran %d of 3000 us at the same time",gpu_core,cores[i],gpu_helper_core,us);
        if(us>=600)gpu_helper=1; else{ gpu_helper_stop(0); threadJoin(ht,U64_MAX); threadFree(ht); ht=0; gpu_helper_stop(1); } }
    it=threadCreate(gpu_idle_thread,0,32768,pr+1,0,false);
    lg("threads: graphics %d, helper %d (core 1 limit %08lx), spare time helper %d, main priority %ld",gt!=0,gpu_helper,lim,it!=0,pr);
    disc_thread(); LightEvent_Init(&wgo,RESET_ONESHOT); wth=threadCreate(writer,0,16384,0x2f,-2,false);
    int r=find_disc(); if(r){ log_flush(); message("Your disc image of the game (USA) is needed.","Put the .bin file on the SD card in","/3ds/DigimonRumbleArena/",r==-1?"No .bin file was found there.":r==-5||r==-6?"This is another version. It must be SLUS-01404 (USA).":"The .bin file there is not a raw image of this disc.","(The .cue file is not needed.)"); goto out; }
    set_load(); card_load(); check(); sound_init(); pad_present[0]=1; log_flush();
    u32 last=C3D_FrameCounter(0),late=0,rep=0,sec=600,seen=0; u64 busy=0,worst=0; u32 slow=0; int cur=0,card_wait=0; GpuDisp D={0,0,320,240,0,1};
    while(aptMainLoop()){
        hidScanInput(); u32 dn=hidKeysDown(); touchPosition t; hidTouchRead(&t); if(dn&KEY_TOUCH)tap(t);
        if((dn&KEY_R)&&(hidKeysHeld()&KEY_SELECT)){wide^=1;say(wide?"Wide picture":"Original shape");set_save();}
        if(note_n)note_n--; if(saving&&!wbusy){say(wres==STATE_OK?"Saved.":"Could not save. Is the SD card full?");lg("save slot %d: %d",saving,wres);saving=0;check();}
        if(card_dirty){card_dirty=0;card_wait=40;} if(card_wait&&--card_wait==0){if(wbusy)card_wait=10;else{memcpy(card_copy,card_img[0],sizeof card_copy);kick(2);}}
        u32 now=C3D_FrameCounter(0),steps=now-last; last=now; if(steps>1&&rep)late+=steps-1; if(steps<1)steps=1; if(steps>6)steps=6; /* a stall of up to 0.1 s is caught up, before the sound runs out */ pad();
        u64 t0=svcGetSystemTick(); while(steps--){frame_no++;game_resume();sound_frame();} u64 sp=svcGetSystemTick()-t0; busy+=sp;if(sp>worst)worst=sp;
        static u32 vbl; gpu_idle_begin(vbl+4481136-5*134056); C3D_FrameBegin(C3D_FRAME_SYNCDRAW); gpu_idle_end(); vbl=(u32)svcGetSystemTick();
        if(present_seq!=seen){ seen=present_seq; __dmb(); int b=present_idx; D=present_disp[b]; if(!D.off){ cur^=1; GSPGPU_FlushDataCache(present_lin[b],512*2*(D.h<256?D.h+1:256)); C3D_SyncDisplayTransfer((u32*)present_lin[b],GX_BUFFER_DIM(512,256),(u32*)tex[cur].data,GX_BUFFER_DIM(512,256),GX_TRANSFER_FLIP_VERT(0)|GX_TRANSFER_OUT_TILED(1)|GX_TRANSFER_RAW_COPY(0)|GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGB5A1)|GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB5A1)|GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO)); shown=cur; } }
        C2D_TextBufClear(tbuf); C2D_TargetClear(top,C2D_Color32(0,0,0,255)); C2D_SceneBegin(top);
        if(shown>=0&&!D.off){ float W=wide?400:320; int exact=!wide&&D.w==320&&D.h==240; GPU_TEXTURE_FILTER_PARAM f=exact?GPU_NEAREST:GPU_LINEAR; C3D_TexSetFilter(&tex[shown],f,f); Tex3DS_SubTexture sub={D.w,D.h,0,1,D.w/512.0f,1-D.h/256.0f}; C2D_DrawImageAt((C2D_Image){&tex[shown],&sub},(400-W)/2,0,0.5f,NULL,W/D.w,240.0f/D.h); }
        C2D_TargetClear(bottom,C2D_Color32(0,0,0,255)); C2D_SceneBegin(bottom); panel(t,(hidKeysHeld()&KEY_TOUCH)!=0); C3D_FrameEnd(0);
        /* every 10 seconds one line, so a slow spot can be found afterwards; written to the card now and then */
        if(sp>16*(u64)CPU_TICKS_PER_MSEC)slow++;
        if(++rep%sec==0){ double f=sec*(double)CPU_TICKS_PER_MSEC; int ov=*(u32*)(ram+0x643c0),stg=*(u32*)(ram+0xd3b00); lg("part %d/%d: game %.1f ms (worst %.1f, %lu slow), graphics %.1f, helper %.1f + %.1f; late %lu, left out %lu, sound dry %lu (least %lu), reads %lu, seeks %lu, waited %.1f ms",ov,stg,busy/f,(double)worst/CPU_TICKS_PER_MSEC,slow,gpu_busy_ticks*256.0/f,gpu_help_ticks*256.0/f,gpu_idle_ticks*256.0/f,late,gpu_skips,dry,qmin,gpu_reads,disc_seeks,gpu_wait_ticks*256.0/CPU_TICKS_PER_MSEC);
            busy=worst=0;slow=late=dry=gpu_reads=disc_seeks=0;qmin=99;gpu_skips=gpu_wait_ticks=gpu_busy_ticks=gpu_help_ticks=gpu_idle_ticks=0; if(rep%1800==0&&!wbusy)kick(3); }
    }
    wsettle(); if(card_dirty||card_wait){memcpy(card_copy,card_img[0],sizeof card_copy);card_write();}
out:
    gpu_sync(); if(wth){wsettle();wquit=1;LightEvent_Signal(&wgo);threadJoin(wth,U64_MAX);} gpu_helper_stop(0); if(ht)threadJoin(ht,U64_MAX); gpu_idle_stop(); if(it)threadJoin(it,U64_MAX); if(gt){gpu_thread_stop();threadJoin(gt,U64_MAX);} disc_close();
    if(snd){ndspChnWaveBufClear(0);ndspExit();} log_flush(); C2D_Fini();C3D_Fini();gfxExit(); return 0;
}
