/* PS1 geometry unit (COP2) */
#include "hw.h"
typedef struct{ s16 v[3][3]; u32 rgbc; u16 otz; s32 ir[4]; s16 sx[4],sy[4]; u16 sz[4]; u32 rgb[3]; u32 res1; s32 mac[4]; s32 lzcs;
 s16 rot[3][3]; s32 tr[3]; s16 lig[3][3]; s32 bk[3]; s16 col[3][3]; s32 fc[3]; s32 ofx,ofy; u16 h; s16 dqa; s32 dqb; s16 zsf3,zsf4; u32 flag; } Gte;
static Gte G;
void gte_state(void**p,u32*n){*p=&G;*n=sizeof G;}
#define FL(b) (G.flag|=1u<<(b))
static u8 unr[257]; static int unr_ok;
static void mkunr(void){for(int i=0;i<257;i++){int v=(0x40000/(i+0x100)+1)/2-0x101;unr[i]=v<0?0:v;}unr_ok=1;}
static inline s32 lim_ir(int i,s32 v,int lm){s32 lo=lm?0:-0x8000; if(v<lo){FL(25-i);return lo;} if(v>0x7fff){FL(25-i);return 0x7fff;} return v;}
static inline s64 ck44(int i,s64 v){ if(v>0x7ffffffffffLL)FL(31-i);else if(v<-0x80000000000LL)FL(28-i); return (s64)((u64)v<<20)>>20; }
static inline void set_mac(int i,s64 v,int sf){G.mac[i]=(s32)(v>>sf);}
static inline u32 lim_c(int i,s32 v){if(v<0){FL(21-i);return 0;}if(v>255){FL(21-i);return 255;}return v;}
static inline void push_rgb(void){u32 r=lim_c(0,G.mac[1]>>4),g=lim_c(1,G.mac[2]>>4),b=lim_c(2,G.mac[3]>>4);G.rgb[0]=G.rgb[1];G.rgb[1]=G.rgb[2];G.rgb[2]=r|g<<8|b<<16|(G.rgbc&0xff000000u);}
static inline u16 lim_z(s32 v){if(v<0){FL(18);return 0;}if(v>0xffff){FL(18);return 0xffff;}return v;}
static inline s16 lim_xy(int y,s32 v){if(v<-0x400){FL(14-y);return -0x400;}if(v>0x3ff){FL(14-y);return 0x3ff;}return v;}
static inline s32 f0(s64 v){ if(v>0x7fffffffLL)FL(16);else if(v<-0x80000000LL)FL(15); return (s32)v; }
static u32 divide(u32 h,u32 sz){
    if(h>=sz*2){FL(17);return 0x1ffff;}
    int z=__builtin_clz(sz)-16; u32 n=h<<z,d=sz<<z; u32 u=unr[(d-0x7fc0)>>7]+0x101; d=(0x2000080-(d*u))>>8; d=(0x80+(d*u))>>8; u32 q=(u32)(((u64)n*d+0x8000)>>16); return q>0x1ffff?0x1ffff:q; }
static void rtp(int i,int sf,int lm,int last){
    const s16*v=G.v[i]; s64 m[3];
    for(int k=0;k<3;k++){ s64 t=ck44(k+1,((s64)G.tr[k]<<12)+(s64)G.rot[k][0]*v[0]); t=ck44(k+1,t+(s64)G.rot[k][1]*v[1]); m[k]=ck44(k+1,t+(s64)G.rot[k][2]*v[2]); }
    G.mac[1]=(s32)(m[0]>>sf);G.mac[2]=(s32)(m[1]>>sf);G.mac[3]=(s32)(m[2]>>sf);
    G.ir[1]=lim_ir(1,G.mac[1],lm);G.ir[2]=lim_ir(2,G.mac[2],lm);
    { s32 z=(s32)(m[2]>>12); if(z<-0x8000||z>0x7fff)FL(22); s32 lo=lm?0:-0x8000; G.ir[3]=G.mac[3]<lo?lo:G.mac[3]>0x7fff?0x7fff:G.mac[3];
      G.sz[0]=G.sz[1];G.sz[1]=G.sz[2];G.sz[2]=G.sz[3];G.sz[3]=lim_z(z); }
    s32 q=(s32)divide(G.h,G.sz[3]);
    s32 x=f0((s64)q*G.ir[1]+G.ofx)>>16, y=f0((s64)q*G.ir[2]+G.ofy)>>16;
    G.sx[0]=G.sx[1];G.sx[1]=G.sx[2];G.sx[2]=lim_xy(0,x); G.sy[0]=G.sy[1];G.sy[1]=G.sy[2];G.sy[2]=lim_xy(1,y);
    if(last){ s64 d=(s64)q*G.dqa+G.dqb; G.mac[0]=f0(d); s32 p=(s32)(d>>12); if(p<0){FL(12);p=0;}else if(p>0x1000){FL(12);p=0x1000;} G.ir[0]=p; }
}
static void mulmv(const s16 m[3][3],s32 x,s32 y,s32 z,const s32*t,int sf,int lm){
    s64 r[3]; for(int k=0;k<3;k++){ s64 a=t?((s64)t[k]<<12):0; a=ck44(k+1,a+(s64)m[k][0]*x);a=ck44(k+1,a+(s64)m[k][1]*y);r[k]=ck44(k+1,a+(s64)m[k][2]*z);} 
    for(int k=0;k<3;k++){G.mac[k+1]=(s32)(r[k]>>sf);G.ir[k+1]=lim_ir(k+1,G.mac[k+1],lm);} }
