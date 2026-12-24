/* CD-ROM controller: reads sectors straight from the user's disc image */
#include "hw.h"
#define SEC_CYC (CPU_HZ/75)
u8 cd_atv[4]={0x80,0,0x80,0}; int cd_mute;
typedef struct{u8 irq,n,b[16];}Rsp;
static struct{ u8 idx,ie,iflag; u8 par[16];int np; u8 resp[16];int rn,rp; Rsp q[8];int qn; u8 stat,mode,ffile,fchan; int loc,pos,seek; int reading,playing; u8 cmd;int busy;
 u8 sec[2352]; u8 fifo[2352]; int fp,fn; int have; int cur_lba; u8 atv[4]; } C;
void cd_state(void**p,u32*n){*p=&C;*n=sizeof C;}
extern int disc_sectors;
static int b2i(u8 b){return (b>>4)*10+(b&15);} static u8 i2b(int i){return i/10<<4|i%10;}
void cd_reset(void){memset(&C,0,sizeof C);C.stat=2;C.mode=0;C.ie=0x1f;}
static void deliver(void){ if(C.iflag||!C.qn)return; if(g_verbose>2)lg("cd int%d ie %x im %x",C.q[0].irq,C.ie,i_mask); Rsp*r=&C.q[0]; memcpy(C.resp,r->b,16);C.rn=r->n;C.rp=0;C.iflag=r->irq; if(r->irq==1)C.have=1; C.qn--; memmove(&C.q[0],&C.q[1],sizeof(Rsp)*C.qn); if(C.ie&C.iflag)irq_raise(2); }
void cd_ev_irq(void){deliver();}
static void push(int irq,const u8*b,int n){ if(C.qn>=8){lg("cd q full");return;} Rsp*r=&C.q[C.qn++]; r->irq=irq;r->n=n;memcpy(r->b,b,n); if(!C.iflag&&!ev_on(EV_CDIRQ))deliver(); }
static void ack3(void){push(3,&C.stat,1);}
static struct{int irq;u8 b[8];int n;}sec_;     /* second response */
static void later(int irq,const u8*b,int n){sec_.irq=irq;memcpy(sec_.b,b,n);sec_.n=n;}
static int secpending;
static void startread(void){ if(C.seek>=0){C.pos=C.seek;C.seek=-1;} C.reading=1;C.stat=(C.stat&~0xe0)|0x22; for(int i=0;i<C.qn;)if(C.q[i].irq==1){C.qn--;memmove(&C.q[i],&C.q[i+1],sizeof(Rsp)*(C.qn-i));}else i++; ev_set(EV_CDSEC,(C.mode&0x80?SEC_CYC/2:SEC_CYC)*2); }
void cd_ev_cmd(void){
    if(secpending){secpending=0; if(sec_.irq==2&&(sec_.b[0]&0x40)){sec_.b[0]&=~0x40;C.stat&=~0x40;} push(sec_.irq,sec_.b,sec_.n);C.busy=0;return;}
    u8 b[16]; C.busy=0; int second=0; u8 e;
    if(g_verbose>1)lg("cd cmd %02x np %d %02x %02x %02x",C.cmd,C.np,C.par[0],C.par[1],C.par[2]);
    switch(C.cmd){
    case 0x01:ack3();break;
    case 0x02:C.loc=(b2i(C.par[0])*60+b2i(C.par[1]))*75+b2i(C.par[2])-150;C.seek=C.loc;ack3();break;
    case 0x03:ack3();break;
    case 0x06:case 0x1b:startread();ack3();break;
    case 0x08:C.reading=0;ev_off(EV_CDSEC);ack3();C.stat=0;second=100000;later(2,&C.stat,1);break;
    case 0x07:ack3();C.stat|=2;second=100000;later(2,&C.stat,1);break;
    case 0x09:ack3();C.reading=0;ev_off(EV_CDSEC);C.stat&=~0xe0;second=(C.mode&0x80)?500000:1000000;later(2,&C.stat,1);break;
    case 0x0a:ack3();C.reading=0;ev_off(EV_CDSEC);C.mode=0x20;C.stat=2;second=400000;later(2,&C.stat,1);break;
    case 0x0b:cd_mute=1;ack3();break;case 0x0c:cd_mute=0;ack3();break;
    case 0x0d:C.ffile=C.par[0];C.fchan=C.par[1];ack3();break;
    case 0x0e:C.mode=C.par[0];ack3();break;
    case 0x0f:b[0]=C.stat;b[1]=C.mode;b[2]=0;b[3]=C.ffile;b[4]=C.fchan;push(3,b,5);break;
    case 0x10:memcpy(b,C.sec+12,8);push(3,b,8);break;
    case 0x11:{int l=C.cur_lba,a=l+150;b[0]=1;b[1]=1;b[2]=i2b(l/4500);b[3]=i2b(l/75%60);b[4]=i2b(l%75);b[5]=i2b(a/4500);b[6]=i2b(a/75%60);b[7]=i2b(a%75);push(3,b,8);}break;
    case 0x12:ack3();second=1000;later(2,&C.stat,1);break;
    case 0x13:b[0]=C.stat;b[1]=1;b[2]=1;push(3,b,3);break;
    case 0x14:{int a=C.par[0]==0?disc_sectors+150:150;b[0]=C.stat;b[1]=i2b(a/4500);b[2]=i2b(a/75%60);push(3,b,3);}break;
    case 0x15:case 0x16:if(C.seek>=0){C.pos=C.seek;C.cur_lba=C.pos;C.seek=-1;}C.reading=0;ev_off(EV_CDSEC);e=C.stat|0x40;push(3,&e,1);if(disc_ready(C.pos))disc_read(C.pos,C.sec);second=300000;later(2,&C.stat,1);break;
    case 0x19:if(C.par[0]==0x20){static const u8 v[4]={0x94,0x09,0x19,0xc0};push(3,v,4);}else ack3();break;
    case 0x1a:ack3();{static const u8 v[8]={2,0,0x20,0,'S','C','E','A'};later(2,v,8);}second=30000;break;
    case 0x1c:ack3();break;
    case 0x1e:ack3();second=500000;later(2,&C.stat,1);break;
    default:lg("cd cmd %02x?",C.cmd);b[0]=C.stat|1;b[1]=0x40;push(5,b,2);
    }
    C.np=0; if(second){secpending=1;ev_set(EV_CDCMD,second);}
}
void cd_ev_sec(void){
    if(!C.reading)return; ev_set(EV_CDSEC,C.mode&0x80?SEC_CYC/2:SEC_CYC);
    for(int i=0;i<C.qn;i++)if(C.q[i].irq==1){ return; } /* previous sector not taken yet: hold the disc */
    if(C.iflag==1)return;
    if(!disc_ready(C.pos)){ev_set(EV_CDSEC,SEC_CYC/4);return;}
    if(disc_read(C.pos,C.sec)){u8 b[2]={(u8)(C.stat|1),4};push(5,b,2);C.reading=0;ev_off(EV_CDSEC);return;}
    C.cur_lba=C.pos; C.pos++;
    u8*sh=C.sec+16;
    if((C.mode&0x40)&&(sh[2]&0x44)==0x44){ if(!(C.mode&8)||(sh[0]==C.ffile&&sh[1]==C.fchan))xa_push(C.sec); return; }
    push(1,&C.stat,1);
}
u8 cd_rd(int r){
    switch(r){
    case 0:return C.idx|(C.np==0?8:0)|(C.np<16?16:0)|(C.rp<C.rn?32:0)|(C.fp<C.fn?64:0)|(C.busy?128:0);
    case 1:{u8 v=C.rp<C.rn?C.resp[C.rp]:0;C.rp++;if(C.rp>=16){C.rp=0;C.rn=0;}return v;}
    case 2:return C.fp<C.fn?C.fifo[C.fp++]:0;
    default:return (C.idx&1)?C.iflag|0xe0:C.ie|0xe0; }
}
void cd_wr(int r,u8 v){
    if(g_verbose>2)lg("cdw %d.%d=%02x im %x ie %d",r,C.idx,v,i_mask,cpu_ie);
    switch(r){
    case 0:C.idx=v&3;break;
    case 1:if(C.idx==0){C.cmd=v;C.busy=1;secpending=0;ev_set(EV_CDCMD,25000);}else if(C.idx==3)C.atv[2]=v;break;
    case 2:if(C.idx==0){if(C.np<16)C.par[C.np++]=v;}else if(C.idx==1)C.ie=v&31;else if(C.idx==2)C.atv[0]=v;else C.atv[3]=v;break;
    case 3:if(C.idx==0){ if(v&0x80){ if(C.have||C.fp>=C.fn){ if(C.mode&0x20){memcpy(C.fifo,C.sec+12,2340);C.fn=2340;}else{memcpy(C.fifo,C.sec+24,2048);C.fn=2048;}C.fp=0;C.have=0;} }else{C.fp=C.fn=0;} }
        else if(C.idx==1){ C.iflag&=~(v&31); if(v&0x40)C.np=0; if(!C.iflag){C.rn=C.rp=0;if(C.qn)ev_set(EV_CDIRQ,1500);} }
        else if(C.idx==2)C.atv[1]=v; else if(v&0x20)memcpy(cd_atv,C.atv,4); break; }
}
void cd_dma(u32*p,int n){u8*d=(u8*)p;for(int i=0;i<n*4;i++)d[i]=C.fp<C.fn?C.fifo[C.fp++]:0;}
void cd_state2(void**p,u32*n){*p=&sec_;*n=sizeof sec_;}
