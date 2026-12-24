/* PS1 sound chip: 24 ADPCM voices, envelopes, reverb, plus the XA music stream from the disc */
#include "hw.h"
static u8 sram[0x80000]; static u16 reg[0x100];
typedef struct{ u32 addr,rep; s32 cnt; s16 hist[2]; s16 buf[31]; int on; int ph; s32 env; int ecnt; u8 flags; int endx; s32 out; int skip; }V;
static struct{ V v[24]; u32 taddr; u32 endx; s32 vl[24],vr[24]; s32 noise; u32 ncnt; u32 rpos; s32 rin[2]; int rtog; s32 rl,rr; u32 capt; int irqf; }S;
#define XAN 32768
static s16 xa[XAN*2]; static u32 xw,xr; static struct{s32 h[2][2];s32 frac;s32 last[2];u32 rate;int playing;}X;
void spu_state(int i,void**p,u32*n){ switch(i){case 0:*p=sram;*n=sizeof sram;break;case 1:*p=reg;*n=sizeof reg;break;case 2:*p=&S;*n=sizeof S;break;case 3:*p=&X;*n=sizeof X;break;case 4:*p=0;*n=0;} }

void xa_reset(void){xw=xr=0;memset(&X,0,sizeof X);}
#include "gauss.h"
void spu_reset(void){ memset(sram,0,sizeof sram);memset(reg,0,sizeof reg);memset(&S,0,sizeof S);S.noise=1; xa_reset(); gauss_init(); }
#define REG(o) reg[((o)&0x1ff)>>1]
static void kon(int i){V*v=&S.v[i];v->on=1;v->ph=0;v->env=0;v->ecnt=0;v->addr=(u32)REG(i*16+6)<<3;v->rep=(u32)REG(i*16+14)<<3;v->cnt=0x1c000;v->hist[0]=v->hist[1]=0;memset(v->buf,0,sizeof v->buf);S.endx&=~(1u<<i);v->cnt=28<<12;v->flags=0;v->skip=0;}
static void spuirq(u32 a){ if((REG(0x1aa)&0x8040)==0x8040&&a==((u32)REG(0x1a4)<<3)&&!S.irqf){S.irqf=1;irq_raise(9);} }
u16 spu_rd(u32 a){ a&=0x1ff; if(a<0x180&&(a&15)==12)return S.v[a>>4].env; switch(a){case 0x1ae:return (REG(0x1aa)&0x3f)|(S.irqf?0x40:0)|((REG(0x1aa)&0x20)?0x80:0)|((S.capt&0x200)<<2);case 0x19c:return S.endx;case 0x19e:return S.endx>>16;} return reg[a>>1]; }
void spu_wr(u32 a,u16 v){ a&=0x1ff; reg[a>>1]=v;
    switch(a){ case 0x188:for(int i=0;i<16;i++)if(v>>i&1)kon(i);break; case 0x18a:for(int i=0;i<8;i++)if(v>>i&1)kon(16+i);break;
    case 0x18c:for(int i=0;i<16;i++)if(v>>i&1&&S.v[i].on){S.v[i].ph=3;S.v[i].ecnt=0;}break; case 0x18e:for(int i=0;i<8;i++)if(v>>i&1&&S.v[16+i].on){S.v[16+i].ph=3;S.v[16+i].ecnt=0;}break;
    case 0x1a6:S.taddr=(u32)v<<3;break; case 0x1a8:*(u16*)(sram+S.taddr)=v;S.taddr=(S.taddr+2)&0x7ffff;break;
    case 0x1aa:if(!(v&0x40))S.irqf=0;break; case 0x1a2:S.rpos=0;break; }
    if(a<0x180&&(a&15)==14)S.v[a>>4].rep=(u32)v<<3; if(a<0x180&&(a&15)==12)S.v[a>>4].env=v;
}
void spu_dma_wr(const u32*p,int n){for(int i=0;i<n;i++){*(u32*)(sram+S.taddr)=p[i];S.taddr=(S.taddr+4)&0x7ffff;}}
void spu_dma_rd(u32*p,int n){for(int i=0;i<n;i++){p[i]=*(u32*)(sram+S.taddr);S.taddr=(S.taddr+4)&0x7ffff;}}
static const s8 f0[16]={0,60,115,98,122},f1[16]={0,0,-52,-55,-60};
static inline s32 c16(s32 v){return v<-32768?-32768:v>32767?32767:v;}
static void block(V*v){
    v->buf[0]=v->buf[28];v->buf[1]=v->buf[29];v->buf[2]=v->buf[30]; const u8*b=sram+(v->addr&0x7fff0); int sh=b[0]&15,fl=b[0]>>4&7; if(sh>12)sh=9; s32 h1=v->hist[0],h2=v->hist[1],a=f0[fl],c=f1[fl];
    for(int i=0;i<28;i++){int n=b[2+(i>>1)]>>((i&1)*4)&15; s32 s=(s32)((s16)(n<<12))>>sh; s=c16(s+((h1*a+h2*c+32)>>6)); h2=h1;h1=s;v->buf[3+i]=s;} v->hist[0]=h1;v->hist[1]=h2;v->flags=b[1]; if(b[1]&4)v->rep=v->addr; spuirq(v->addr); spuirq(v->addr+8);
}
/* envelope: rate 0..127, returns through v->env; counter in samples */
static inline void envstep(V*v,int rate,int dec,int expo){
    if(v->ecnt>0){v->ecnt--;return;}
    int sh=rate>>2,st=rate&3; s32 step=dec?-8+st:7-st; int cy=1; if(sh<11)step*=1<<(11-sh); else cy=1<<(sh-11); if(expo&&!dec&&v->env>0x6000)cy*=4; if(expo&&dec)step=(step*v->env)>>15; if(rate>=0x7f)return;
    v->ecnt=cy-1; v->env+=step; if(v->env<0)v->env=0; if(v->env>0x7fff)v->env=0x7fff; }
