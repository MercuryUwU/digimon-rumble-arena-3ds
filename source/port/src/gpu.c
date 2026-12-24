/* PS1 graphics chip: command parser + span rasteriser working on the 1024x512 16-bit VRAM.
   On the 3DS the parser and rasteriser run on their own core, fed by a ring buffer. */
#include "hw.h"
#ifdef __3DS__
#include <3ds.h>
#endif
u16 vram[1024*512] __attribute__((aligned(32)));
/* settings a drawing job needs, copied into each job */
typedef struct{ s16 tpx,tpy,twmx,twmy,twox,twoy,x0,y0,x1,y1; u8 dither,setm,chkm; }Env;
typedef struct{ s16 x,y,u,v,r,g,b; }Vtx;
typedef struct{ u8 kind,T,C,S; u8 half; u32 clut; Env e; union{ Vtx v[3]; struct{s16 x,y,w,h,u,v;u32 col;}r; }; }Job;
enum{J_TRI,J_RECT,J_LINE,J_FILL};
static struct{
    u32 buf[16]; int n,need; u32 cmd; int mode; /* 0 cmd,1 vram write,2 polyline */
    int wx,wy,ww,wh,wi; 
    Env e; int semi,tdepth,ox,oy; u32 texpage;
    u32 plc; s16 plx,ply; int plhas,plcolnext;
}G;
/* host side (game thread) */
static struct{ int dx,dy; u32 mode; int hx1,hx2,vy1,vy2; int blank; int rx,ry,rw,rh,ri; u32 rdlast; int dma; int field; u32 info; u32 t_vbl_lo; u64 tv; int rdact; int parse_left; }D;
void gpu_state(void**p,u32*n){*p=&G;*n=sizeof G;} void gpu_state2(void**p,u32*n){*p=&D;*n=sizeof D;}
static const s8 dith[4][4]={{-4,0,-3,1},{2,-2,3,-1},{-3,1,-4,0},{3,-1,2,-2}};
#define INL static inline __attribute__((always_inline))
INL u32 blend(u32 b,u32 f,int m){
    if(m==0)return ((b&0x7bde)>>1)+((f&0x7bde)>>1)+(b&f&0x0421);
    if(m==1||m==3){ if(m==3)f=(f>>2)&0x1ce7; b&=0x7fff;f&=0x7fff; u32 s=b+f,c=(s-((b^f)&0x8421))&0x8420; return ((s-c)|(c-(c>>5)))&0x7fff; }
    /* b-f saturating */ { b&=0x7fff;f&=0x7fff; u32 d=b-f+0x8420, bo=(d-((b^f)&0x8420))&0x8420; bo=(d-((b^f^0)&0x8420)); (void)bo; s32 r=(s32)(b&31)-(s32)(f&31),g=(s32)(b&0x3e0)-(s32)(f&0x3e0),l=(s32)(b&0x7c00)-(s32)(f&0x7c00); r=r<0?0:r;g=g<0?0:g;l=l<0?0:l; return r|g|l; }
}
typedef struct{ u16*d; int n; int x,y; s32 u,v,du,dv; s32 r,g,b,dr,dg,db; const u16*tp;const u16*clut; u32 ua,uo,va,vo; u16 setm,chkm; }Span;
/* (t*c + q) >> 7 held to 0..31: t is a 5-bit texel channel, c a 16.16 colour, q the dither step times 16 */
#ifdef __arm__
INL u32 mod5(u32 t,s32 c,s32 q){u32 o;__asm__("smlabt %0,%1,%2,%3\n usat %0,#5,%0,asr #7":"=&r"(o):"r"(t),"r"(c),"r"(q));return o;}
INL u32 col5(s32 c){u32 o;__asm__("usat %0,#5,%1,asr #19":"=r"(o):"r"(c));return o;}
#else
INL u32 mod5(u32 t,s32 c,s32 q){s32 v=((s32)t*(c>>16)+q)>>7;return v<0?0:v>31?31:v;}
INL u32 col5(s32 c){s32 v=c>>19;return v<0?0:v>31?31:v;}
#endif
/* T:0 none 1:4bit 2:8bit 3:15bit; C:0 raw 1 flat 2 gouraud; S:0 opaque else semi mode+1; Q dither; K mask handling */
INL void span(Span*s,const int T,const int C,const int S,const int Q,const int K){
    u16*d=s->d,*e=d+s->n; s32 u=s->u,v=s->v,r=s->r,g=s->g,b=s->b; const s8*dt=dith[s->y&3]; u32 x=s->x;
    const s32 du=s->du,dv=s->dv,dr=s->dr,dg=s->dg,db=s->db; const u16*const tp=s->tp,*const clut=s->clut; const u32 ua=s->ua,uo=s->uo,va=s->va,vo=s->vo; u32 fc=0; if(C==1&&T==0)fc=(r>>19)|(g>>19)<<5|(b>>19)<<10;
    const u16 setm=K&&s->setm?0x8000:0;
    for(;d<e;d++,x++){
        u32 o; u32 st=1;
        if(T){ u32 uu=((u32)(u>>16)&ua)|uo,vv=((u32)(v>>16)&va)|vo; u32 t; const u16*row=tp+vv*1024;
            if(T==1){t=row[uu>>2]>>((uu&3)*4)&15;t=clut[t];}else if(T==2){t=((const u8*)row)[uu];t=clut[t];}else t=row[uu];
            u+=du;v+=dv;
            if(!t){if(C==2){r+=dr;g+=dg;b+=db;}continue;}
            st=t&0x8000;
            if(C==0)o=t; else{ s32 q=Q?dt[x&3]*16:0; o=mod5(t&31,r,q)|mod5(t>>5&31,g,q)<<5|mod5(t>>10&31,b,q)<<10|st; }
        }else if(C==2){ s32 q=Q?dt[x&3]*65536:0; o=col5(r+q)|col5(g+q)<<5|col5(b+q)<<10; }
        else o=fc;
        if(C==2){r+=dr;g+=dg;b+=db;}
        if(K&&s->chkm&&(*d&0x8000))continue;
        if(S&&st)o=blend(*d,o,S-1)|(T?0x8000:0);
        *d=o|(K?setm:0);
    }
}
typedef void(*SpanFn)(Span*);
#define F1(T,C,S,Q) static void sp_##T##C##S##Q(Span*s){span(s,T,C,S,Q,0);} static void sk_##T##C##S##Q(Span*s){span(s,T,C,S,Q,1);}
#define F2(T,C,S) F1(T,C,S,0) F1(T,C,S,1)
#define F3(T,C) F2(T,C,0) F2(T,C,1) F2(T,C,2) F2(T,C,3) F2(T,C,4)
#define F4(T) F3(T,0) F3(T,1) F3(T,2)
F4(0) F4(1) F4(2) F4(3)
#define E2(P,T,C,S) {P##T##C##S##0,P##T##C##S##1}
#define E3(P,T,C) {E2(P,T,C,0),E2(P,T,C,1),E2(P,T,C,2),E2(P,T,C,3),E2(P,T,C,4)}
#define E4(P,T) {E3(P,T,0),E3(P,T,1),E3(P,T,2)}
static const SpanFn sft[2][4][3][5][2]={{E4(sp_,0),E4(sp_,1),E4(sp_,2),E4(sp_,3)},{E4(sk_,0),E4(sk_,1),E4(sk_,2),E4(sk_,3)}};
/* The same, faster, for the usual case (4/8-bit texture, no texture window, no mask bits). u,v and r,b are
   stepped two to a register (8.8 and 8.7 fixed point), restarted from the exact values every 64 pixels. */
