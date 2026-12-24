/* PS1 bus: memory slow path, interrupts, timers, DMA, pad/card serial port */
#include "hw.h"
#include <stdarg.h>
Cpu cpu; u8 ram[RAM_SIZE+8]; u8 spad[0x400];
u32 i_stat,i_mask; int cpu_ie; u32 vbl_count; int g_verbose=0;
static struct {
    u64 now;            /* time at which the current budget ends */
    u64 when[EV_N]; u32 on;
    u32 dma_madr[7],dma_bcr[7],dma_chcr[7],dpcr,dicr;
    struct{u16 mode,target; u64 base; u8 fired;}t[3];
    u16 joy_ctrl,joy_mode,joy_baud; u8 joy_rx,joy_have,joy_irq; int joy_step,joy_dev; u16 joy_snap;
    u32 memctl[16]; u32 ramsz; int in_tick;
} H;
u64 hw_now(void){return H.now-(s64)cpu.cyc;}
static void resched(void){
    u64 n=hw_now(),b=n+20000; for(int i=0;i<EV_N;i++)if(H.on>>i&1&&H.when[i]<b)b=H.when[i];
    if(b<n)b=n; if((i_stat&i_mask)&&cpu_ie)b=n;
    H.now=b; cpu.cyc=(s32)(b-n);
}
void ev_set(int e,s32 in){H.when[e]=hw_now()+(in<1?1:in);H.on|=1u<<e;if(!H.in_tick)resched();}
void ev_off(int e){H.on&=~(1u<<e);} int ev_on(int e){return H.on>>e&1;}
void hw_skip(void){ if(cpu.cyc>0)cpu.cyc=0; }
void irq_raise(int n){i_stat|=1u<<n; if(!H.in_tick)resched();}
/* ---- timers */
static const int T_IRQ[3]={4,5,6};
static u32 t_div(int i,int*num){ /* returns cycles per tick as num/den */
    int src=H.t[i].mode>>8&3; *num=1;
    if(i==0&&(src&1)){*num=7;return gpu_hdiv()*11;}      /* dot clock */
    if(i==1&&(src&1)){return VBL_CYC/LINES;}
    if(i==2&&(src&2))return 8;
    return 1;
}
static u64 t_ticks(int i){int num;u32 d=t_div(i,&num);u64 e=hw_now()-H.t[i].base; if(i==0&&(H.t[i].mode>>8&1))return e*77/d; (void)num;return e/d;}
static u32 t_val(int i){
    if(i==2&&(H.t[2].mode&1)&&((H.t[2].mode>>1&3)==0||(H.t[2].mode>>1&3)==3))return 0;
    u64 k=t_ticks(i); u32 per=(H.t[i].mode&8)?(u32)H.t[i].target+1:0x10000; return (u32)(k%per)&0xffff;}