static void env(V*v,int i){ u16 lo=REG(i*16+8),hi=REG(i*16+10);
    switch(v->ph){ case 0:envstep(v,lo>>8&127,0,lo>>15);if(v->env>=0x7fff){v->ph=1;v->ecnt=0;}break;
    case 1:envstep(v,(lo>>4&15)<<2,1,1);{s32 sl=((lo&15)+1)*0x800;if(v->env<=sl){v->ph=2;v->ecnt=0;}}break;
    case 2:envstep(v,hi>>6&127,hi>>14&1,hi>>15);break;
    case 3:envstep(v,(hi&31)<<2,1,hi>>5&1);if(v->env==0)v->on=0;break; } }
static inline s32 vol(u16 r){ if(r&0x8000)return 0x3fff; return (s32)(s16)(r<<1)>>1; }
#define RV(o) ((s32)(s16)REG(0x1c0+(o)))
#define RA(o) ((u32)REG(0x1c0+(o))<<3)
static inline s16*rm(u32 a){u32 base=(u32)REG(0x1a2)<<3;u32 sz=0x80000-base;u32 p=S.rpos+a;while(p>=sz)p-=sz;return (s16*)(sram+((base+p)&0x7fffe));}
static void reverb(s32 il,s32 ir){
    s32 vI=RV(4),vC1=RV(6),vC2=RV(8),vC3=RV(10),vC4=RV(12),vW=RV(14),a1=RV(0x10),a2=RV(0x12)/*vAPF*/; s32 Lin=(RV(0x3c)*il)>>15,Rin=(RV(0x3e)*ir)>>15; vC1=RV(6);
    int wr=REG(0x1aa)&0x80; u32 d1=RA(0),d2=RA(2);
    /* reg map: 0 dAPF1,2 dAPF2,4 vIIR,6 vCOMB1,8 vCOMB2,a vCOMB3,c vCOMB4,e vWALL,10 vAPF1,12 vAPF2,14 mLSAME,16 mRSAME,18 mLCOMB1,1a mRCOMB1,1c mLCOMB2,1e mRCOMB2,20 dLSAME,22 dRSAME,24 mLDIFF,26 mRDIFF,28 mLCOMB3,2a mRCOMB3,2c mLCOMB4,2e mRCOMB4,30 dLDIFF,32 dRDIFF,34 mLAPF1,36 mRAPF1,38 mLAPF2,3a mRAPF2 */
#define IIR(m,d,in) {s32 o=*rm(RA(m)-2); s32 n=c16(((( (in)+((*rm(RA(d))*vW)>>15)-o)*(s64)vI)>>15)+o); if(wr)*rm(RA(m))=n;}
    IIR(0x14,0x20,Lin) IIR(0x16,0x22,Rin) IIR(0x24,0x32,Lin) IIR(0x26,0x30,Rin)
    s32 L=(vC1**rm(RA(0x18))>>15)+(vC2**rm(RA(0x1c))>>15)+(vC3**rm(RA(0x28))>>15)+(vC4**rm(RA(0x2c))>>15), Rr=(vC1**rm(RA(0x1a))>>15)+(vC2**rm(RA(0x1e))>>15)+(vC3**rm(RA(0x2a))>>15)+(vC4**rm(RA(0x2e))>>15);
#define APF(x,m,d,g) {s32 q=*rm(RA(m)-(d)); x=c16(x-((g*q)>>15)); if(wr)*rm(RA(m))=x; x=c16(((x*g)>>15)+q);}
    L=c16(L);Rr=c16(Rr); APF(L,0x34,d1,a1) APF(Rr,0x36,d1,a1) APF(L,0x38,d2,a2) APF(Rr,0x3a,d2,a2)
    S.rl=(L*(s32)(s16)REG(0x184))>>15; S.rr=(Rr*(s32)(s16)REG(0x186))>>15; u32 sz=0x80000-((u32)REG(0x1a2)<<3); S.rpos+=2; if(S.rpos>=sz)S.rpos=0; }