#ifdef __arm__
INL s32 mlab(s32 a,s32 b,s32 q){s32 o;__asm__("smlabb %0,%1,%2,%3":"=r"(o):"r"(a),"r"(b),"r"(q));return o;}
INL s32 mlat(s32 a,s32 b,s32 q){s32 o;__asm__("smlabt %0,%1,%2,%3":"=r"(o):"r"(a),"r"(b),"r"(q));return o;}
#define SAT5(v,sh) ({u32 o_;__asm__("usat %0,#5,%1,asr %2":"=r"(o_):"r"(v),"I"(sh));o_;})
#define ROR8(x) __asm__("mov %0,%0,ror #8":"+r"(x))
#else
INL s32 mlab(s32 a,s32 b,s32 q){return (s16)a*(s16)b+q;}
INL s32 mlat(s32 a,s32 b,s32 q){return (s16)a*(b>>16)+q;}
#define SAT5(v,sh) ({s32 v_=(s32)(v)>>(sh);(u32)(v_<0?0:v_>31?31:v_);})
#define ROR8(x) x=x>>8|x<<24
#endif
INL void quick(Span*s,const int T,const int C,const int S,const int Q){
    u16*d=s->d; int left=s->n; s32 u=s->u,v=s->v,r=s->r,g=s->g,b=s->b; const u8*const tp=(const u8*)s->tp; const u16*const clut=s->clut;
    const u32 duv=((u32)((s->dv+128)>>8)<<16)+(u32)((s->du+128)>>8); u32 drb=0; s32 dg=0; if(C==2){drb=((u32)((s->db+256)>>9)<<16)+(u32)((s->dr+256)>>9);dg=(s->dg+256)>>9;}
    u32 dt=0; if(Q){const s8*q=dith[s->y&3];int x=s->x;dt=(u8)q[x&3]|(u8)q[x+1&3]<<8|(u8)q[x+2&3]<<16|(u32)(u8)q[x+3&3]<<24;}
    while(left>0){ int n=left<64?left:64; u16*const e=d+n; u32 uv=(u32)(v>>8)<<16|(u32)(u>>8&0xffff),rb=(u32)(b>>9)<<16|(u32)(r>>9&0xffff); s32 gg=g>>9;
        do{ u32 k=uv>>8&255,t; const u8*row=tp+((uv>>24)<<11); if(T==1){t=row[k>>1];if(k&1)t>>=4;t&=15;}else t=row[k]; t=clut[t]; uv+=duv;
            if(t){ u32 o; if(C==0)o=t; else{ s32 q=0; if(Q)q=(s32)(s8)dt<<11; s32 a=mlab(t&31,rb,q),m=mlab(t&0x3e0,gg,q<<5),l=mlat(t&0x7c00,rb,Q?q<<10:0); o=SAT5(a,14)|SAT5(m,19)<<5|SAT5(l,24)<<10|(t&0x8000); }
                if(S&&(t&0x8000))o=blend(*d,o,S-1)|0x8000;
                *d=o; }
            if(Q)ROR8(dt); if(C==2){rb+=drb;gg+=dg;}
        }while(++d<e);
        left-=n; u+=s->du*n;v+=s->dv*n; if(C==2){r+=s->dr*n;g+=s->dg*n;b+=s->db*n;} }
}
#define G1(T,C,S,Q) static void sq_##T##C##S##Q(Span*s){quick(s,T,C,S,Q);}
#define G2(T,C,S) G1(T,C,S,0) G1(T,C,S,1)
#define G3(T,C) G2(T,C,0) G2(T,C,1) G2(T,C,2) G2(T,C,3) G2(T,C,4)
#define G4(T) G3(T,0) G3(T,1) G3(T,2)
G4(1) G4(2)
static const SpanFn sqt[2][3][5][2]={E4(sq_,1),E4(sq_,2)};
/* a colour that would leave 0..255 on the way does not fit the packed form */
INL int fits(const Span*s){ int n=s->n; s32 r=s->r+s->dr*n,g=s->g+s->dg*n,b=s->b+s->db*n; return !((r|g|b|s->r|s->g|s->b)&~0xffffff); }
#ifdef GPROF
u32 gp_px[4][3][5][2],gp_n,gp_ov; u16 gp_cnt[512*1024];
static void gp_add(const Span*s,const Job*j,int Q){ gp_px[j->T][j->C][j->S][Q]+=s->n; gp_n++; }
#else
#define gp_add(s,j,Q)
#endif
static SpanFn pick(Span*s,const Job*j,int Q){ s->setm=j->e.setm;s->chkm=j->e.chkm; return sft[(j->e.setm|j->e.chkm)&1][j->T][j->C][j->S][Q]; }
static SpanFn qpick(const Span*s,const Job*j,int Q){ return (j->T==1||j->T==2)&&s->ua==255&&s->va==255&&!(s->uo|s->vo)&&!((j->e.setm|j->e.chkm)&1)?sqt[j->T-1][j->C][j->S][Q]:0; }
static void texset(Span*s,const Job*j){ const Env*e=&j->e; if(!j->T){s->tp=s->clut=0;s->ua=s->uo=s->va=s->vo=0;return;} s->tp=vram+e->tpy*1024+e->tpx; s->clut=vram+(j->clut>>6&511)*1024+(j->clut&63)*16; s->ua=~(e->twmx*8)&255;s->uo=(e->twox&e->twmx)*8;s->va=~(e->twmy*8)&255;s->vo=(e->twoy&e->twmy)*8; }
static inline s32 fix(float f){return (s32)f;}
/* Every job is drawn in four lanes: lane n has every fourth line, starting at n. A lane is only ever
   worked on by one core at a time and in order, so the result is the same as drawing job by job.
   In the 480-line screens (title, menus) the 3DS shows every second line, so only those are drawn (half). */