static void t_arm(int i){
    int e=EV_T0+i; ev_off(e); u16 m=H.t[i].mode; if(!(m&0x30))return;
    int num;u32 d=t_div(i,&num); u32 v=t_val(i); u32 per=(m&8)?(u32)H.t[i].target+1:0x10000; u32 goal=(m&0x10)?H.t[i].target:0xffff;
    if(goal>=per)goal=per-1; u32 left=(goal>v)?goal-v:goal+per-v;
    u64 cy=(i==0&&(m>>8&1))?(u64)left*d/77:(u64)left*d; if(cy>0x7fffffff)cy=0x7fffffff; ev_set(e,(s32)cy);
}
static void t_fire(int i){ u16 m=H.t[i].mode; if((m&0x40)||!H.t[i].fired){irq_raise(T_IRQ[i]);H.t[i].fired=1;} H.t[i].mode|=(m&0x10)?0x800:0x1000; if(m&0x40)t_arm(i);}
/* ---- DMA */
static void dma_irq(int ch){
    H.dma_chcr[ch]&=~0x11000000u;
    if((H.dicr>>(16+ch)&1)){ H.dicr|=1u<<(24+ch); if(H.dicr>>23&1){H.dicr|=0x80000000u;irq_raise(3);} }
}
static void dma_run(int ch){
    u32 ma=H.dma_madr[ch]&0x1ffffc, bcr=H.dma_bcr[ch], ctl=H.dma_chcr[ch]; int sync=ctl>>9&3; int from=ctl&1; int back=ctl&2;
    u32 n; if(sync==0){n=bcr&0xffff;if(!n)n=0x10000;}else{ u32 bs=bcr&0xffff,ba=bcr>>16; if(!ba)ba=0x10000; n=bs*ba; }
    if(ma+n*4>RAM_SIZE&&!back)n=(RAM_SIZE-ma)/4;
    u32*p=(u32*)(ram+ma); u32 cost=n+20;
    switch(ch){
    case 0: mdec_in(p,n); cost=n*2; break;
    case 1: if(mdec_out_avail()<(int)n){ev_set(EV_DMA1,20000);H.dma_chcr[1]|=0x40000000;return;} mdec_out(p,n); cost=n*4; break;
    case 2:
        if(sync==2){ u32 a=ma; int lim=0; u32 words=0;
            for(;;){ u32 h=*(u32*)(ram+(a&0x1ffffc)); u32 k=h>>24; if(k)gpu_gp0n((u32*)(ram+(a&0x1ffffc)+4),k); words+=k+1; if(h&0x800000)break; a=h&0xffffff; if(++lim>200000){lg("GPU list loop %08x",ma);break;} }
            H.dma_madr[2]=0xffffff; cost=words*3+500;
        }else if(from)gpu_gp0n(p,n);
        else for(u32 i=0;i<n;i++)p[i]=gpu_read();
        break;
    case 3: cd_dma(p,n); cost=n*4; break;
    case 4: if(from)spu_dma_wr(p,n); else spu_dma_rd(p,n); cost=n*4; break;
    case 6: { u32 a=ma; for(u32 i=0;i<n;i++){ *(u32*)(ram+(a&0x1ffffc))= i==n-1?0xffffff:((a-4)&0x1fffff); a-=4; } } break;
    }
    if(sync==1&&ch!=6)H.dma_bcr[ch]&=0xffff;
    ev_set(EV_DMA0+ch,cost);
}
static void dma_wr(int ch,int r,u32 v){
    if(r==0)H.dma_madr[ch]=v&0xffffff; else if(r==1)H.dma_bcr[ch]=v;
    else if(r==2){ if(ch==6)v=(v&0x51000000)|2; H.dma_chcr[ch]=v; if((v&0x01000000)&&(H.dpcr>>(ch*4+3)&1)&&((v>>9&3)||(v&0x10000000)))dma_run(ch); else if(!(v&0x01000000))ev_off(EV_DMA0+ch); }
}
/* ---- SIO0: digital pads */
static void sio_tx(u8 v){
    int slot=H.joy_ctrl>>13&1; u8 rx=0xff; int ack=0;
    if(!(H.joy_ctrl&2)){H.joy_rx=0xff;H.joy_have=1;return;}
    if(H.joy_step==0){ H.joy_dev=(v==1&&pad_present[slot])?1:0; ack=H.joy_dev; }
    else if(H.joy_dev)switch(H.joy_step){
        case 1: rx=0x41; ack=v==0x42; H.joy_snap=pad_btn[slot]; break;
        case 2: rx=0x5a; ack=1; break;
        case 3: rx=H.joy_snap&0xff; ack=1; break;
        case 4: rx=H.joy_snap>>8; ack=0; break; }
    H.joy_step=ack?H.joy_step+1:99;
    H.joy_rx=rx;H.joy_have=1; if(ack)ev_set(EV_SIO,500);
}
static u32 io_rd(u32 a){
    if(a>=0x1f801c00&&a<0x1f801e00)return spu_rd(a);
    if(a>=0x1f801080&&a<0x1f8010f0){int ch=a>>4&7,r=a>>2&3; return r==0?H.dma_madr[ch]:r==1?H.dma_bcr[ch]:r==2?H.dma_chcr[ch]&~0x40000000u:0;}
    if(a>=0x1f801100&&a<0x1f801130){int i=a>>4&3; switch(a>>2&3){case 0:return t_val(i);case 1:{u16 m=H.t[i].mode;
        if(t_ticks(i)>H.t[i].target)m|=0x800; if(t_ticks(i)>0xffff)m|=0x1000; H.t[i].mode&=~0x1800;return m|0x400;}case 2:return H.t[i].target;}return 0;}
    switch(a&~3u){
    case 0x1f801070:return i_stat; case 0x1f801074:return i_mask;
    case 0x1f8010f0:return H.dpcr; case 0x1f8010f4:return H.dicr;
    case 0x1f801810:return gpu_read(); case 0x1f801814:return gpu_stat();
    case 0x1f801820:return mdec_rd(0); case 0x1f801824:return mdec_rd(1);
    case 0x1f801040:{u8 r=H.joy_have?H.joy_rx:0xff;H.joy_have=0;return r;}
    case 0x1f801044:return 5|(H.joy_have?2:0)|(H.joy_irq?0x200:0);
    case 0x1f801048:return H.joy_mode|(u32)H.joy_ctrl<<16; case 0x1f80104c:return (u32)H.joy_baud<<16;
    case 0x1f801054:return 5; case 0x1f801060:return H.ramsz; }
    if(a>=0x1f801000&&a<0x1f801040)return H.memctl[(a>>2)&15];
    return 0;
}
u32 mem_rd(u32 a,int sz){
    a&=0x1fffffff;
    if(a>=0x1f800000&&a<0x1f800400){u8*p=spad+(a&0x3ff);return sz==4?*(u32*)p:sz==2?*(u16*)p:*p;}
    if(a>=0x1f801800&&a<0x1f801804)return cd_rd(a&3);
    if(a>=0x1f801c00&&a<0x1f801e00&&sz==4)return io_rd(a)|io_rd(a+2)<<16;
    if(a>=0x1f801c00&&a<0x1f801e00)return io_rd(a&~1u)>>((a&1)*8);
    if(a>=0x1f801000&&a<0x1f802000){u32 v=io_rd(a&~3u)>>((a&3)*8);return sz==4?v:sz==2?v&0xffff:v&0xff;}
    if(a>=0x1fc00000)return 0;
    static int nw; if(getenv("DB"))psx_die("bad read %08x ra %08x",a,cpu.r[31]); if(nw++<40)lg("bad read%d %08x pc~%08x ra %08x",sz,a,cpu.pc,cpu.r[31]); return 0;
}
void mem_wr(u32 a,u32 v,int sz){
    a&=0x1fffffff;
    if(a>=0x1f800000&&a<0x1f800400){u8*p=spad+(a&0x3ff);if(sz==4)*(u32*)p=v;else if(sz==2)*(u16*)p=v;else*p=v;return;}
    if(a>=0x1f801800&&a<0x1f801804){cd_wr(a&3,v);return;}
    if(a>=0x1f801c00&&a<0x1f801e00){spu_wr(a&~1u,v);if(sz==4)spu_wr(a+2,v>>16);return;}
    if(a>=0x1f801080&&a<0x1f8010f0){int ch=a>>4&7,r=a>>2&3; if(sz!=4){u32 o=r==0?H.dma_madr[ch]:r==1?H.dma_bcr[ch]:H.dma_chcr[ch];int s=(a&3)*8;u32 mk=(sz==2?0xffffu:0xffu)<<s;v=(o&~mk)|(v<<s&mk);}dma_wr(ch,r,v);return;}
    if(a>=0x1f801100&&a<0x1f801130){int i=a>>4&3; switch(a>>2&3){
        case 0:{int num;u32 d=t_div(i,&num);H.t[i].base=hw_now()-((i==0&&(H.t[0].mode>>8&1))?(u64)(v&0xffff)*d/77:(u64)(v&0xffff)*d);}break;
        case 1:H.t[i].mode=v&0x3ff;H.t[i].base=hw_now();H.t[i].fired=0;break; case 2:H.t[i].target=v;break;}
        t_arm(i);return;}
    switch(a){
    case 0x1f801070:i_stat&=v;return; case 0x1f801072:return;
    case 0x1f801074:i_mask=v&0x7ff;resched();return; case 0x1f801076:return;
    case 0x1f8010f0:H.dpcr=v;return;
    case 0x1f8010f4:case 0x1f8010f5:case 0x1f8010f6:case 0x1f8010f7:{
        int s=(a&3)*8; u32 mk=(sz==4?0xffffffffu:sz==2?0xffffu:0xffu)<<s; v<<=s;
        u32 keep=H.dicr&0xff000000u; u32 cfg=((H.dicr&~mk)|(v&mk))&0x00ff803fu; keep&=~(v&mk&0x7f000000u); H.dicr=cfg|(keep&0x7f000000u);
        if((H.dicr>>15&1)||((H.dicr>>23&1)&&(H.dicr>>24&0x7f&(H.dicr>>16))))H.dicr|=0x80000000u; return;}
    case 0x1f801810:gpu_gp0(v);return; case 0x1f801814:gpu_gp1(v);return;
    case 0x1f801820:mdec_wr(0,v);return; case 0x1f801824:mdec_wr(1,v);return;
    case 0x1f801040:sio_tx(v);return; case 0x1f801048:H.joy_mode=v;return;
    case 0x1f80104a:H.joy_ctrl=v;if(v&0x10)H.joy_irq=0;if(v&0x40){H.joy_ctrl=0;H.joy_step=0;}if(!(v&2))H.joy_step=0;return;
    case 0x1f80104e:H.joy_baud=v;return; case 0x1f801060:H.ramsz=v;return; }
    if(a>=0x1f801000&&a<0x1f801040){H.memctl[(a>>2)&15]=v;return;}
    if(a>=0x1f801050&&a<0x1f801060)return; if(a>=0x1f802000&&a<0x1f803000)return; if(a>=0x1ffe0000)return;
    static int nw; if(nw++<40)lg("bad write%d %08x=%08x pc~%08x ra %08x",sz,a,v,cpu.pc,cpu.r[31]);
}
static void ev_fire(int e){
    switch(e){
    case EV_VBL: ev_set(EV_VBL,VBL_CYC-0); vbl_count++; gpu_vblank(); irq_raise(0); game_yield(); break;
    case EV_T0:case EV_T1:case EV_T2:t_fire(e-EV_T0);break;
    case EV_CDCMD:cd_ev_cmd();break; case EV_CDIRQ:cd_ev_irq();break; case EV_CDSEC:cd_ev_sec();break;
    case EV_SIO:H.joy_irq=1;irq_raise(7);break;
    case EV_DMA0:case EV_DMA2:case EV_DMA3:case EV_DMA4:case EV_DMA5:case EV_DMA6:dma_irq(e-EV_DMA0);break;
    case EV_DMA1:if(H.dma_chcr[1]&0x40000000){H.dma_chcr[1]&=~0x40000000u;dma_run(1);}else dma_irq(1);break;
    case EV_KEV:kernel_kev();break;
    }
}
void hw_tick(u32 pc){
    cpu.pc=pc;
    /* fire everything that is due, in time order */
    H.in_tick++;
    for(;;){ u64 n=hw_now(); int b=-1; for(int i=0;i<EV_N;i++)if(H.on>>i&1&&H.when[i]<=n&&(b<0||H.when[i]<H.when[b]))b=i; if(b<0)break;
        u64 w=H.when[b]; H.on&=~(1u<<b); ev_fire(b); if(b==EV_VBL)H.when[EV_VBL]=w+VBL_CYC; }
    H.in_tick--;
    resched();
    if(cpu_ie&&(i_stat&i_mask)){irq_deliver();resched();}
}
void hw_reset(void){ memset(&H,0,sizeof H); memset(&cpu,0,sizeof cpu); i_stat=i_mask=0; H.dpcr=0x07654321; H.ramsz=0xb88; H.on=1u<<EV_VBL; H.when[EV_VBL]=VBL_CYC; resched(); gpu_reset();spu_reset();cd_reset();mdec_reset(); }
void hw_state(void**p,u32*n){*p=&H;*n=sizeof H;}
