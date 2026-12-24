/* PS1 graphics chip: command parser + span rasteriser working on the 1024x512 16-bit VRAM.
   On the 3DS the parser and rasteriser run on their own core, fed by a ring buffer. */
#include "hw.h"
#ifdef __3DS__
#include <3ds.h>
#endif
u16 vram[1024*512] __attribute__((aligned(32)));
static struct{
    u32 buf[16]; int n,need; u32 cmd; int mode; /* 0 cmd,1 vram write,2 polyline */
    int wx,wy,ww,wh,wi; 
    int tpx,tpy,semi,tdepth,dither,tdis; int twmx,twmy,twox,twoy; int x0,y0,x1,y1,ox,oy; int setm,chkm; u32 texpage;
    u32 plc; s16 plx,ply; int plhas,plcolnext;
}G;
/* host side (game thread) */
static struct{ int dx,dy; u32 mode; int hx1,hx2,vy1,vy2; int blank; int rx,ry,rw,rh,ri; u32 rdlast; int dma; int field; u32 info; u32 t_vbl_lo; u64 tv; int rdact; int parse_left; }D;
void gpu_state(void**p,u32*n){*p=&G;*n=sizeof G;} void gpu_state2(void**p,u32*n){*p=&D;*n=sizeof D;}
static const s8 dith[4][4]={{-4,0,-3,1},{2,-2,3,-1},{-3,1,-4,0},{3,-1,2,-2}};
static u8 clmp[256+512+256]; /* index -256..767 -> 5 bit */
#define CL5(v) clmp[(v)+256]
#define INL static inline __attribute__((always_inline))
INL u32 blend(u32 b,u32 f,int m){
    if(m==0)return ((b&0x7bde)>>1)+((f&0x7bde)>>1)+(b&f&0x0421);
    if(m==1||m==3){ if(m==3)f=(f>>2)&0x1ce7; b&=0x7fff;f&=0x7fff; u32 s=b+f,c=(s-((b^f)&0x8421))&0x8420; return ((s-c)|(c-(c>>5)))&0x7fff; }
    /* b-f saturating */ { b&=0x7fff;f&=0x7fff; u32 d=b-f+0x8420, bo=(d-((b^f)&0x8420))&0x8420; bo=(d-((b^f^0)&0x8420)); (void)bo; s32 r=(s32)(b&31)-(s32)(f&31),g=(s32)(b&0x3e0)-(s32)(f&0x3e0),l=(s32)(b&0x7c00)-(s32)(f&0x7c00); r=r<0?0:r;g=g<0?0:g;l=l<0?0:l; return r|g|l; }
}
typedef struct{ u16*d; int n; int x,y; s32 u,v,du,dv; s32 r,g,b,dr,dg,db; const u16*tp;const u16*clut; u32 ua,uo,va,vo; int m; }Span;
/* T:0 none 1:4bit 2:8bit 3:15bit; C:0 raw 1 flat 2 gouraud; S:0 opaque else semi mode+1; Q dither; K mask handling */
INL void span(Span*s,const int T,const int C,const int S,const int Q,const int K){
    u16*d=s->d,*e=d+s->n; s32 u=s->u,v=s->v,r=s->r,g=s->g,b=s->b; const s8*dt=dith[s->y&3]; int x=s->x;
    const s32 du=s->du,dv=s->dv; u32 fc=0; if(C==1&&T==0)fc=(r>>19)|(g>>19)<<5|(b>>19)<<10; s32 fr=r>>16,fg=g>>16,fb=b>>16;
    const u16 setm=K&&G.setm?0x8000:0;
    for(;d<e;d++,x++){
        u32 o; u32 st=1;
        if(T){ u32 uu=((u32)(u>>16)&s->ua)|s->uo,vv=((u32)(v>>16)&s->va)|s->vo; u32 t; const u16*row=s->tp+vv*1024;
            if(T==1){t=row[uu>>2]>>((uu&3)*4)&15;t=s->clut[t];}else if(T==2){t=row[uu>>1]>>((uu&1)*8)&255;t=s->clut[t];}else t=row[uu];
            u+=du;v+=dv;
            if(!t){if(C==2){r+=s->dr;g+=s->dg;b+=s->db;}continue;}
            st=t>>15;
            if(C==0)o=t; else{ s32 cr=C==2?r>>16:fr,cg=C==2?g>>16:fg,cb=C==2?b>>16:fb;
                s32 a1=(s32)((t&31)*cr)>>4,a2=(s32)((t>>5&31)*cg)>>4,a3=(s32)((t>>10&31)*cb)>>4;
                if(Q){int q=dt[x&3];a1+=q;a2+=q;a3+=q;} o=CL5(a1)|CL5(a2)<<5|CL5(a3)<<10|(t&0x8000); }
        }else if(C==2){ s32 a1=r>>16,a2=g>>16,a3=b>>16; if(Q){int q=dt[x&3];a1+=q;a2+=q;a3+=q;o=CL5(a1)|CL5(a2)<<5|CL5(a3)<<10;}else o=(a1>>3&31)|(a2>>3&31)<<5|(a3>>3&31)<<10; }
        else o=fc;
        if(C==2){r+=s->dr;g+=s->dg;b+=s->db;}
        if(K&&G.chkm&&(*d&0x8000))continue;
        if(S&&st)o=blend(*d,o,S-1)|(T?0x8000:0);
        *d=o|(K?setm:0);
    }
}
typedef void(*SpanFn)(Span*);
#define F1(T,C,S,Q) static void sp_##T##C##S##Q(Span*s){span(s,T,C,S,Q,0);}
#define F2(T,C,S) F1(T,C,S,0) F1(T,C,S,1)
#define F3(T,C) F2(T,C,0) F2(T,C,1) F2(T,C,2) F2(T,C,3) F2(T,C,4)
#define F4(T) F3(T,0) F3(T,1) F3(T,2)
F4(0) F4(1) F4(2) F4(3)
#define E2(T,C,S) {sp_##T##C##S##0,sp_##T##C##S##1}
#define E3(T,C) {E2(T,C,0),E2(T,C,1),E2(T,C,2),E2(T,C,3),E2(T,C,4)}
#define E4(T) {E3(T,0),E3(T,1),E3(T,2)}
static const SpanFn sft[4][3][5][2]={E4(0),E4(1),E4(2),E4(3)};
static int kT,kC,kS,kQ; static void sp_mask(Span*s){span(s,kT,kC,kS,kQ,1);}
static SpanFn pick(int T,int C,int S,int Q){ if(G.setm||G.chkm){kT=T;kC=C;kS=S;kQ=Q;return sp_mask;} return sft[T][C][S][Q]; }
typedef struct{int x,y,u,v,r,g,b;}Vtx;
static void texset(Span*s,u32 clut){ s->tp=vram+G.tpy*1024+G.tpx; s->clut=vram+(clut>>6&511)*1024+(clut&63)*16; s->ua=~(G.twmx*8)&255;s->uo=(G.twox&G.twmx)*8;s->va=~(G.twmy*8)&255;s->vo=(G.twoy&G.twmy)*8; }
static inline s32 fix(float f){return (s32)f;}
static void tri(const Vtx*a,const Vtx*b,const Vtx*c,int T,int C,int S,u32 clut){
    const Vtx*t; const Vtx*o=a;
    int mnx=a->x<b->x?a->x:b->x,mxx=a->x>b->x?a->x:b->x; if(c->x<mnx)mnx=c->x;if(c->x>mxx)mxx=c->x;
    if(b->y<a->y){t=a;a=b;b=t;} if(c->y<a->y){t=a;a=c;c=t;} if(c->y<b->y){t=b;b=c;c=t;}
    if(mxx-mnx>1023||c->y-a->y>511||c->y==a->y)return; if(mxx<G.x0||mnx>G.x1||c->y<G.y0||a->y>G.y1)return;
    int d=(b->x-a->x)*(c->y-a->y)-(c->x-a->x)*(b->y-a->y); if(!d)return;
    Span s; float id=65536.0f/(float)d; s32 y10=b->y-a->y,y20=c->y-a->y,x10=b->x-a->x,x20=c->x-a->x;
    s32 duy=0,dvy=0,dry=0,dgy=0,dby=0; s.du=s.dv=s.dr=s.dg=s.db=0; (void)o;
#define GR(f,dx,dy) {int p=b->f-a->f,q=c->f-a->f; dx=fix((float)(p*y20-q*y10)*id); dy=fix((float)(q*x10-p*x20)*id);}
    if(T){GR(u,s.du,duy)GR(v,s.dv,dvy)} if(C==2){GR(r,s.dr,dry)GR(g,s.dg,dgy)GR(b,s.db,dby)}
    if(T)texset(&s,clut); else s.tp=s.clut=0,s.ua=s.uo=s.va=s.vo=0;
    SpanFn f=pick(T,C,S,G.dither&&(C==2||(T&&C)));
    s32 sl=((c->x-a->x)*65536)/(c->y-a->y), xl=a->x*65536; int left=d>0; /* long edge is left when b is to the right */
    for(int part=0;part<2;part++){
        const Vtx*p=part?b:a,*q=part?c:b; int h=q->y-p->y; if(!h)continue; s32 ss=((q->x-p->x)*65536)/h; s32 xs=p->x*65536; int y=p->y,ye=q->y;
        if(ye>G.y1+1)ye=G.y1+1; if(y<G.y0){xs+=ss*(G.y0-y);y=G.y0;}
        for(;y<ye;y++,xs+=ss){ s32 xx=xl+sl*(y-a->y); s32 l=left?xx:xs,r=left?xs:xx; int x0=(l+0xffff)>>16,x1=(r+0xffff)>>16; if(x0<G.x0)x0=G.x0; if(x1>G.x1+1)x1=G.x1+1; if(x0>=x1)continue;
            int ex=x0-a->x,ey=y-a->y; s.d=vram+y*1024+x0;s.n=x1-x0;s.x=x0;s.y=y;
            if(T){s.u=(a->u<<16)+0x8000+ex*s.du+ey*duy;s.v=(a->v<<16)+0x8000+ex*s.dv+ey*dvy;}
            if(C==2){s.r=(a->r<<16)+0x8000+ex*s.dr+ey*dry;s.g=(a->g<<16)+0x8000+ex*s.dg+ey*dgy;s.b=(a->b<<16)+0x8000+ex*s.db+ey*dby;}
            else{s.r=a->r<<16;s.g=a->g<<16;s.b=a->b<<16;}
            f(&s); }
    }
}
static void settp(u32 w){G.texpage=w&0x9ff;G.tpx=(w&15)*64;G.tpy=(w>>4&1)*256;G.semi=w>>5&3;G.tdepth=w>>7&3;if(G.tdepth==3)G.tdepth=2;}
static void poly(void){
    u32 c=G.cmd; int q=c>>27&1,tx=c>>26&1,g=c>>28&1,sm=c>>25&1,raw=c>>24&1; int nv=q?4:3; Vtx v[4]; const u32*p=G.buf; u32 clut=0; u32 col=p[0];
    for(int i=0;i<nv;i++){ if(g||i==0)col=*p++; v[i].r=col&255;v[i].g=col>>8&255;v[i].b=col>>16&255; u32 xy=*p++; v[i].x=((s32)(xy<<21)>>21)+G.ox;v[i].y=((s32)(xy<<5)>>21)+G.oy; if(tx){u32 t=*p++;v[i].u=t&255;v[i].v=t>>8&255;if(i==0)clut=t>>16;if(i==1)settp((t>>16&0x1ff)|(G.texpage&0x600));}else v[i].u=v[i].v=0; }
    int T=tx?G.tdepth+1:0,C=tx&&raw?0:g?2:1,S=sm?G.semi+1:0;
    if(C==2&&nv==3&&v[0].r==v[1].r&&v[0].r==v[2].r&&v[0].g==v[1].g&&v[0].g==v[2].g&&v[0].b==v[1].b&&v[0].b==v[2].b)C=1;
    if(T&&C==1&&!G.dither&&v[0].r==128&&v[0].g==128&&v[0].b==128)C=0;
    tri(&v[0],&v[1],&v[2],T,C,S,clut); if(q)tri(&v[1],&v[2],&v[3],T,C,S,clut);
}
static void rect(void){
    u32 c=G.cmd; int tx=c>>26&1,sm=c>>25&1,raw=c>>24&1,sz=c>>27&3; const u32*p=G.buf; u32 col=*p++,xy=*p++; int x=((s32)(xy<<21)>>21)+G.ox,y=((s32)(xy<<5)>>21)+G.oy,u=0,v=0; u32 clut=0; if(tx){u32 t=*p++;u=t&255;v=t>>8&255;clut=t>>16;}
    int w,h; if(sz==0){w=*p&1023;h=*p>>16&511;}else w=h=sz==1?1:sz==2?8:16;
    int T=tx?G.tdepth+1:0,C=tx&&raw?0:1,S=sm?G.semi+1:0; if(T&&(col&0xffffff)==0x808080)C=0;
    Span s; s.du=65536;s.dv=0;s.dr=s.dg=s.db=0; if(T)texset(&s,clut); else{s.tp=s.clut=0;s.ua=s.uo=s.va=s.vo=0;} s.r=(col&255)<<16;s.g=(col>>8&255)<<16;s.b=(col>>16&255)<<16;
    if(x<G.x0){u+=G.x0-x;w-=G.x0-x;x=G.x0;} if(y<G.y0){v+=G.y0-y;h-=G.y0-y;y=G.y0;} if(x+w>G.x1+1)w=G.x1+1-x; if(y+h>G.y1+1)h=G.y1+1-y; if(w<=0||h<=0)return;
    SpanFn f=pick(T,C,S,0); for(int j=0;j<h;j++){s.d=vram+(y+j)*1024+x;s.n=w;s.x=x;s.y=y+j;s.u=u<<16;s.v=(v+j)<<16;f(&s);}
}
static void line(int x0,int y0,u32 c0,int x1,int y1,u32 c1,int S){
    int dx=x1-x0,dy=y1-y0,ax=abs(dx),ay=abs(dy),n=ax>ay?ax:ay; if(ax>1023||ay>511)return; s32 x=(x0<<16)+0x8000,y=(y0<<16)+0x8000,sx=n?dx*65536/n:0,sy=n?dy*65536/n:0;
    s32 r=(c0&255)<<16,g=(c0>>8&255)<<16,b=(c0>>16&255)<<16,dr=n?((s32)(c1&255)-(s32)(c0&255))*65536/n:0,dg=n?((s32)(c1>>8&255)-(s32)(c0>>8&255))*65536/n:0,db=n?((s32)(c1>>16&255)-(s32)(c0>>16&255))*65536/n:0;
    for(int i=0;i<=n;i++,x+=sx,y+=sy,r+=dr,g+=dg,b+=db){int px=x>>16,py=y>>16;if(px<G.x0||px>G.x1||py<G.y0||py>G.y1)continue;u16*d=&vram[py*1024+px];if(G.chkm&&(*d&0x8000))continue;int q=G.dither?dith[py&3][px&3]:0;u32 o=CL5((r>>16)+q)|CL5((g>>16)+q)<<5|CL5((b>>16)+q)<<10;if(S)o=blend(*d,o,S-1);*d=o|(G.setm?0x8000:0);}
}
static void lines(void){ int g=G.cmd>>28&1,S=(G.cmd>>25&1)?G.semi+1:0;const u32*p=G.buf;u32 c0=p[0],a=p[1],c1=g?p[2]:c0,b=g?p[3]:p[2];
    int x0=((s32)(a<<21)>>21)+G.ox,y0=((s32)(a<<5)>>21)+G.oy,x1=((s32)(b<<21)>>21)+G.ox,y1=((s32)(b<<5)>>21)+G.oy; line(x0,y0,c0,x1,y1,c1,S); if(G.cmd>>27&1){G.mode=2;G.plc=c1;G.plx=x1;G.ply=y1;G.plhas=0;} }