#define LANES 4
#define STEP(j) ((j)->half?LANES*2:LANES)
#define SKIP(j,y) ((((j)->half?par*2:par)-(y))&(STEP(j)-1))
static void tri(const Job*j,int par){
    const Env*const E=&j->e; const int T=j->T,C=j->C; const Vtx*a=&j->v[0],*b=&j->v[1],*c=&j->v[2],*t;
    if(b->y<a->y){t=a;a=b;b=t;} if(c->y<a->y){t=a;a=c;c=t;} if(c->y<b->y){t=b;b=c;c=t;}
    int d=(b->x-a->x)*(c->y-a->y)-(c->x-a->x)*(b->y-a->y); if(!d)return;
    const int st=STEP(j); {int y=a->y<E->y0?E->y0:a->y,e=c->y>E->y1?E->y1+1:c->y;if(y+SKIP(j,y)>=e)return;} /* nothing in this lane */
    Span s; float id=65536.0f/(float)d; s32 y10=b->y-a->y,y20=c->y-a->y,x10=b->x-a->x,x20=c->x-a->x;
    s32 duy=0,dvy=0,dry=0,dgy=0,dby=0; s.du=s.dv=s.dr=s.dg=s.db=0;
#define GR(f,dx,dy) {int p=b->f-a->f,q=c->f-a->f; dx=fix((float)(p*y20-q*y10)*id); dy=fix((float)(q*x10-p*x20)*id);}
    if(T){GR(u,s.du,duy)GR(v,s.dv,dvy)} if(C==2){GR(r,s.dr,dry)GR(g,s.dg,dgy)GR(b,s.db,dby)}
    texset(&s,j); const int Q=E->dither&&(C==2||(T&&C)); SpanFn f=pick(&s,j,Q),fq=qpick(&s,j,Q);
    s32 sl=((c->x-a->x)*65536)/(c->y-a->y), xl=a->x*65536; int left=d>0; /* long edge is left when b is to the right */
    if(C!=2){s.r=a->r<<16;s.g=a->g<<16;s.b=a->b<<16;}
    for(int part=0;part<2;part++){
        const Vtx*p=part?b:a,*q=part?c:b; int h=q->y-p->y; if(!h)continue; s32 ss=((q->x-p->x)*65536)/h; s32 xs=p->x*65536; int y=p->y,ye=q->y;
        if(ye>E->y1+1)ye=E->y1+1; if(y<E->y0){xs+=ss*(E->y0-y);y=E->y0;} {int k=SKIP(j,y);y+=k;xs+=ss*k;}
        for(;y<ye;y+=st,xs+=st*ss){ s32 xx=xl+sl*(y-a->y); s32 l=left?xx:xs,r=left?xs:xx; int x0=(l+0xffff)>>16,x1=(r+0xffff)>>16; if(x0<E->x0)x0=E->x0; if(x1>E->x1+1)x1=E->x1+1; if(x0>=x1)continue;
            int ex=x0-a->x,ey=y-a->y; s.d=vram+y*1024+x0;s.n=x1-x0;s.x=x0;s.y=y>>j->half;
            if(T){s.u=(a->u<<16)+0x8000+ex*s.du+ey*duy;s.v=(a->v<<16)+0x8000+ex*s.dv+ey*dvy;}
            if(C==2){s.r=(a->r<<16)+0x8000+ex*s.dr+ey*dry;s.g=(a->g<<16)+0x8000+ex*s.dg+ey*dgy;s.b=(a->b<<16)+0x8000+ex*s.db+ey*dby;}
            gp_add(&s,j,Q);if(fq&&(C!=2||fits(&s)))fq(&s);else f(&s); }
    }
}
static void rectj(const Job*j,int par){
    const Env*const E=&j->e; int x=j->r.x,y=j->r.y,w=j->r.w,h=j->r.h,u=j->r.u,v=j->r.v; u32 col=j->r.col; Span s; s.du=65536;s.dv=0;s.dr=s.dg=s.db=0; texset(&s,j); s.r=(col&255)<<16;s.g=(col>>8&255)<<16;s.b=(col>>16&255)<<16;
    if(x<E->x0){u+=E->x0-x;w-=E->x0-x;x=E->x0;} if(y<E->y0){v+=E->y0-y;h-=E->y0-y;y=E->y0;} if(x+w>E->x1+1)w=E->x1+1-x; if(y+h>E->y1+1)h=E->y1+1-y; if(w<=0||h<=0)return;
    SpanFn f=qpick(&s,j,0); if(!f)f=pick(&s,j,0); for(int k=SKIP(j,y);k<h;k+=STEP(j)){s.d=vram+(y+k)*1024+x;s.n=w;s.x=x;s.y=y+k;s.u=u<<16;s.v=(v+k)<<16;gp_add(&s,j,0);f(&s);}
}
static void linej(const Job*j,int par){
    const Env*const E=&j->e; const Vtx*a=&j->v[0],*c=&j->v[1]; int S=j->S,dx=c->x-a->x,dy=c->y-a->y,ax=abs(dx),ay=abs(dy),n=ax>ay?ax:ay; if(ax>1023||ay>511)return; s32 x=(a->x<<16)+0x8000,y=(a->y<<16)+0x8000,sx=n?dx*65536/n:0,sy=n?dy*65536/n:0;
    s32 r=a->r<<16,g=a->g<<16,b=a->b<<16,dr=n?(c->r-a->r)*65536/n:0,dg=n?(c->g-a->g)*65536/n:0,db=n?(c->b-a->b)*65536/n:0;
    for(int i=0;i<=n;i++,x+=sx,y+=sy,r+=dr,g+=dg,b+=db){int px=x>>16,py=y>>16;if((py&(STEP(j)-1))!=(j->half?par*2:par)||px<E->x0||px>E->x1||py<E->y0||py>E->y1)continue;u16*d=&vram[py*1024+px];if(E->chkm&&(*d&0x8000))continue;s32 q=E->dither?dith[py&3][px&3]*65536:0;u32 o=col5(r+q)|col5(g+q)<<5|col5(b+q)<<10;if(S)o=blend(*d,o,S-1);*d=o|(E->setm?0x8000:0);}
}
static void fillj(const Job*j,int par){ u32 c=j->r.col; u16 v=(c>>3&31)|(c>>11&31)<<5|(c>>19&31)<<10; int x=j->r.x,w=j->r.w; u32 vv=v|(u32)v<<16;
    for(int k=SKIP(j,j->r.y);k<j->r.h;k+=STEP(j)){u16*d=vram+((j->r.y+k)&511)*1024; if(x+w<=1024){u32 __attribute__((may_alias))*q=(u32 __attribute__((may_alias))*)(d+x);for(int i=w/2;i>0;i-=8,q+=8)q[0]=q[1]=q[2]=q[3]=q[4]=q[5]=q[6]=q[7]=vv;} else for(int i=0;i<w;i++)d[(x+i)&1023]=v;} }
