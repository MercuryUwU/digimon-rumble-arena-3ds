/* Save states: the whole memory of the console side, including the stacks its threads
   run on. Those hold addresses of this program, so a state only fits the same build. */
#include "state.h"
extern char st_data0[],st_data1[],st_bss0[],st_bss1[];
#ifndef BUILD_ID
#define BUILD_ID "dev"
#endif
typedef struct{ char magic[8],build[40]; u32 addr[4]; u32 data,bss,packed,sum; }Hdr;
#define CAP (7u<<20)
static u32*pack; static Hdr ph;
static void fill(Hdr*h){ memset(h,0,sizeof*h); memcpy(h->magic,"DRAST01",8); snprintf(h->build,sizeof h->build,"%s",BUILD_ID);
    h->addr[0]=(u32)(uintptr_t)st_data0;h->addr[1]=(u32)(uintptr_t)st_bss0;h->addr[2]=(u32)(uintptr_t)&psx_call;h->addr[3]=(u32)(uintptr_t)&game_resume;
    h->data=st_data1-st_data0;h->bss=st_bss1-st_bss0; }
static u32 sum(const u32*p,u32 n){u32 a=1,b=0;while(n--){a+=*p++;b+=a;}return a^(b<<7|b>>25);}
/* runs of words: [how many literals][how many zeros][the literals] */
static u32 enc(const u32*s,u32 n,u32*o,u32 room){ u32 i=0,k=0;
    while(i<n){ u32 a=i; while(i<n&&!(s[i]==0&&i+3<n&&!s[i+1]&&!s[i+2]&&!s[i+3]))i++; u32 lit=i-a,z=i; while(i<n&&!s[i])i++; z=i-z;
        if(k+2+lit>room)return 0; o[k++]=lit;o[k++]=z;memcpy(o+k,s+a,lit*4);k+=lit; } return k; }
static int dec(u32*d,u32 n,const u32*s,u32*pos,u32 lim,int apply){ u32 i=0,k=*pos;
    while(i<n){ if(k+2>lim)return 0; u32 l=s[k++],z=s[k++]; if(l>n-i||z>n-i-l||l>lim-k||l+z==0)return 0; if(apply){memcpy(d+i,s+k,l*4);memset(d+i+l,0,z*4);} i+=l+z;k+=l; } *pos=k; return 1; }
int state_pack(void){ if(!pack&&!(pack=malloc(CAP)))return 0; fill(&ph); u32 a=enc((u32*)st_data0,ph.data/4,pack,CAP/4); if(!a)return 0; u32 b=enc((u32*)st_bss0,ph.bss/4,pack+a,CAP/4-a); if(!b)return 0; ph.packed=a+b; return 1; }
int state_write(const char*path){ char t[200]; ph.sum=sum(pack,ph.packed); snprintf(t,sizeof t,"%s.tmp",path); FILE*f=fopen(t,"wb"); if(!f)return STATE_BAD; setvbuf(f,0,_IONBF,0);
    int ok=fwrite(&ph,sizeof ph,1,f)==1; const char*p=(char*)pack; u32 n=ph.packed*4; while(ok&&n){u32 k=n<0x40000?n:0x40000;ok=fwrite(p,1,k,f)==k;p+=k;n-=k;} ok=fclose(f)==0&&ok;
    if(!ok){remove(t);return STATE_BAD;} remove(path); return rename(t,path)==0?STATE_OK:STATE_BAD; }
static int rdhdr(FILE*f,Hdr*h){ Hdr w; fill(&w); if(fread(h,sizeof*h,1,f)!=1)return STATE_BAD; w.packed=h->packed;w.sum=h->sum; return memcmp(&w,h,sizeof w)?STATE_OTHER:STATE_OK; }
int state_check(const char*path){ Hdr h; FILE*f=fopen(path,"rb"); if(!f)return STATE_NONE; int r=rdhdr(f,&h); fclose(f); return r; }
int state_load(const char*path){ Hdr h; FILE*f=fopen(path,"rb"); if(!f)return STATE_NONE; setvbuf(f,0,_IONBF,0); int r=rdhdr(f,&h);
    if(r==STATE_OK){ if(!pack)pack=malloc(CAP); if(!pack||h.packed>CAP/4||fread(pack,4,h.packed,f)!=h.packed||sum(pack,h.packed)!=h.sum)r=STATE_BAD; } fclose(f); if(r!=STATE_OK)return r;
    u32 k=0; if(!dec((u32*)st_data0,h.data/4,pack,&k,h.packed,0)||!dec((u32*)st_bss0,h.bss/4,pack,&k,h.packed,0))return STATE_BAD;   /* look first, touch after */
    k=0; dec((u32*)st_data0,h.data/4,pack,&k,h.packed,1); dec((u32*)st_bss0,h.bss/4,pack,&k,h.packed,1); return STATE_OK; }