static void fill(void){u32 c=G.buf[0];u16 v=(c>>3&31)|(c>>11&31)<<5|(c>>19&31)<<10;int x=G.buf[1]&0x3f0,y=G.buf[1]>>16&511,w=((G.buf[2]&0x3ff)+15)&~15,h=G.buf[2]>>16&511;
    for(int j=0;j<h;j++){u16*d=vram+((y+j)&511)*1024;for(int i=0;i<w;i++)d[(x+i)&1023]=v;}}
static void copy(void){int sx=G.buf[1]&1023,sy=G.buf[1]>>16&511,dx=G.buf[2]&1023,dy=G.buf[2]>>16&511,w=((G.buf[3]-1)&1023)+1,h=((G.buf[3]>>16)-1&511)+1; u16 m=G.setm?0x8000:0; static u16 t[1024];
    for(int j=0;j<h;j++){u16*s=vram+((sy+j)&511)*1024,*d=vram+((dy+j)&511)*1024; for(int i=0;i<w;i++)t[i]=s[(sx+i)&1023]; for(int i=0;i<w;i++){u16*q=&d[(dx+i)&1023]; if(!(G.chkm&&(*q&0x8000)))*q=t[i]|m;}}}
static int cmdlen(u32 c){ int op=c>>24; switch(op>>5){ case 0:return op==2?3:1; case 1:{int q=op>>3&1,t=op>>2&1,g=op>>4&1,n=q?4:3;return 1+n+(t?n:0)+(g?n-1:0);} case 2:return (op&16)?4:3; case 3:return 2+((op>>2)&1)+(((op>>3)&3)==0); case 4:return 4; case 5:case 6:return 3; } return 1; }
int gpu_trace; static void exec(void){ u32 c=G.cmd; if(gpu_trace){static char t[200];int l=0;for(int i=0;i<G.need&&i<12;i++)l+=sprintf(t+l," %08x",G.buf[i]);lg("GP%s",t);} switch(c>>29){
    case 0: if(c>>24==2)fill(); break; case 1:poly();break; case 2:lines();break; case 3:rect();break; case 4:copy();break;
    case 5: G.wx=G.buf[1]&1023;G.wy=G.buf[1]>>16&511;G.ww=((G.buf[2]-1)&1023)+1;G.wh=((G.buf[2]>>16)-1&511)+1;G.wi=0;G.mode=1;break;
    case 6: break; /* read handled on the game side */
    case 7: switch(c>>24){ case 0xe1:G.texpage=c&0x7ff;settp(c);G.texpage=c&0x7ff;G.dither=c>>9&1;break; case 0xe2:G.twmx=c&31;G.twmy=c>>5&31;G.twox=c>>10&31;G.twoy=c>>15&31;break;
        case 0xe3:G.x0=c&1023;G.y0=c>>10&511;break; case 0xe4:G.x1=c&1023;G.y1=c>>10&511;break; case 0xe5:G.ox=(s32)(c<<21)>>21;G.oy=(s32)(c<<10)>>21;break; case 0xe6:G.setm=c&1;G.chkm=c>>1&1;break; }break; } }
