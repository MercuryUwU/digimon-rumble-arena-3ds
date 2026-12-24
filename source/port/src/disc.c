/* disc image access: a plain 2352-byte-per-sector .bin. Two blocks are kept; on the
   3DS a second thread fetches the next block early so that music never waits on the SD card. */
#include "hw.h"
#define RA 32
int disc_sectors; static int fd=-1;
typedef struct{ int lba,n; u8 d[RA*2352] __attribute__((aligned(32))); }Blk;
static Blk blk[2]; static int cur;
#include <fcntl.h>
#include <unistd.h>
static void fetch(Blk*b,int lba){ b->n=0; b->lba=lba; if(lba>=disc_sectors||lseek(fd,(off_t)lba*2352,SEEK_SET)<0)return; int g=0; while(g<(int)sizeof b->d){int r=read(fd,b->d+g,sizeof b->d-g);if(r<=0)break;g+=r;} b->n=g/2352; }
static int has(Blk*b,int l){return b->n&&l>=b->lba&&l<b->lba+b->n;}
#ifdef __3DS__
#include <3ds.h>
u32 disc_seeks; static void ahead(int); static LightEvent go,done; static volatile int busy,quit; static Thread th; static int want;
static void worker(void*a){(void)a;for(;;){LightEvent_Wait(&go);if(quit)return;fetch(&blk[!cur],want);busy=0;LightEvent_Signal(&done);}}
static void settle(void){while(busy)LightEvent_Wait(&done);}
/* has this sector arrived? If not it is asked for, and the drive simply seems to take a little longer. */
int disc_ready(int l){ if(!th||l<0||l>=disc_sectors||has(&blk[cur],l))return 1; if(busy)return 0; if(has(&blk[!cur],l)||(blk[!cur].lba==l&&!blk[!cur].n))return 1; /* there, or could not be read: disc_read decides */ disc_seeks++; ahead(l); return 0; }
static void ahead(int l){ if(!th||busy||has(&blk[!cur],l)||l>=disc_sectors)return; want=l;busy=1;LightEvent_Clear(&done);LightEvent_Signal(&go); }
void disc_thread(void){ LightEvent_Init(&go,RESET_ONESHOT);LightEvent_Init(&done,RESET_ONESHOT); th=threadCreate(worker,0,16384,0x2e,-2,false); }
void disc_close(void){ if(th){settle();quit=1;LightEvent_Signal(&go);threadJoin(th,U64_MAX);threadFree(th);th=0;} if(fd>=0)close(fd); fd=-1; }
#else
int disc_ready(int l){(void)l;return 1;} static void settle(void){} static void ahead(int l){(void)l;}
#endif
int disc_open(const char*p){ if(fd>=0)close(fd); blk[0].n=blk[1].n=0; fd=open(p,O_RDONLY); if(fd<0)return -1; disc_sectors=lseek(fd,0,SEEK_END)/2352; return disc_sectors>1000?0:-2; }
int disc_read(int l,u8*o){ if(l<0||l>=disc_sectors)return -1;
    if(!has(&blk[cur],l)){ settle(); if(has(&blk[!cur],l))cur=!cur; else{fetch(&blk[cur],l); if(!has(&blk[cur],l))return -1;} }
    Blk*b=&blk[cur]; memcpy(o,b->d+(l-b->lba)*2352,2352); if(l-b->lba>=RA/4)ahead(b->lba+b->n); return 0; }