static void draw(const Job*j,int par){ switch(j->kind){case J_TRI:tri(j,par);break;case J_RECT:rectj(j,par);break;case J_LINE:linej(j,par);break;case J_FILL:fillj(j,par);break;} }
/* ---- the other workers. On the 3DS the graphics thread (core 2) draws together with up to two more:
   a helper on another core, if one is found that really runs at the same time (see probe), and a helper that
   uses what the game's own core has left while it waits for the next screen refresh. Whoever is free takes a lane. */
#ifdef GPU_THREAD
#define DMB() __asm__ volatile("mcr p15,0,%0,c7,c10,5"::"r"(0):"memory")
#define JN 1024u
static Job jq[JN] NOSTATE; static volatile u32 jw NOSTATE; static struct{volatile u32 r,lock;u32 pad[6];}ln[LANES] NOSTATE;
static LightEvent jev NOSTATE,iev NOSTATE; static volatile int hquit NOSTATE,iquit NOSTATE; volatile int gpu_helper NOSTATE; volatile u32 gpu_help_ticks NOSTATE,gpu_idle_ticks NOSTATE;
static volatile u32 free_until NOSTATE; static volatile int free_on NOSTATE;   /* spare time of the game's core, see below */
#define SPARE() (free_on&&(s32)(free_until-(u32)svcGetSystemTick())>0)
/* draws up to max waiting jobs of lane n, if nobody else is at it; max 0: as long as there is spare time */
static int lane(int n,int max){ if(ln[n].r==jw||ln[n].lock||!__sync_bool_compare_and_swap(&ln[n].lock,0,1))return 0; DMB(); u32 r=ln[n].r,w=jw; DMB(); int did=r!=w; for(int k=0;r!=w&&(max?k<max:SPARE());k++){draw(&jq[r&(JN-1)],n);DMB();ln[n].r=++r;} DMB(); ln[n].lock=0; return did; }
static int lanes_done(void){ u32 w=jw; for(int n=0;n<LANES;n++)if(ln[n].r!=w)return 0; return 1; }
static u32 jfull(void){ u32 w=jw,m=0; for(int n=0;n<LANES;n++){u32 k=w-ln[n].r;if(k>m)m=k;} return m; }
/* Does the helper run at the same time as this thread? It counts while this thread is busy for 3 ms. On the 3DS
   of the first test a helper asked for on core 1 only ran while this thread slept, which is no help at all. */
static volatile int probing NOSTATE; static volatile u32 pcount NOSTATE; volatile int gpu_core NOSTATE,gpu_helper_core NOSTATE,gpu_probe_us NOSTATE;
static volatile u32 prate NOSTATE;   /* what the helper counts in 1 ms when it has a core */
static void probe(void){ gpu_core=svcGetProcessorID(); for(int i=0;i<50&&probing!=2;i++)svcSleepThread(1000000); if(probing!=2){gpu_probe_us=-1;probing=0;return;}
    u64 e=svcGetSystemTick()+3*268112; u32 c=pcount; while(svcGetSystemTick()<e); c=pcount-c; gpu_probe_us=prate?(int)((u64)c*1000/prate):0; probing=0; }
/* main thread: how much of 3000 us the helper just started was seen running; -1: it never came up */
int gpu_probe(void){ probing=1; for(int i=0;i<300&&probing;i++)svcSleepThread(1000000); if(probing){probing=0;return -2;} return gpu_probe_us; }
void gpu_helper_thread(void*a){ (void)a; gpu_helper_core=svcGetProcessorID(); if(probing==1){ u64 e=svcGetSystemTick()+268112; u32 c=pcount; while(probing&&svcGetSystemTick()<e)pcount++; prate=pcount-c; probing=2; e+=100*268112ull; while(probing&&svcGetSystemTick()<e)pcount++; }
    for(;;){ if(hquit)return; if(!gpu_helper||lanes_done()){LightEvent_WaitTimeout(&jev,2000000);continue;} u64 t0=svcGetSystemTick(); u32 idle=0; while(!hquit&&idle<2000){ if(lane(3,64)||lane(2,64)||lane(1,64)||lane(0,64))idle=0; else{idle++;__asm__ volatile("yield");} } gpu_help_ticks+=(u32)(svcGetSystemTick()-t0)>>8; } }
/* the game's core: this thread has a lower priority than the game and only takes small pieces, and none shortly
   before the game goes on, so that no lane is left half done for long */
void gpu_idle_begin(u32 until){ free_until=until; free_on=1; LightEvent_Signal(&iev); }
void gpu_idle_end(void){ free_on=0; }
void gpu_idle_thread(void*a){ (void)a; for(;;){ LightEvent_WaitTimeout(&iev,20000000); if(iquit)return;
    while(SPARE()){ u64 t0=svcGetSystemTick(); if(lane(2,0)||lane(1,0)||lane(3,0)||lane(0,0))gpu_idle_ticks+=(u32)(svcGetSystemTick()-t0)>>8; else svcSleepThread(50000); } } }