static void consume(const u32*p,int n){
    while(n>0){
        if(G.mode==1){ int tot=G.ww*G.wh; u16 m=G.setm?0x8000:0;
            if(!m&&!G.chkm&&G.wx+G.ww<=1024){ const u16*s=(const u16*)p; int av=n*2,x=G.wi%G.ww,y=G.wi/G.ww,left=tot-G.wi; int k=av<left?av:left,used=k; G.wi+=k;
                while(k){int r=G.ww-x;if(r>k)r=k;memcpy(vram+((G.wy+y)&511)*1024+G.wx+x,s,r*2);s+=r;k-=r;x=0;y++;} int wd=(used+1)/2;p+=wd;n-=wd; }
            else{ u32 w=*p++;n--; for(int k=0;k<2&&G.wi<tot;k++,w>>=16,G.wi++){u16*d=&vram[((G.wy+G.wi/G.ww)&511)*1024+((G.wx+G.wi%G.ww)&1023)];if(!(G.chkm&&(*d&0x8000)))*d=(u16)w|m;} }
            if(G.wi>=tot)G.mode=0; continue; }
        u32 w=*p++;n--;
        if(G.mode==2){ if((w&0xf000f000)==0x50005000&&!( (G.cmd>>28&1)&&G.plhas)){G.mode=0;continue;} int g=G.cmd>>28&1; if(g&&!G.plhas){G.plcolnext=w;G.plhas=1;continue;} u32 c1=g?(u32)G.plcolnext:G.plc; int x=((s32)(w<<21)>>21)+G.ox,y=((s32)(w<<5)>>21)+G.oy; line(G.plx,G.ply,G.plc,x,y,c1,(G.cmd>>25&1)?G.semi+1:0); G.plx=x;G.ply=y;G.plc=c1;G.plhas=0;continue; }
        if(G.n==0){G.cmd=w;G.need=cmdlen(w);} G.buf[G.n++]=w; if(G.n>=G.need){G.n=0;exec();}
    }
}
/* ---- present: copy the shown area out for the host */
u16 present_buf[2][640*512]; GpuDisp present_disp[2]; volatile int present_idx; volatile u32 present_seq;
static void do_present(int x,int y,int w,int h,int fl){
    int b=!present_idx; GpuDisp*d=&present_disp[b]; d->x=x;d->y=y;d->w=w;d->h=h;d->bpp24=fl&1;d->off=fl>>1&1;
    if(!d->off){ if(d->bpp24){ for(int j=0;j<h;j++){const u8*s=(u8*)(vram+((y+j)&511)*1024+x);u16*o=present_buf[b]+j*w; int lim=(1024-x)*2/3; for(int i=0;i<w&&i<lim;i++,s+=3)o[i]=(s[0]>>3)|(s[1]>>3)<<5|(s[2]>>3)<<10;} }
        else for(int j=0;j<h;j++){ int r=x+w<=1024?w:1024-x; memcpy(present_buf[b]+j*w,vram+((y+j)&511)*1024+x,r*2); } }
    present_idx=b; present_seq++;
}
/* ---- transport */
#ifdef GPU_THREAD
#define RB (1u<<18)
static u32 ring[RB]; static volatile u32 rb_w,rb_r; static LightEvent rb_ev,rb_done; volatile u32 gpu_busy_ticks; static volatile int gpu_quit;
#define DMB() __asm__ volatile("mcr p15,0,%0,c7,c10,5"::"r"(0):"memory")
/* packets: header (type<<24|count) then words; type 0 gp0, 1 present */
static void put(u32 type,const u32*p,int n){
    while(rb_w-rb_r+n+1>RB){LightEvent_Signal(&rb_ev);svcSleepThread(50000);}
    u32 w=rb_w; ring[w++&(RB-1)]=type<<24|n; for(int i=0;i<n;i++)ring[w++&(RB-1)]=p[i]; DMB(); rb_w=w; 
}
static void kick(void){LightEvent_Signal(&rb_ev);}
void gpu_sync(void){ while(rb_r!=rb_w){LightEvent_Signal(&rb_ev);svcSleepThread(20000);} DMB(); }
void gpu_thread(void*a){ (void)a; while(!gpu_quit){ if(rb_r==rb_w){LightEvent_WaitTimeout(&rb_ev,5000000);continue;} DMB(); u64 t0=svcGetSystemTick();
    u32 r=rb_r,h=ring[r++&(RB-1)]; int n=h&0xffffff; if(h>>24==1){u32 a0=ring[r&(RB-1)],a1=ring[(r+1)&(RB-1)],a2=ring[(r+2)&(RB-1)];do_present(a0&0xffff,a0>>16,a1&0xffff,a1>>16,a2);r+=n;}
    else while(n){int k=RB-(r&(RB-1));if(k>n)k=n;consume(&ring[r&(RB-1)],k);r+=k;n-=k;} DMB(); rb_r=r; gpu_busy_ticks+=(u32)(svcGetSystemTick()-t0); } }