static void interp(s64 r,s64 g,s64 b,int sf,int lm){ /* mac + (fc-mac)*ir0 */
    s64 in[3]={r,g,b}; for(int k=0;k<3;k++){ s64 d=ck44(k+1,((s64)G.fc[k]<<12)-in[k]); s32 t=lim_ir(k+1,(s32)(d>>sf),0); set_mac(k+1,ck44(k+1,(s64)t*G.ir[0]+in[k]),sf); }
    for(int k=1;k<4;k++)G.ir[k]=lim_ir(k,G.mac[k],lm); }
static void nc(int i,int kind,int sf,int lm){ /* kind 0 NC,1 NCC,2 NCD */
    mulmv((const s16(*)[3])G.lig,G.v[i][0],G.v[i][1],G.v[i][2],0,sf,lm);
    mulmv((const s16(*)[3])G.col,G.ir[1],G.ir[2],G.ir[3],G.bk,sf,lm);
    if(kind){ s64 r=(s64)((G.rgbc&255)*G.ir[1])<<4,g=(s64)((s32)(G.rgbc>>8&255)*G.ir[2])<<4,b=(s64)((s32)(G.rgbc>>16&255)*G.ir[3])<<4;
        r=(s64)((s32)(G.rgbc&255)*G.ir[1])*16;
        if(kind==2)interp(r,g,b,sf,lm); else{set_mac(1,r,sf);set_mac(2,g,sf);set_mac(3,b,sf);for(int k=1;k<4;k++)G.ir[k]=lim_ir(k,G.mac[k],lm);} }
    push_rgb(); }
