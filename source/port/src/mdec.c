/* Motion decoder, used by the movies */
#include "hw.h"
static struct{ u8 qy[64],quv[64]; s16 idct[64]; u32 cmd; int left; int mode; u16 in[0x20000]; int in_n; u32 out[0x18000]; int on,op; int depth,sgn,b15; }M;
void mdec_state(void**p,u32*n){*p=&M;*n=sizeof M;}
static const u8 zz[64]={0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};
void mdec_reset(void){memset(&M,0,sizeof M);}
static inline s32 cl(s32 v,s32 a,s32 b){return v<a?a:v>b?b:v;}
/* integer IDCT (AAN style 8-point, 13-bit constants) */
#define C1 8035
#define C2 7568
#define C3 6811
#define C4 5793
#define C5 4551
#define C6 3135
#define C7 1598
static inline void idct1(s32*p,int s,int sh){
    s32 a=p[0],b=p[s],c=p[2*s],d=p[3*s],e=p[4*s],f=p[5*s],g=p[6*s],h=p[7*s]; s32 r=1<<(sh-1);
    if(!(b|c|d|e|f|g|h)){s32 v=(a*C4+r)>>sh;for(int i=0;i<8;i++)p[i*s]=v;return;}
    s32 t0=(a+e)*C4+r,t1=(a-e)*C4+r,t2=c*C2+g*C6,t3=c*C6-g*C2; s32 e0=t0+t2,e3=t0-t2,e1=t1+t3,e2=t1-t3;
    s32 o0=b*C1+d*C3+f*C5+h*C7,o1=b*C3-d*C7-f*C1-h*C5,o2=b*C5-d*C1+f*C7+h*C3,o3=b*C7-d*C5+f*C3-h*C1;
    p[0]=(e0+o0)>>sh;p[7*s]=(e0-o0)>>sh;p[s]=(e1+o1)>>sh;p[6*s]=(e1-o1)>>sh;p[2*s]=(e2+o2)>>sh;p[5*s]=(e2-o2)>>sh;p[3*s]=(e3+o3)>>sh;p[4*s]=(e3-o3)>>sh; }
static int block(int*pos,s16*o,const u8*qt){
    s32 b[64]; memset(b,0,sizeof b); int p=*pos,n=M.in_n;
    while(p<n&&M.in[p]==0xfe00)p++; if(p>=n)return 0;
    u16 w=M.in[p++]; int qs=w>>10; s32 dc=(s32)((s16)(w<<6))>>6; int k=0; s32 v=qs?dc*qt[0]:dc*2;
    for(;;){ v=cl(v,-1024,1023); b[qs?zz[k]:k]=v; if(p>=n)break; w=M.in[p++]; k+=(w>>10)+1; if(k>63)break; s32 l=(s32)((s16)(w<<6))>>6; v=qs?(l*qt[k]*qs+4)>>3:l*2; }
    *pos=p;
    for(int i=0;i<8;i++)idct1(b+i,8,11); for(int i=0;i<8;i++)idct1(b+i*8,1,17);
    for(int i=0;i<64;i++)o[i]=cl(b[i],-128,127); return 1; }
static void decode(void){
    int pos=0; s16 cr[64],cb[64],y[4][64]; M.on=0;M.op=0; int col=M.depth>=2;
    for(;;){
        if(!col){ if(!block(&pos,y[0],M.qy))break; if(M.on+16>0x18000)break; u8*o=(u8*)&M.out[M.on]; if(M.depth==1){for(int i=0;i<64;i++)o[i]=y[0][i]+(M.sgn?0:128);M.on+=16;}else{for(int i=0;i<32;i++)o[i]=((y[0][i*2]+128)>>4)|((y[0][i*2+1]+128)>>4<<4);M.on+=8;} continue; }
        if(!block(&pos,cr,M.quv))break; if(!block(&pos,cb,M.quv))break; int ok=1; for(int i=0;i<4&&ok;i++)ok=block(&pos,y[i],M.qy); if(!ok)break;
        if(M.on+192>0x18000)break; u8*o8=(u8*)&M.out[M.on]; u16*o16=(u16*)o8; int off=M.sgn?0:128;
        for(int j=0;j<16;j++)for(int i=0;i<16;i++){ int ci=(j>>1)*8+(i>>1); s32 R=cr[ci],B=cb[ci]; s32 G=(-(88*B)-(183*R))>>8; R=(359*R)>>8;B=(454*B)>>8; s32 Y=y[(j>>3)*2+(i>>3)][(j&7)*8+(i&7)];
            s32 r=cl(Y+R,-128,127)+off,g=cl(Y+G,-128,127)+off,b=cl(Y+B,-128,127)+off;
            if(M.depth==3)*o16++=((r&255)>>3)|((g&255)>>3)<<5|((b&255)>>3)<<10|M.b15<<15; else{*o8++=r;*o8++=g;*o8++=b;} }
        M.on+=M.depth==3?128:192; }
}
static void word(u32 w){
    if(!M.left){ M.cmd=w; M.in_n=0; switch(w>>29){case 1:M.mode=1;M.depth=w>>27&3;M.sgn=w>>26&1;M.b15=w>>25&1;M.left=w&0xffff;break;case 2:M.mode=2;M.left=(w&1)?32:16;break;case 3:M.mode=3;M.left=32;break;default:M.mode=0;} return; }
    if(M.in_n<0x1fffe){M.in[M.in_n++]=w;M.in[M.in_n++]=w>>16;}
    if(--M.left==0){ if(M.mode==1)decode(); else if(M.mode==2){memcpy(M.qy,M.in,64);if(M.cmd&1)memcpy(M.quv,(u8*)M.in+64,64);} else if(M.mode==3)memcpy(M.idct,M.in,128); M.mode=0; }
}
void mdec_in(const u32*p,int n){for(int i=0;i<n;i++)word(p[i]);}
void mdec_out(u32*p,int n){for(int i=0;i<n;i++)p[i]=M.op<M.on?M.out[M.op++]:0;}
int mdec_out_avail(void){return M.on-M.op;}
void mdec_wr(int r,u32 v){ if(r==0)word(v); else if(v&0x80000000u){M.left=0;M.mode=0;M.on=M.op=0;} }
u32 mdec_rd(int r){ if(r==0){u32 v;mdec_out(&v,1);return v;} return (M.op>=M.on?0x80000000u:0)|(M.left?0x20000000u:0)|0x18000000u|(u32)M.depth<<25|(u32)M.sgn<<24|(u32)M.b15<<23|((M.left-1)&0xffff); }