void gpu_thread_init(void){LightEvent_Init(&rb_ev,RESET_ONESHOT);LightEvent_Init(&rb_done,RESET_ONESHOT);}
void gpu_thread_stop(void){gpu_quit=1;kick();}
static void submit(const u32*p,int n){put(0,p,n);}
static void present(u32 a,u32 b,u32 c){u32 t[3]={a,b,c};
    static u32 last; u32 seq=present_seq; if(seq-last==0&&rb_w-rb_r>RB/2)gpu_sync(); last=seq; put(1,t,3);kick();}
int gpu_backlog(void){return rb_w-rb_r;}
#else
void gpu_sync(void){}
static void submit(const u32*p,int n){consume(p,n);}
static void present(u32 a,u32 b,u32 c){do_present(a&0xffff,a>>16,b&0xffff,b>>16,c);}
int gpu_backlog(void){return 0;}
#endif
/* ---- game side */
void gpu_reset(void){ memset(&G,0,sizeof G);memset(&D,0,sizeof D);D.blank=1;D.hx1=0x260;D.hx2=0xc60;D.vy1=16;D.vy2=256; for(int i=0;i<1024;i++){int v=i-256;clmp[i]=v<0?0:v>255?31:v>>3;} }
/* the game side only needs to spot C0 (read back) commands; track command framing */
static struct{int left;int poly;}F; 
static void scan(const u32*p,int n){ int i=0; int st=0; while(i<n){ if(F.left){int k=n-i<F.left?n-i:F.left;F.left-=k;i+=k;continue;} if(F.poly){if((p[i]&0xf000f000)==0x50005000)F.poly=0;i++;continue;}
        u32 c=p[i]; int L=cmdlen(c),op=c>>29; if(i+L>n){ /* split command: rare */ }
        if(op==6&&i+2<n){ if(st<i)submit(p+st,i-st); D.rx=p[i+1]&1023;D.ry=p[i+1]>>16&511;D.rw=((p[i+2]-1)&1023)+1;D.rh=((p[i+2]>>16)-1&511)+1;D.ri=0;D.rdact=1;gpu_sync(); i+=3;st=i;continue; }
        if(op==5&&i+2<n){int w=((p[i+2]-1)&1023)+1,h=((p[i+2]>>16)-1&511)+1;F.left=(w*h+1)/2;} if(op==2&&(c>>27&1))F.poly=1; i+=L; if(i>n){F.left+=i-n;i=n;} }
    if(st<n)submit(p+st,n-st); }