static void dpc(u32 c,int sf,int lm){ interp((s64)(c&255)<<16,(s64)(c>>8&255)<<16,(s64)(c>>16&255)<<16,sf,lm); push_rgb(); }
static void mac123lim(int lm){for(int k=1;k<4;k++)G.ir[k]=lim_ir(k,G.mac[k],lm);}
u32 gte_cnt[64]; int gte_dbg;
void gte_cmd(u32 op){
    gte_cnt[op&63]++; if(gte_dbg&&((op&63)==0x13||(op&63)==0x16||(op&63)==0x1b||(op&63)==0x3f||(op&63)==0x14||(op&63)==0x1c)&&gte_dbg-->0)lg("gte %02x rgb %08x n %d %d %d lig %d %d %d/%d %d %d/%d %d %d col %d %d %d/%d %d %d/%d %d %d bk %d %d %d fc %d %d %d ir0 %d",op&63,G.rgbc,G.v[0][0],G.v[0][1],G.v[0][2],G.lig[0][0],G.lig[0][1],G.lig[0][2],G.lig[1][0],G.lig[1][1],G.lig[1][2],G.lig[2][0],G.lig[2][1],G.lig[2][2],G.col[0][0],G.col[0][1],G.col[0][2],G.col[1][0],G.col[1][1],G.col[1][2],G.col[2][0],G.col[2][1],G.col[2][2],G.bk[0],G.bk[1],G.bk[2],G.fc[0],G.fc[1],G.fc[2],G.ir[0]);
    if(!unr_ok)mkunr(); G.flag=0; int sf=(op>>19&1)?12:0,lm=op>>10&1;
    switch(op&63){
    case 0x01:rtp(0,sf,lm,1);break;
    case 0x30:rtp(0,sf,lm,0);rtp(1,sf,lm,0);rtp(2,sf,lm,1);break;
    case 0x06:G.mac[0]=f0((s64)G.sx[0]*G.sy[1]+(s64)G.sx[1]*G.sy[2]+(s64)G.sx[2]*G.sy[0]-(s64)G.sx[0]*G.sy[2]-(s64)G.sx[1]*G.sy[0]-(s64)G.sx[2]*G.sy[1]);break;
    case 0x0c:{s32 a=G.rot[0][0],b=G.rot[1][1],d=G.rot[2][2],i1=G.ir[1],i2=G.ir[2],i3=G.ir[3];set_mac(1,(s64)i3*b-(s64)i2*d,sf);set_mac(2,(s64)i1*d-(s64)i3*a,sf);set_mac(3,(s64)i2*a-(s64)i1*b,sf);mac123lim(lm);}break;
    case 0x10:dpc(G.rgbc,sf,lm);break;
    case 0x2a:for(int i=0;i<3;i++)dpc(G.rgb[0],sf,lm);break;
    case 0x11:interp((s64)G.ir[1]<<12,(s64)G.ir[2]<<12,(s64)G.ir[3]<<12,sf,lm);push_rgb();break;
    case 0x29:interp((s64)((s32)(G.rgbc&255)*G.ir[1])*16,(s64)((s32)(G.rgbc>>8&255)*G.ir[2])*16,(s64)((s32)(G.rgbc>>16&255)*G.ir[3])*16,sf,lm);push_rgb();break;
    case 0x12:{ int mx=op>>17&3,vi=op>>15&3,cv=op>>13&3; static s16 bad[3][3]; const s16(*m)[3]=mx==0?(const s16(*)[3])G.rot:mx==1?(const s16(*)[3])G.lig:mx==2?(const s16(*)[3])G.col:(const s16(*)[3])bad;
        s32 x,y,z; if(vi<3){x=G.v[vi][0];y=G.v[vi][1];z=G.v[vi][2];}else{x=G.ir[1];y=G.ir[2];z=G.ir[3];}
        if(cv==2){ for(int k=0;k<3;k++){ lim_ir(k+1,(s32)(((s64)G.fc[k]*4096+(s64)m[k][0]*x)>>sf),0); set_mac(k+1,ck44(k+1,(s64)m[k][1]*y+(s64)m[k][2]*z),sf);} mac123lim(lm); }
        else mulmv(m,x,y,z,cv==0?G.tr:cv==1?G.bk:0,sf,lm); }break;
    case 0x13:nc(0,2,sf,lm);break; case 0x16:for(int i=0;i<3;i++)nc(i,2,sf,lm);break;
    case 0x1b:nc(0,1,sf,lm);break; case 0x3f:for(int i=0;i<3;i++)nc(i,1,sf,lm);break;
    case 0x1e:nc(0,0,sf,lm);break; case 0x20:for(int i=0;i<3;i++)nc(i,0,sf,lm);break;
    case 0x1c:case 0x14: mulmv((const s16(*)[3])G.col,G.ir[1],G.ir[2],G.ir[3],G.bk,sf,lm);{ s64 r=(s64)((s32)(G.rgbc&255)*G.ir[1])*16,g=(s64)((s32)(G.rgbc>>8&255)*G.ir[2])*16,b=(s64)((s32)(G.rgbc>>16&255)*G.ir[3])*16;
        if((op&63)==0x14)interp(r,g,b,sf,lm);else{set_mac(1,r,sf);set_mac(2,g,sf);set_mac(3,b,sf);mac123lim(lm);} }push_rgb();break;
    case 0x28:for(int k=1;k<4;k++)G.mac[k]=(s32)(((s64)G.ir[k]*G.ir[k])>>sf);mac123lim(lm);break;
    case 0x2d:{s64 v=(s64)G.zsf3*((u32)G.sz[1]+G.sz[2]+G.sz[3]);G.mac[0]=f0(v);G.otz=lim_z((s32)(v>>12));}break;
    case 0x2e:{s64 v=(s64)G.zsf4*((u32)G.sz[0]+G.sz[1]+G.sz[2]+G.sz[3]);G.mac[0]=f0(v);G.otz=lim_z((s32)(v>>12));}break;
    case 0x3d:for(int k=1;k<4;k++)set_mac(k,(s64)G.ir[0]*G.ir[k],sf);mac123lim(lm);push_rgb();break;
    case 0x3e:for(int k=1;k<4;k++)G.mac[k]=(s32)(ck44(k,((s64)G.mac[k]<<sf)+(s64)G.ir[0]*G.ir[k])>>sf);mac123lim(lm);push_rgb();break;
    default:lg("gte op %08x",op);
    }
    if(G.flag&0x7f87e000)G.flag|=0x80000000u;
}
#define P(a,b) ((u32)(u16)(a)|(u32)(b)<<16)
u32 gte_rd(int r){ switch(r){
    case 0:return P(G.v[0][0],G.v[0][1]);case 1:return (s32)G.v[0][2];case 2:return P(G.v[1][0],G.v[1][1]);case 3:return (s32)G.v[1][2];case 4:return P(G.v[2][0],G.v[2][1]);case 5:return (s32)G.v[2][2];
    case 6:return G.rgbc;case 7:return G.otz;case 8:case 9:case 10:case 11:return (u32)(s32)(s16)G.ir[r-8];
    case 12:case 13:case 14:return P(G.sx[r-12],G.sy[r-12]);case 15:return P(G.sx[2],G.sy[2]);
    case 16:case 17:case 18:case 19:return G.sz[r-16];case 20:case 21:case 22:return G.rgb[r-20];case 23:return G.res1;
    case 24:case 25:case 26:case 27:return G.mac[r-24];
    case 28:case 29:{u32 v=0;for(int k=0;k<3;k++){s32 q=G.ir[k+1]>>7;q=q<0?0:q>31?31:q;v|=q<<(5*k);}return v;}
    case 30:return G.lzcs;case 31:{u32 v=G.lzcs;if(v&0x80000000u)v=~v;return v?__builtin_clz(v):32;} } return 0; }