static void jsync(void){ if(!lanes_done()){ if(gpu_helper)LightEvent_Signal(&jev); u32 g=0; while(!lanes_done()){ if(lane(0,16)||lane(1,16)||lane(2,16)||lane(3,16))g=0; else if(++g>20000)svcSleepThread(10000); else __asm__ volatile("yield"); } } DMB(); }
static Job*jnew(void){ while(jfull()>=JN)if(!lane(0,64)&&!lane(1,64)&&!lane(2,64)&&!lane(3,64))__asm__ volatile("yield"); return &jq[jw&(JN-1)]; }
static void jrun(Job*j){ DMB(); jw++; u32 w=jw; if(gpu_helper&&(w&15)==1)LightEvent_Signal(&jev); if(w-ln[0].r>=16)lane(0,64); }
#else
static Job j1; static void jsync(void){} static Job*jnew(void){return &j1;} static void jrun(Job*j){for(int n=0;n<LANES;n++)draw(j,n);}
#endif
/* a job that reads a picture that is still being drawn has to wait for it */
static struct{int x0,y0,x1,y1;}dirty NOSTATE; static int area NOSTATE; /* drawn on the screen since the last picture */
static void touch(const Env*e,int x0,int y0,int x1,int y1){ if(x0<e->x0)x0=e->x0;if(y0<e->y0)y0=e->y0;if(x1>e->x1)x1=e->x1;if(y1>e->y1)y1=e->y1; if(x0>x1||y0>y1)return; if(e->x1-e->x0>=255)area+=(x1-x0+1)*(y1-y0+1); if(x0<dirty.x0)dirty.x0=x0;if(y0<dirty.y0)dirty.y0=y0;if(x1>dirty.x1)dirty.x1=x1;if(y1>dirty.y1)dirty.y1=y1; }
static void clean(void){dirty.x0=dirty.y0=9999;dirty.x1=dirty.y1=-1;}
/* When drawing falls behind (3DS only), whole pictures, up to three in a row, are left undrawn and not
   shown, so the game and its sound keep their speed. A picture is everything between two buffer flips, or
   between two screen refreshes in the 480-line screens, which have one buffer and redraw all of it. */
static int skipping NOSTATE,hide NOSTATE,full NOSTATE; static u8 undrawn[2] NOSTATE; volatile u32 gpu_skips NOSTATE; int gpu_bars,gpu_jobs;
#define UNDRAWN(e) (skipping&&(e).x0<640&&(e).y0<480&&(e).x1-(e).x0>=255)
static int tall NOSTATE; /* the last picture had 480 lines */
#define HALF(e) (tall&&(e).y1-(e).y0>=300&&(e).x1-(e).x0>=255&&(e).x0<640)
static void barrier(void){gpu_bars++;jsync();clean();}
static void jgo(Job*j,int T,int C,int S,u32 clut,int x0,int y0,int x1,int y1){ gpu_jobs++; if(G.e.x1-G.e.x0>=255&&G.e.x0<640)undrawn[G.e.y0>=240]=skipping; if(UNDRAWN(G.e)){touch(&G.e,x0,y0,x1,y1);return;} j->T=T;j->C=C;j->S=S;j->clut=clut;j->e=G.e;j->half=HALF(G.e)&&(T||S); /* plain clears are always whole: they may be for the next screen */
    if(T){ int w=T==1?64:T==2?128:256,x=G.e.tpx,y=G.e.tpy,cx=(clut&63)*16,cy=clut>>6&511; if((x<=dirty.x1&&x+w>dirty.x0&&y<=dirty.y1&&y+256>dirty.y0)||(T<3&&cy<=dirty.y1&&cy>=dirty.y0&&cx<=dirty.x1&&cx+256>dirty.x0))barrier(); }
    touch(&G.e,x0,y0,x1,y1); jrun(j); }
static void settp(u32 w){G.texpage=w&0x9ff;G.e.tpx=(w&15)*64;G.e.tpy=(w>>4&1)*256;G.semi=w>>5&3;G.tdepth=w>>7&3;if(G.tdepth==3)G.tdepth=2;}
static void poly(void){
    u32 c=G.cmd; int q=c>>27&1,tx=c>>26&1,g=c>>28&1,sm=c>>25&1,raw=c>>24&1; int nv=q?4:3; Vtx v[4]; const u32*p=G.buf; u32 clut=0; u32 col=p[0];
    for(int i=0;i<nv;i++){ if(g||i==0)col=*p++; v[i].r=col&255;v[i].g=col>>8&255;v[i].b=col>>16&255; u32 xy=*p++; v[i].x=((s32)(xy<<21)>>21)+G.ox;v[i].y=((s32)(xy<<5)>>21)+G.oy; if(tx){u32 t=*p++;v[i].u=t&255;v[i].v=t>>8&255;if(i==0)clut=t>>16;if(i==1)settp((t>>16&0x1ff)|(G.texpage&0x600));}else v[i].u=v[i].v=0; }
    int T=tx?G.tdepth+1:0,C=tx&&raw?0:g?2:1,S=sm?G.semi+1:0;
    if(C==2&&nv==3&&v[0].r==v[1].r&&v[0].r==v[2].r&&v[0].g==v[1].g&&v[0].g==v[2].g&&v[0].b==v[1].b&&v[0].b==v[2].b)C=1;
    if(T&&C==1&&!G.e.dither&&v[0].r==128&&v[0].g==128&&v[0].b==128)C=0;
    for(int k=0;k<nv-2;k++){ const Vtx*a=&v[k]; int mnx=a[0].x,mxx=mnx,mny=a[0].y,mxy=mny; for(int i=1;i<3;i++){if(a[i].x<mnx)mnx=a[i].x;if(a[i].x>mxx)mxx=a[i].x;if(a[i].y<mny)mny=a[i].y;if(a[i].y>mxy)mxy=a[i].y;}
        if(mxx-mnx>1023||mxy-mny>511||mxy==mny||mxx<G.e.x0||mnx>G.e.x1||mxy<G.e.y0||mny>G.e.y1)continue;
        Job*j=jnew(); j->kind=J_TRI; j->v[0]=a[0];j->v[1]=a[1];j->v[2]=a[2]; jgo(j,T,C,S,clut,mnx,mny,mxx,mxy); }
}
static void rect(void){
    u32 c=G.cmd; int tx=c>>26&1,sm=c>>25&1,raw=c>>24&1,sz=c>>27&3; const u32*p=G.buf; u32 col=*p++,xy=*p++; int x=((s32)(xy<<21)>>21)+G.ox,y=((s32)(xy<<5)>>21)+G.oy,u=0,v=0; u32 clut=0; if(tx){u32 t=*p++;u=t&255;v=t>>8&255;clut=t>>16;}
    int w,h; if(sz==0){w=*p&1023;h=*p>>16&511;}else w=h=sz==1?1:sz==2?8:16;
    int T=tx?G.tdepth+1:0,C=tx&&raw?0:1,S=sm?G.semi+1:0; if(T&&(col&0xffffff)==0x808080)C=0;
    Job*j=jnew(); j->kind=J_RECT; j->r.x=x;j->r.y=y;j->r.w=w;j->r.h=h;j->r.u=u;j->r.v=v;j->r.col=col; jgo(j,T,C,S,clut,x,y,x+w,y+h);
}
static void line(int x0,int y0,u32 c0,int x1,int y1,u32 c1,int S){ Job*j=jnew(); j->kind=J_LINE; Vtx a={x0,y0,0,0,c0&255,c0>>8&255,c0>>16&255},b={x1,y1,0,0,c1&255,c1>>8&255,c1>>16&255}; j->v[0]=a;j->v[1]=b; jgo(j,0,0,S,0,x0<x1?x0:x1,y0<y1?y0:y1,x0<x1?x1:x0,y0<y1?y1:y0); }
static void lines(void){ int g=G.cmd>>28&1,S=(G.cmd>>25&1)?G.semi+1:0;const u32*p=G.buf;u32 c0=p[0],a=p[1],c1=g?p[2]:c0,b=g?p[3]:p[2];
    int x0=((s32)(a<<21)>>21)+G.ox,y0=((s32)(a<<5)>>21)+G.oy,x1=((s32)(b<<21)>>21)+G.ox,y1=((s32)(b<<5)>>21)+G.oy; line(x0,y0,c0,x1,y1,c1,S); if(G.cmd>>27&1){G.mode=2;G.plc=c1;G.plx=x1;G.ply=y1;G.plhas=0;} }