void spu_mix(s16*out,int n){
    static s32 L[1024],Rr[1024],RL[1024],RR[1024]; static s32 modv[1024]; if(n>1024)n=1024; int ctl=REG(0x1aa); memset(L,0,n*4);memset(Rr,0,n*4);memset(RL,0,n*4);memset(RR,0,n*4);memset(modv,0,n*4);
    u32 non=REG(0x194)|(u32)REG(0x196)<<16,pmon=REG(0x190)|(u32)REG(0x192)<<16,eon=REG(0x198)|(u32)REG(0x19a)<<16;
    static s16 nz[1024]; if(non&0xffffff){int sh=ctl>>10&15,st=ctl>>8&3;for(int k=0;k<n;k++){S.ncnt+=(4+st)<<4;u32 lim=0x20000u>>0;(void)lim;s32 per=(0x80000>>sh)>>2;if(per<1)per=1;while((s32)S.ncnt>=per){S.ncnt-=per;u32 z=S.noise;S.noise=(s16)(z<<1|(((z>>15)^(z>>12)^(z>>11)^(z>>10)^1)&1));}nz[k]=S.noise;}}
    for(int i=0;i<24;i++){ V*v=&S.v[i]; int pmnext=(i<23&&pmon>>(i+1)&1); if(!v->on){if(pmnext)memset(modv,0,n*4);continue;}
        s32 vl=vol(REG(i*16)),vr=vol(REG(i*16+2)); u32 pitch=REG(i*16+4); if(pitch>0x4000)pitch=0x4000; int pm=i&&(pmon>>i&1),nn=non>>i&1,ev=eon>>i&1;
        for(int k=0;k<n;k++){
            if(v->cnt>=28<<12){ v->cnt-=28<<12; if(v->skip){ if(v->flags&1){S.endx|=1u<<i;v->addr=v->rep;if(!(v->flags&2)){v->on=0;v->env=0;for(;k<n;k++)if(pmnext)modv[k]=0;break;}}else v->addr=(v->addr+16)&0x7ffff; } v->skip=1; block(v); }
            int ix=v->cnt>>12,g=v->cnt>>4&255; const s16*b=v->buf+ix; s32 s=nn?nz[k]:(gauss[255-g]*b[0]+gauss[511-g]*b[1]+gauss[256+g]*b[2]+gauss[g]*b[3])>>15;
            env(v,i); s=(s*v->env)>>15; u32 st=pitch; if(pm){st=(u32)(((s32)pitch*(modv[k]+0x8000))>>15);if(st>0x4000)st=0x4000;} if(pmnext)modv[k]=s; v->cnt+=st;
            s32 a=(s*vl)>>14,c=(s*vr)>>14; L[k]+=a;Rr[k]+=c; if(ev){RL[k]+=a;RR[k]+=c;}
            if(!v->on){for(k++;k<n;k++)if(pmnext)modv[k]=0;break;}
        } }
    s32 cvl=(s16)REG(0x1b0),cvr=(s16)REG(0x1b2); s32 ml=vol(REG(0x180)),mr=vol(REG(0x182)); int en=ctl&0x8000&&ctl&0x4000;
    for(int k=0;k<n;k++){
        if(X.playing){ u32 inc=X.rate?X.rate:56174; if(xw-xr<4){X.playing=0;} else{ u32 p=xr&(XAN-1),q=(xr+1)&(XAN-1); s32 f=X.frac>>1; s32 a=xa[p*2]+(((xa[q*2]-xa[p*2])*f)>>15),b=xa[p*2+1]+(((xa[q*2+1]-xa[p*2+1])*f)>>15); X.frac+=inc; xr+=X.frac>>16;X.frac&=0xffff;
            if(!cd_mute&&(ctl&1)){ s32 l=c16((a*cd_atv[0]+b*cd_atv[3])>>7),r=c16((b*cd_atv[2]+a*cd_atv[1])>>7); l=(l*cvl)>>15;r=(r*cvr)>>15;L[k]+=l;Rr[k]+=r;if(ctl&4){RL[k]+=l;RR[k]+=r;} } } }
        if(S.rtog^=1){ if(REG(0x184)|REG(0x186)|(ctl&0x80))reverb(c16(RL[k]),c16(RR[k]));else S.rl=S.rr=0; }
        s32 l=c16(L[k]+S.rl),r=c16(Rr[k]+S.rr); l=c16((l*ml)>>14);r=c16((r*mr)>>14); if(!en)l=r=0; out[k*2]=l;out[k*2+1]=r; }
    S.capt+=n*2; S.capt&=0x3ff;
}
/* ---- XA ADPCM */
void xa_push(const u8*sec){
    int cod=sec[19],st=cod&1,r18=cod>>2&1,b8=cod>>4&1; const u8*d=sec+24; X.rate=(r18?18900u:37800u)*65536u/44100u; if(b8)return;
    s16 o[2][28*4]; 
    for(int g=0;g<18;g++,d+=128){ int cn[2]={0,0};
        for(int u=0;u<8;u++){ int hd=d[4+u],sh=hd&15,fl=hd>>4&3; if(sh>12)sh=9; int ch=st?u&1:0; s32 h1=X.h[ch][0],h2=X.h[ch][1]; s16*q=o[ch]+cn[ch]; if(!st&&u>=4)q=o[1]+(u-4)*28; else if(st)q=o[ch]+(u>>1)*28; else q=o[0]+u*28;
            for(int i=0;i<28;i++){int n=d[16+i*4+(u>>1)]>>((u&1)*4)&15;s32 s=(s32)((s16)(n<<12))>>sh;s=c16(s+((h1*f0[fl]+h2*f1[fl]+32)>>6));h2=h1;h1=s;q[i]=s;} X.h[ch][0]=h1;X.h[ch][1]=h2; }
        if(xw-xr>XAN-300){xr=xw-XAN/2;} 
        if(st)for(int i=0;i<112;i++){u32 p=xw++&(XAN-1);xa[p*2]=o[0][i];xa[p*2+1]=o[1][i];} else for(int i=0;i<224;i++){u32 p=xw++&(XAN-1);xa[p*2]=xa[p*2+1]=i<112?o[0][i]:o[1][i-112];} }
    if(!X.playing&&xw-xr>2016*2)X.playing=1; }