void gte_wd(int r,u32 v){ switch(r){
    case 0:case 2:case 4:G.v[r/2][0]=v;G.v[r/2][1]=v>>16;break;case 1:case 3:case 5:G.v[r/2][2]=v;break;
    case 6:G.rgbc=v;break;case 7:G.otz=v;break;case 8:case 9:case 10:case 11:G.ir[r-8]=(s16)v;break;
    case 12:case 13:case 14:G.sx[r-12]=v;G.sy[r-12]=v>>16;break;
    case 15:G.sx[0]=G.sx[1];G.sy[0]=G.sy[1];G.sx[1]=G.sx[2];G.sy[1]=G.sy[2];G.sx[2]=v;G.sy[2]=v>>16;break;
    case 16:case 17:case 18:case 19:G.sz[r-16]=v;break;case 20:case 21:case 22:G.rgb[r-20]=v;break;case 23:G.res1=v;break;
    case 24:case 25:case 26:case 27:G.mac[r-24]=v;break;case 28:for(int k=0;k<3;k++)G.ir[k+1]=(v>>(5*k)&31)<<7;break;case 30:G.lzcs=v;break; } }
static u32 mrd(s16 m[3][3],int r){ if(r==4)return (s32)m[2][2]; s16*p=&m[0][0]; return P(p[r*2],p[r*2+1]); }
static void mwr(s16 m[3][3],int r,u32 v){ s16*p=&m[0][0]; p[r*2]=v; if(r<4)p[r*2+1]=v>>16; }
u32 gte_rc(int r){ if(r<5)return mrd(G.rot,r); if(r<8)return G.tr[r-5]; if(r<13)return mrd(G.lig,r-8); if(r<16)return G.bk[r-13]; if(r<21)return mrd(G.col,r-16); if(r<24)return G.fc[r-21];
    switch(r){case 24:return G.ofx;case 25:return G.ofy;case 26:return (s32)(s16)G.h;case 27:return (s32)G.dqa;case 28:return G.dqb;case 29:return (s32)G.zsf3;case 30:return (s32)G.zsf4;}return G.flag; }
void gte_wc(int r,u32 v){ if(r<5)mwr(G.rot,r,v);else if(r<8)G.tr[r-5]=v;else if(r<13)mwr(G.lig,r-8,v);else if(r<16)G.bk[r-13]=v;else if(r<21)mwr(G.col,r-16,v);else if(r<24)G.fc[r-21]=v;
    else switch(r){case 24:G.ofx=v;break;case 25:G.ofy=v;break;case 26:G.h=v;break;case 27:G.dqa=v;break;case 28:G.dqb=v;break;case 29:G.zsf3=v;break;case 30:G.zsf4=v;break;case 31:G.flag=(v&0x7ffff000)|((v&0x7f87e000)?0x80000000u:0);} }
int gte_cond(void){return 1;}