static void fill(void){ barrier(); Job*j=jnew(); j->kind=J_FILL; j->r.col=G.buf[0];j->r.x=G.buf[1]&0x3f0;j->r.y=G.buf[1]>>16&511;j->r.w=((G.buf[2]&0x3ff)+15)&~15;j->r.h=G.buf[2]>>16&511; Env e={0}; e.x0=j->r.x;e.x1=j->r.x+j->r.w;e.y0=j->r.y;e.y1=j->r.y+j->r.h; if(e.x1>1023)e.x0=0; if(e.y1>511)e.y0=0; if(UNDRAWN(e))return; j->half=0; touch(&e,e.x0,e.y0,e.x1,e.y1); jrun(j); }
static void copy(void){barrier();int sx=G.buf[1]&1023,sy=G.buf[1]>>16&511,dx=G.buf[2]&1023,dy=G.buf[2]>>16&511,w=((G.buf[3]-1)&1023)+1,h=((G.buf[3]>>16)-1&511)+1; u16 m=G.e.setm?0x8000:0; static u16 t[1024];
    for(int j=0;j<h;j++){u16*s=vram+((sy+j)&511)*1024,*d=vram+((dy+j)&511)*1024; for(int i=0;i<w;i++)t[i]=s[(sx+i)&1023]; for(int i=0;i<w;i++){u16*q=&d[(dx+i)&1023]; if(!(G.e.chkm&&(*q&0x8000)))*q=t[i]|m;}}}
static int cmdlen(u32 c){ int op=c>>24; switch(op>>5){ case 0:return op==2?3:1; case 1:{int q=op>>3&1,t=op>>2&1,g=op>>4&1,n=q?4:3;return 1+n+(t?n:0)+(g?n-1:0);} case 2:return (op&16)?4:3; case 3:return 2+((op>>2)&1)+(((op>>3)&3)==0); case 4:return 4; case 5:case 6:return 3; } return 1; }
int gpu_trace; static void exec(void){ u32 c=G.cmd; if(gpu_trace){static char t[200];int l=0;for(int i=0;i<G.need&&i<12;i++)l+=sprintf(t+l," %08x",G.buf[i]);lg("GP%s",t);} switch(c>>29){
    case 0: if(c>>24==2)fill(); break; case 1:poly();break; case 2:lines();break; case 3:rect();break; case 4:copy();break;
    case 5: barrier(); G.wx=G.buf[1]&1023;G.wy=G.buf[1]>>16&511;G.ww=((G.buf[2]-1)&1023)+1;G.wh=((G.buf[2]>>16)-1&511)+1;G.wi=0;G.mode=1; if(G.ww*G.wh>=8192)full=skipping=0; /* a new scene's pictures: draw what comes next */ break;
    case 6: break; /* read handled on the game side */
    case 7: switch(c>>24){ case 0xe1:G.texpage=c&0x7ff;settp(c);G.texpage=c&0x7ff;G.e.dither=c>>9&1;break; case 0xe2:G.e.twmx=c&31;G.e.twmy=c>>5&31;G.e.twox=c>>10&31;G.e.twoy=c>>15&31;break;
        case 0xe3:G.e.x0=c&1023;G.e.y0=c>>10&511;break; case 0xe4:G.e.x1=c&1023;G.e.y1=c>>10&511;break; case 0xe5:G.ox=(s32)(c<<21)>>21;G.oy=(s32)(c<<10)>>21;break; case 0xe6:G.e.setm=c&1;G.e.chkm=c>>1&1;break; }break; } }
static void consume(const u32*p,int n){
    while(n>0){
        if(G.mode==1){ int tot=G.ww*G.wh; u16 m=G.e.setm?0x8000:0;
            if(!m&&!G.e.chkm&&G.wx+G.ww<=1024){ const u16*s=(const u16*)p; int av=n*2,x=G.wi%G.ww,y=G.wi/G.ww,left=tot-G.wi; int k=av<left?av:left,used=k; G.wi+=k;
                while(k){int r=G.ww-x;if(r>k)r=k;memcpy(vram+((G.wy+y)&511)*1024+G.wx+x,s,r*2);s+=r;k-=r;x=0;y++;} int wd=(used+1)/2;p+=wd;n-=wd; }
            else{ u32 w=*p++;n--; for(int k=0;k<2&&G.wi<tot;k++,w>>=16,G.wi++){u16*d=&vram[((G.wy+G.wi/G.ww)&511)*1024+((G.wx+G.wi%G.ww)&1023)];if(!(G.e.chkm&&(*d&0x8000)))*d=(u16)w|m;} }
            if(G.wi>=tot)G.mode=0; continue; }
        u32 w=*p++;n--;
        if(G.mode==2){ if((w&0xf000f000)==0x50005000&&!( (G.cmd>>28&1)&&G.plhas)){G.mode=0;continue;} int g=G.cmd>>28&1; if(g&&!G.plhas){G.plcolnext=w;G.plhas=1;continue;} u32 c1=g?(u32)G.plcolnext:G.plc; int x=((s32)(w<<21)>>21)+G.ox,y=((s32)(w<<5)>>21)+G.oy; line(G.plx,G.ply,G.plc,x,y,c1,(G.cmd>>25&1)?G.semi+1:0); G.plx=x;G.ply=y;G.plc=c1;G.plhas=0;continue; }
        if(G.n==0){G.cmd=w;G.need=cmdlen(w);} G.buf[G.n++]=w; if(G.n>=G.need){G.n=0;exec();}
    }
}
/* ---- present: copy the shown area out for the host */
#ifdef __3DS__
static volatile u32 sent NOSTATE;
#define LAG ((s32)(sent-present_seq))
#else
int fake_lag; /* the PC test sets this to try the leaving out */
#define LAG fake_lag
#endif
extern volatile u32 present_seq;
static int still NOSTATE,row NOSTATE;
/* decide whether the next picture is drawn: up to three in a row are not, while the drawing is behind.
   Only when the game has been redrawing the whole screen each time: a picture made once must not be lost. */