static struct{u32 b[4];int n;}W1;
void gpu_gp0n(const u32*p,int n){ scan(p,n); }
void gpu_gp0(u32 w){ /* port writes come one at a time: hold back image transfer headers so scan() sees them whole */
    if(!F.left&&!F.poly){ if(W1.n||w>>29==5||w>>29==6){W1.b[W1.n++]=w; if(W1.n==3){W1.n=0;scan(W1.b,3);} return;} }
    scan(&w,1); }
u32 gpu_read(void){ if(!D.rdact)return D.info; u32 v=0; for(int k=0;k<2;k++){ if(D.ri<D.rw*D.rh){v|=(u32)vram[((D.ry+D.ri/D.rw)&511)*1024+((D.rx+D.ri%D.rw)&1023)]<<(16*k);D.ri++;} } if(D.ri>=D.rw*D.rh)D.rdact=0; D.info=v; return v; }
void gpu_gp1(u32 w){ switch(w>>24&0x3f){ case 0:{D.dx=D.dy=0;D.mode=0;D.blank=1;D.dma=0;D.rdact=0;F.left=F.poly=0;W1.n=0;u32 z[]={0xe1000000,0xe2000000,0xe3000000,0xe4000000,0xe5000000,0xe6000000};submit(z,6);}break; case 1:W1.n=0;break; case 3:D.blank=w&1;break; case 4:D.dma=w&3;break; case 5:D.dx=w&1023;D.dy=w>>10&511;break; case 6:D.hx1=w&0xfff;D.hx2=w>>12&0xfff;break; case 7:D.vy1=w&1023;D.vy2=w>>10&1023;break; case 8:D.mode=w&0xff;break; case 0x10:if((w&15)==7)D.info=2;break; } }
u32 gpu_hdiv(void){static const u8 t[4]={10,8,5,4};return D.mode&0x40?7:t[D.mode&3];}
extern u32 vbl_count; static u64 last_vbl;
u32 gpu_stat(void){ u32 v=0x1c000000|D.blank<<23|(D.mode&0x3f)<<17|(D.mode&0x40)<<10|(u32)D.dma<<29; if(D.dma==2||D.dma==1)v|=1u<<25; if(D.rdact)v|=1u<<27;
    if(D.mode&0x20){ if(D.field)v|=0x80000000u; if(!D.field)v|=0x2000; }
    else{ u32 ln=(u32)((hw_now()-last_vbl)/(VBL_CYC/LINES)); if(ln&1)v|=0x80000000u; v|=0x2000; }
    cpu.cyc-=8; return v; }
void gpu_vblank(void){ last_vbl=hw_now(); D.field^=1; static const u16 ws[4]={256,320,512,640}; int w=D.mode&0x40?368:ws[D.mode&3]; int h=D.vy2-D.vy1; if(h<1)h=240; if(h>256)h=256; if((D.mode&0x24)==0x24)h*=2; present(D.dx|D.dy<<16,w|h<<16,(D.mode>>4&1)|(D.blank?2:0)); }