static void next_picture(void){ still=0; row=skipping?row+1:0; skipping=full>=4&&row<3&&LAG>2; if(skipping)gpu_skips++; }
/* the game shows its other buffer (line y): comes in order with the drawing. If that one was left undrawn,
   the picture before it stays on the screen. */
static void do_flip(int y){ barrier(); if(!tall){full=area>=256*200?full+1:0;area=0;hide=undrawn[y>=240];next_picture();} }
static int left_out(int w,int h){ int was=tall; tall=h>256; if(tall!=was)full=area=0; if(tall){full=area>=w*h?full+1:0;area=0;}
    if(tall!=was)skipping=hide=row=undrawn[0]=undrawn[1]=0; else if(tall){hide=skipping;next_picture();} else if(++still>8)skipping=hide=0;
    if(hide)present_seq++; return hide; }
#ifdef __3DS__
/* on the 3DS: straight into one of three 512x256 RGB5A1 pictures the GPU can fetch */
u16*present_lin[3] NOSTATE; GpuDisp present_disp[3] NOSTATE; volatile int present_idx NOSTATE; volatile u32 present_seq NOSTATE;
static void do_present(int x,int y,int w,int h,int fl){ barrier();
    if(left_out(w,h))return;
    int b=(present_idx+1)%3; GpuDisp*d=&present_disp[b]; int ys=h>256?2:1,xs=w>512?2:1; u16*o=present_lin[b]; d->x=x;d->y=y;d->bpp24=fl&1;d->off=fl>>1&1; d->w=w/xs;d->h=h/ys; int ow=d->w;
    if(!d->off&&o){ for(int j=0;j<h;j+=ys,o+=512){ const u16*s=vram+((y+j)&511)*1024+x; int lim=1024-x;
        if(d->bpp24){ const u8*q=(const u8*)s; int m=lim*2/3; if(m>w)m=w; int i=0; for(;i*xs<m;i++,q+=3*xs)o[i]=(q[0]>>3)<<11|(q[1]>>3)<<6|(q[2]>>3)<<1|1; for(;i<ow;i++)o[i]=1; }
        else if(xs==1&&!((x|w)&1)&&w<=lim){ const u32*p=(const u32 __attribute__((may_alias))*)s; u32 __attribute__((may_alias))*q=(u32 __attribute__((may_alias))*)o; for(int i=w/2;i;i--){u32 v=*p++; *q++=(v&0x001f001f)<<11|(v&0x03e003e0)<<1|(v>>9&0x003e003e)|0x00010001;} }
        else for(int i=0;i<ow;i++){u32 v=i*xs<lim?s[i*xs]:0;o[i]=(v&31)<<11|(v&0x3e0)<<1|(v>>9&0x3e)|1;}
        o[ow<512?ow:511]=o[ow-1]; } }
    __asm__ volatile("mcr p15,0,%0,c7,c10,5"::"r"(0):"memory"); present_idx=b; present_seq++;
}
#else
u16 present_buf[2][640*512] NOSTATE; GpuDisp present_disp[2]; volatile int present_idx; volatile u32 present_seq;
static void do_present(int x,int y,int w,int h,int fl){ barrier();
    if(left_out(w,h))return;
    int b=!present_idx; GpuDisp*d=&present_disp[b]; d->x=x;d->y=y;d->w=w;d->h=h;d->bpp24=fl&1;d->off=fl>>1&1;
    if(!d->off){ if(d->bpp24){ for(int j=0;j<h;j++){const u8*s=(u8*)(vram+((y+j)&511)*1024+x);u16*o=present_buf[b]+j*w; int lim=(1024-x)*2/3; for(int i=0;i<w&&i<lim;i++,s+=3)o[i]=(s[0]>>3)|(s[1]>>3)<<5|(s[2]>>3)<<10;} }
        else for(int j=0;j<h;j++){ int r=x+w<=1024?w:1024-x,l=h>256?j&~1:j; memcpy(present_buf[b]+j*w,vram+((y+l)&511)*1024+x,r*2); } }
    present_idx=b; present_seq++;
}
#endif
/* ---- transport */
#ifdef GPU_THREAD
#define RB (1u<<18)
static u32 ring[RB] NOSTATE; static volatile u32 rb_w NOSTATE,rb_r NOSTATE; static LightEvent rb_ev NOSTATE; volatile u32 gpu_busy_ticks NOSTATE; static volatile int gpu_quit NOSTATE;
/* packets: header (type<<24|count) then words; type 0 gp0, 1 present, 2 the shown buffer changed */
static void put(u32 type,const u32*p,int n){
    while(rb_w-rb_r+n+1>RB){LightEvent_Signal(&rb_ev);svcSleepThread(50000);}
    u32 w=rb_w; ring[w++&(RB-1)]=type<<24|n; for(int i=0;i<n;i++)ring[w++&(RB-1)]=p[i]; DMB(); rb_w=w; 
}
static void kick(void){LightEvent_Signal(&rb_ev);}
void gpu_sync(void){ while(rb_r!=rb_w||!lanes_done()){LightEvent_Signal(&rb_ev);LightEvent_Signal(&jev);svcSleepThread(20000);} DMB(); }
void gpu_thread(void*a){ (void)a; while(!gpu_quit){ if(probing==1||probing==2)probe(); if(rb_r==rb_w){LightEvent_WaitTimeout(&rb_ev,5000000);continue;} DMB(); u64 t0=svcGetSystemTick();
    u32 r=rb_r,h=ring[r++&(RB-1)]; int n=h&0xffffff; if(h>>24==1){u32 a0=ring[r&(RB-1)],a1=ring[(r+1)&(RB-1)],a2=ring[(r+2)&(RB-1)];do_present(a0&0xffff,a0>>16,a1&0xffff,a1>>16,a2);r+=n;}
    else if(h>>24==2){do_flip(ring[r&(RB-1)]);r+=n;}
    else while(n){int k=RB-(r&(RB-1));if(k>n)k=n;consume(&ring[r&(RB-1)],k);r+=k;n-=k;} DMB(); rb_r=r; gpu_busy_ticks+=(u32)(svcGetSystemTick()-t0)>>8; } }
void gpu_thread_init(void){LightEvent_Init(&rb_ev,RESET_ONESHOT);LightEvent_Init(&jev,RESET_ONESHOT);LightEvent_Init(&iev,RESET_ONESHOT);clean();}
void gpu_helper_stop(int on){gpu_helper=0;hquit=!on;DMB();LightEvent_Signal(&jev);}   /* on: only gets it ready for the next one */
void gpu_idle_stop(void){free_on=0;iquit=1;DMB();LightEvent_Signal(&iev);}
void gpu_thread_stop(void){gpu_quit=1;kick();}
volatile u32 gpu_wait_ticks NOSTATE;
static void submit(const u32*p,int n){put(0,p,n);}
static void present(u32 a,u32 b,u32 c){u32 t[3]={a,b,c};
    if((s32)(sent-present_seq)>10){ u64 t0=svcGetSystemTick(); while((s32)(sent-present_seq)>10){kick();svcSleepThread(100000);} gpu_wait_ticks+=(u32)(svcGetSystemTick()-t0)>>8; }   /* only a safety stop: pictures are left out long before this */
    sent++; put(1,t,3);kick();}
static void flip(u32 y){put(2,&y,1);}
int gpu_backlog(void){return rb_w-rb_r;}
#else
void gpu_sync(void){}
static void submit(const u32*p,int n){consume(p,n);}
static void present(u32 a,u32 b,u32 c){do_present(a&0xffff,a>>16,b&0xffff,b>>16,c);}
static void flip(u32 y){do_flip(y);}
int gpu_backlog(void){return 0;}
#endif
/* ---- game side */
void gpu_reset(void){ memset(&G,0,sizeof G);memset(&D,0,sizeof D);D.blank=1;D.hx1=0x260;D.hx2=0xc60;D.vy1=16;D.vy2=256; }
u32 gpu_reads NOSTATE;
/* the game side only needs to spot C0 (read back) commands; track command framing */
static struct{int left;int poly;}F; 
static void scan(const u32*p,int n){ int i=0; int st=0; while(i<n){ if(F.left){int k=n-i<F.left?n-i:F.left;F.left-=k;i+=k;continue;} if(F.poly){if((p[i]&0xf000f000)==0x50005000)F.poly=0;i++;continue;}
        u32 c=p[i]; int L=cmdlen(c),op=c>>29; if(i+L>n){ /* split command: rare */ }
        if(op==6&&i+2<n){ if(st<i)submit(p+st,i-st); D.rx=p[i+1]&1023;D.ry=p[i+1]>>16&511;D.rw=((p[i+2]-1)&1023)+1;D.rh=((p[i+2]>>16)-1&511)+1;D.ri=0;D.rdact=1;gpu_reads++;gpu_sync(); i+=3;st=i;continue; }
        if(op==5&&i+2<n){int w=((p[i+2]-1)&1023)+1,h=((p[i+2]>>16)-1&511)+1;F.left=(w*h+1)/2;} if(op==2&&(c>>27&1))F.poly=1; i+=L; if(i>n){F.left+=i-n;i=n;} }
    if(st<n)submit(p+st,n-st); }
static struct{u32 b[4];int n;}W1;
void gpu_gp0n(const u32*p,int n){ scan(p,n); }
void gpu_gp0(u32 w){ /* port writes come one at a time: hold back image transfer headers so scan() sees them whole */
    if(!F.left&&!F.poly){ if(W1.n||w>>29==5||w>>29==6){W1.b[W1.n++]=w; if(W1.n==3){W1.n=0;scan(W1.b,3);} return;} }
    scan(&w,1); }
u32 gpu_read(void){ if(!D.rdact)return D.info; u32 v=0; for(int k=0;k<2;k++){ if(D.ri<D.rw*D.rh){v|=(u32)vram[((D.ry+D.ri/D.rw)&511)*1024+((D.rx+D.ri%D.rw)&1023)]<<(16*k);D.ri++;} } if(D.ri>=D.rw*D.rh)D.rdact=0; D.info=v; return v; }
void gpu_gp1(u32 w){ switch(w>>24&0x3f){ case 0:{D.dx=D.dy=0;D.mode=0;D.blank=1;D.dma=0;D.rdact=0;F.left=F.poly=0;W1.n=0;u32 z[]={0xe1000000,0xe2000000,0xe3000000,0xe4000000,0xe5000000,0xe6000000};submit(z,6);}break; case 1:W1.n=0;break; case 3:D.blank=w&1;break; case 4:D.dma=w&3;break; case 5:if(D.dx!=(w&1023)||D.dy!=(w>>10&511))flip(w>>10&511);D.dx=w&1023;D.dy=w>>10&511;break; case 6:D.hx1=w&0xfff;D.hx2=w>>12&0xfff;break; case 7:D.vy1=w&1023;D.vy2=w>>10&1023;break; case 8:D.mode=w&0xff;break; case 0x10:if((w&15)==7)D.info=2;break; } }
u32 gpu_hdiv(void){static const u8 t[4]={10,8,5,4};return D.mode&0x40?7:t[D.mode&3];}
extern u32 vbl_count; static u64 last_vbl;
u32 gpu_stat(void){ u32 v=0x1c000000|D.blank<<23|(D.mode&0x3f)<<17|(D.mode&0x40)<<10|(u32)D.dma<<29; if(D.dma==2||D.dma==1)v|=1u<<25; if(D.rdact)v|=1u<<27;
    if(D.mode&0x20){ if(D.field)v|=0x80000000u; if(!D.field)v|=0x2000; }
    else{ u32 ln=(u32)((hw_now()-last_vbl)/(VBL_CYC/LINES)); if(ln&1)v|=0x80000000u; v|=0x2000; }
    cpu.cyc-=8; return v; }
void gpu_vblank(void){ last_vbl=hw_now(); D.field^=1; static const u16 ws[4]={256,320,512,640}; int w=D.mode&0x40?368:ws[D.mode&3]; int h=D.vy2-D.vy1; if(h<1)h=240; if(h>256)h=256; if((D.mode&0x24)==0x24)h*=2; present(D.dx|D.dy<<16,w|h<<16,(D.mode>>4&1)|(D.blank?2:0)); }
