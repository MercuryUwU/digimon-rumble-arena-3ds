/* BIOS services done natively: threads, events, exceptions, memory card, files */
#include "hw.h"
#include <setjmp.h>
#include "font16.h"
#define KFONT 0x80009000u
#define TCB_BASE 0x80006000u
#define NTH 8
#define TCBSZ 0xc0
#define FAKE_BC 0x80004000u   /* where libapi patches poke the "BIOS code" */
#define KTAB 0x80005000u
#define STK (192*1024)
typedef struct{ void*sp; int started; } Co;
static struct{
    Co th[NTH]; int cur; int open[NTH];
    void*host_sp;
    struct{u32 cls,spec,mode,func;int st;}ev[32]; /* 0 free,0x1000 dis,0x2000 en,0x4000 ready */
    u32 hook; u32 chain[4]; int rclr[4]; int padclr;
    u32 padbuf[2],padlen[2]; int padrun;
    struct{u32 cls,spec;}q[16];int qn;
    struct{int used,port,ent;u32 pos,size,mode;}fd[8];
    int new_card[2]; char ff_pat[24]; int ff_port,ff_i; int heap;
    u32 irq_depth;
} K;
u8 host_stk[NTH][STK] __attribute__((aligned(16)));
u8 card_img[2][0x20000] NOSTATE; int card_dirty NOSTATE; u16 pad_btn[2]={0xffff,0xffff}; int pad_present[2]={1,0};
static jmp_buf*irq_jb;
/* ---- host stack switch */
void co_swap(void**save,void*to);
#if defined(__x86_64__)
__asm__(".text\n.globl co_swap\nco_swap:\n push %rbp\n push %rbx\n push %r12\n push %r13\n push %r14\n push %r15\n mov %rsp,(%rdi)\n mov %rsi,%rsp\n pop %r15\n pop %r14\n pop %r13\n pop %r12\n pop %rbx\n pop %rbp\n ret\n");
#define CO_WORDS 8
#elif defined(__arm__)
__asm__(".text\n.arm\n.align 2\n.globl co_swap\n.type co_swap,%function\nco_swap:\n push {r4-r11,lr}\n vpush {d8-d15}\n str sp,[r0]\n mov sp,r1\n vpop {d8-d15}\n pop {r4-r11,pc}\n");
#endif
static void th_save(int i,u32 pc){u32*t=(u32*)(ram+((TCB_BASE+i*TCBSZ)&0x1fffff)); for(int k=0;k<32;k++)t[2+k]=cpu.r[k]; t[34]=pc;t[35]=cpu.hi;t[36]=cpu.lo;t[37]=cpu_ie?0x40000401:0x40000000|0x400;}
static void th_load(int i){u32*t=(u32*)(ram+((TCB_BASE+i*TCBSZ)&0x1fffff)); for(int k=1;k<32;k++)cpu.r[k]=t[2+k]; cpu.hi=t[35];cpu.lo=t[36];cpu_ie=t[37]&5?1:0;}
static void th_entry(void){
    int me=K.cur; u32*t=(u32*)(ram+((TCB_BASE+me*TCBSZ)&0x1fffff)); u32 pc=t[34];
    psx_call(pc); psx_die("thread %d returned (entry %08x)",me,pc);
}
static void th_prep(int i){
    uintptr_t top=((uintptr_t)host_stk[i]+STK)&~(uintptr_t)15;
#if defined(__x86_64__)
    u64*s=(u64*)top; *--s=0; *--s=(u64)(uintptr_t)th_entry; for(int k=0;k<6;k++)*--s=0; K.th[i].sp=s;
#else
    u32*s=(u32*)top; *--s=(u32)(uintptr_t)th_entry; for(int k=0;k<8;k++)*--s=0; for(int k=0;k<16;k++)*--s=0; K.th[i].sp=s;
#endif
    K.th[i].started=1;
}
static void th_change(u32 h){
    int i=h&0xff; if(i>=NTH||!K.open[i]){lg("ChangeTh bad %08x",h);cpu.r[2]=0;return;}
    int o=K.cur; if(i==o){cpu.r[2]=1;return;}
    cpu.r[2]=1; th_save(o,cpu.r[31]);
    K.cur=i; wr32(rd32(0x108),TCB_BASE+i*TCBSZ);
    if(!K.th[i].started)th_prep(i);
    jmp_buf*jb=irq_jb; irq_jb=0;
    th_load(i); co_swap(&K.th[o].sp,K.th[i].sp);
    irq_jb=jb;  /* back in thread o; whoever switched here already loaded our registers */
}
void game_yield(void){ co_swap(&K.th[K.cur].sp,K.host_sp); }
void game_resume(void){ co_swap(&K.host_sp,K.th[K.cur].sp); }
void kernel_boot(u32 pc,u32 sp){
    memset(&K,0,sizeof K); K.open[0]=1; K.rclr[0]=K.rclr[1]=K.rclr[2]=K.rclr[3]=1; K.padclr=1; K.new_card[0]=K.new_card[1]=1;
    wr32(0x100,0x8000e000);wr32(0x104,0x20); wr32(0x108,0x80005f00);wr32(0x10c,4); wr32(0x110,TCB_BASE);wr32(0x114,NTH*TCBSZ); wr32(0x120,0x8000e028);wr32(0x124,0x1c0); wr32(0x140,0x80008648);wr32(0x144,0x2c0);
    memcpy(ram+(KFONT&0x1fffff),font16,sizeof font16);
    wr32(0x80005f00,TCB_BASE); for(int i=0;i<NTH;i++){wr32(TCB_BASE+i*TCBSZ,i?0x1000:0x4000);wr32(TCB_BASE+i*TCBSZ+4,0x1000);}
    for(int i=0;i<0x200;i++)wr32(KTAB+i*4,FAKE_BC);
    /* device table with one entry, "bu": libmcrd looks it up and hooks its directory search */
    wr32(0x150,0x80007000);wr32(0x154,0x50); for(int i=0;i<0x50;i+=4)wr32(0x80007000+i,FAKE_BC); wr32(0x80007000,0x80007100); wr32(0x80007100,'b'|'u'<<8);
    /* libcard reads a code address out of the "BIOS" here and patches it: keep that away from low memory */
    wr32(FAKE_BC+0x70,0x8000);wr32(FAKE_BC+0x74,0x4c00);
    cpu.r[29]=cpu.r[30]=sp; cpu.r[31]=0; cpu_ie=0; th_save(0,pc); cpu_ie=1; th_prep(0);
}
/* ---- dispatch */
static const FnMod*slotmod[3];
static Fn find(const FnMod*m,u32 a){int l=0,h=m->n-1;while(l<=h){int k=(l+h)>>1;if(m->e[k].a==a)return m->e[k].f;if(m->e[k].a<a)l=k+1;else h=k-1;}return 0;}
static struct{u32 a;u32 id;Fn f;}dc[1024];
void psx_call(u32 a){
    int sl=a<0x800643c0u?0:a<0x800d3b00u?1:2; u32 id=sl==0?0:sl==1?RAMP(u32,0x800643c0):RAMP(u32,0x800d3b00);
    unsigned h=(a>>2^a>>12)&1023; if(LIKELY(dc[h].a==a&&dc[h].id==id)){dc[h].f();return;}
    if(a==0xa0){bios_call(0xa);return;} if(a==0xb0){bios_call(0xb);return;} if(a==0xc0){bios_call(0xc);return;}
    if(a==FAKE_BC+0x884||a==FAKE_BC+0x894){cpu.r[2]=1; K.padrun=(a==FAKE_BC+0x884);return;}
    for(int i=0;i<fn_mods_n;i++){const FnMod*m=&fn_mods[i]; if(m->slot!=sl||(sl&&(u32)m->oid!=id))continue; Fn f=find(m,a); if(f){dc[h].a=a;dc[h].id=id;dc[h].f=f;f();return;}}
    psx_die("call to unknown code %08x (overlay ids %u %u) ra %08x",a,RAMP(u32,0x800643c0),RAMP(u32,0x800d3b00),cpu.r[31]);
}
void psx_badop(u32 pc,u32 op){psx_die("bad op %08x at %08x ra %08x",op,pc,cpu.r[31]);}
void psx_break(u32 pc,int code){ if(code==7||code==0x1c00||code==6||code==0x1800)return; psx_die("break %x at %08x ra %08x",code,pc,cpu.r[31]);}
u32 cop0_rd(int r){return r==12?0x40000000u|(cpu_ie?0x401:0x400):0;}
void cop0_wr(int r,u32 v){if(r==12){cpu_ie=v&1;if(cpu_ie)hw_skip();}}
void cop0_rfe(void){}
void psx_syscall(void){ CPU; switch(R(4)){case 1:R(2)=cpu_ie;cpu_ie=0;break;case 2:cpu_ie=1;if(i_stat&i_mask)c->cyc=-1;break;case 3:th_change(R(5));break;default:lg("syscall %u",R(4));} }
/* ---- events */
static void isr_call(u32 fn){ Cpu s=cpu; u32 cy; cpu.r[29]=(cpu.r[29]&0x1fffffff)<0x1f800000u?cpu.r[29]-0x100:0x80003f00u; cpu.r[31]=0; psx_call(fn); cy=cpu.cyc; cpu=s; cpu.cyc=cy; }
void ev_deliver(u32 cls,u32 spec){ for(int i=0;i<32;i++)if(K.ev[i].st==0x2000&&K.ev[i].cls==cls&&(K.ev[i].spec&spec)==spec){ if(K.ev[i].mode==0x1000){if(K.ev[i].func)isr_call(K.ev[i].func);}else K.ev[i].st=0x4000; } }
static void kev(u32 cls,u32 spec,int delay){ if(K.qn<16){K.q[K.qn].cls=cls;K.q[K.qn].spec=spec;K.qn++;} if(!ev_on(EV_KEV))ev_set(EV_KEV,delay); }
void kernel_kev(void){ if(!cpu_ie){ev_set(EV_KEV,2000);return;} if(!K.qn)return; u32 a=K.q[0].cls,b=K.q[0].spec; K.qn--; memmove(&K.q[0],&K.q[1],sizeof K.q[0]*K.qn); int ie=cpu_ie;cpu_ie=0; ev_deliver(a,b); cpu_ie=ie; if(K.qn&&!ev_on(EV_KEV))ev_set(EV_KEV,3000); }
/* ---- exception entry */
static void pads_poll(void){ for(int p=0;p<2;p++)if(K.padbuf[p]){u32 b=K.padbuf[p]; if(pad_present[p]){wr8(b,0);wr8(b+1,0x41);wr8(b+2,pad_btn[p]&0xff);wr8(b+3,pad_btn[p]>>8);}else wr8(b,0xff);} }
void irq_deliver(void){
    Cpu s=cpu; int ie=cpu_ie; cpu_ie=0; jmp_buf jb; jmp_buf*old=irq_jb; irq_jb=&jb; int cur=K.cur;
    if(!setjmp(jb)){
        /* interrupt chain */
        if((i_stat&i_mask&1)&&K.padrun)pads_poll();
        for(int p=0;p<4;p++){ u32 e=K.chain[p]; int g=0; while(e&&g++<16){ u32 nx=rd32(e),f2=rd32(e+4),f1=rd32(e+8); if(f1){cpu.r[29]=0x80003f00u;psx_call(f1); if(cpu.r[2]&&f2){cpu.r[4]=cpu.r[2];cpu.r[29]=0x80003f00u;psx_call(f2);} } e=nx; } }
        u32 pend=i_stat&i_mask;
        static const u8 bit[4]={4,5,6,0};
        for(int t=0;t<4;t++)if(pend>>bit[t]&1){ ev_deliver(0xf2000000u+t,2); if(K.rclr[t]&&!(t==3&&K.hook&&!K.rclr[3]))i_stat&=~(1u<<bit[t]); }
        if(K.hook&&(i_stat&i_mask)){ u32 b=K.hook; cpu.r[31]=rd32(b);cpu.r[29]=rd32(b+4);cpu.r[30]=rd32(b+8);for(int i=0;i<8;i++)cpu.r[16+i]=rd32(b+12+i*4);cpu.r[28]=rd32(b+44);cpu.r[2]=1; psx_call(cpu.r[31]); psx_die("irq handler returned"); }
    }
    irq_jb=old; if(K.cur!=cur)psx_die("thread changed in irq"); s32 cy=cpu.cyc; cpu=s; cpu.cyc=cy; cpu_ie=ie;
    /* nothing acked it: avoid a storm */
    if(!K.hook)i_stat&=~i_mask;
}
/* ---- memory card file system (128 KB image, 16 blocks) */
static u8*dirent(int p,int i){return card_img[p]+0x80*(i+1);}
static void ck(u8*f){u8 x=0;for(int i=0;i<127;i++)x^=f[i];f[127]=x;}
void card_format(int p){ u8*c=card_img[p]; memset(c,0,0x2000); c[0]='M';c[1]='C';ck(c); for(int i=0;i<15;i++){u8*d=dirent(p,i);d[0]=0xa0;d[8]=d[9]=0xff;ck(d);} for(int i=16;i<36;i++){u8*d=c+i*0x80;memset(d,0xff,4);d[8]=d[9]=0xff;ck(d);} memcpy(c+63*0x80,c,0x80); card_dirty=1; }
static int card_ok(int p){return card_img[p][0]=='M'&&card_img[p][1]=='C';}
static void gstr(char*d,u32 a,int n){int i=0;for(;i<n-1;i++){d[i]=rd8(a+i);if(!d[i])break;}d[i]=0;}
static int parse(const char*s,char*nm){ if(strncmp(s,"bu",2))return -1; int p=s[2]=='1'; const char*q=strchr(s,':'); snprintf(nm,22,"%s",q?q+1:""); return p; }
static int cfind(int p,const char*nm){for(int i=0;i<15;i++){u8*d=dirent(p,i);if(d[0]==0x51&&!strncmp((char*)d+10,nm,20))return i;}return -1;}
static int wild(const char*p,const char*s){for(;*p;p++,s++){if(*p=='*')return 1;if(*p!='?'&&*p!=*s)return 0;if(!*s)return *p==0;}return !*s;}
static u8*fblk(int p,int ent,u32 pos){ while(pos>=0x2000){int nx=dirent(p,ent)[8]|dirent(p,ent)[9]<<8;if(nx>=15)return 0;ent=nx;pos-=0x2000;} return card_img[p]+0x2000*(ent+1)+pos; }
static int f_open(u32 name,u32 mode){
    char s[40],nm[24]; gstr(s,name,40); int p=parse(s,nm); if(g_verbose)lg("open %s mode %x",s,mode); if(p<0||!pad_present[0]||p>0||!card_ok(p))return -1;
    int e=cfind(p,nm);
    if(mode&0x200){ int nb=mode>>16&31; if(e>=0||nb<1)return -1; int fr[15],n=0; for(int i=0;i<15&&n<nb;i++)if((dirent(p,i)[0]&0xf0)==0xa0)fr[n++]=i; if(n<nb)return -1;
        for(int i=0;i<nb;i++){u8*d=dirent(p,fr[i]);memset(d,0,128);d[0]=i==0?0x51:i==nb-1?0x53:0x52; if(i==0){u32 sz=nb*0x2000;memcpy(d+4,&sz,4);strncpy((char*)d+10,nm,20);} u16 nx=i==nb-1?0xffff:fr[i+1];d[8]=nx;d[9]=nx>>8;ck(d);} e=fr[0]; card_dirty=1; }
    if(e<0)return -1;
    for(int i=2;i<8;i++)if(!K.fd[i].used){K.fd[i].used=1;K.fd[i].port=p;K.fd[i].ent=e;K.fd[i].pos=0;K.fd[i].mode=mode;memcpy(&K.fd[i].size,dirent(p,e)+4,4);return i;}
    return -1;
}
static int f_rw(int fd,u32 buf,int n,int wr){
    if(fd==1&&wr){char t[256];int k=n<255?n:255;for(int i=0;i<k;i++)t[i]=rd8(buf+i);t[k]=0;lg("tty: %s",t);return n;}
    if(fd<2||fd>=8||!K.fd[fd].used)return -1; int done=0;
    while(done<n){ if(K.fd[fd].pos>=K.fd[fd].size)break; u8*p=fblk(K.fd[fd].port,K.fd[fd].ent,K.fd[fd].pos); if(!p)break; if(wr)*p=rd8(buf+done);else wr8(buf+done,*p); K.fd[fd].pos++;done++; }
    if(wr)card_dirty=1; if(K.fd[fd].mode&0x8000){kev(0xf4000001u,4,60000);return 0;} return done;
}
static u32 f_next(u32 de){ int p=K.ff_port; for(;K.ff_i<15;K.ff_i++){u8*d=dirent(p,K.ff_i); if(d[0]==0x51&&wild(K.ff_pat,(char*)d+10)){ for(int k=0;k<20;k++)wr8(de+k,d[10+k]); wr32(de+0x14,0x50); wr32(de+0x18,*(u32*)(d+4)); wr32(de+0x1c,0); wr32(de+0x20,K.ff_i+1); K.ff_i++; return de; } } return 0; }
/* ---- BIOS tables */
void bios_call(int tab){
    CPU; u32 fn=R(9)&0xff,a0=R(4),a1=R(5),a2=R(6),a3=R(7); u32 id=tab<<8|fn;
    if(g_verbose>1&&id!=0xb17&&id!=0xb10&&id!=0xb0b)lg("bios %X:%02X(%x,%x,%x,%x) ra %08x",tab,fn,a0,a1,a2,a3,R(31));
    switch(id){
    case 0xa44: break; /* FlushCache */
    case 0xa49: gpu_gp0(a0); break;
    case 0xa70: K.new_card[0]=1; break; case 0xa71: case 0xa72: break; /* _bu_init,_96_init,_96_remove */
    case 0xa51: { char s[64]; gstr(s,a0,64); psx_die("LoadExec %s",s); }
    case 0xa3f: { char s[200]; gstr(s,a0,200); lg("tty: %s (%x %x %x)",s,a1,a2,a3); break; }
    case 0xaab: { int p=a0>>4&1; R(2)=1; if(p||!pad_present[0])kev(0xf4000001u,0x100,40000); else kev(0xf4000001u,K.new_card[p]?0x2000:4,40000); break; }
    case 0xaac: { int p=a0>>4&1; R(2)=1; if(p)kev(0xf4000001u,0x100,40000); else {K.new_card[p]=0;kev(0xf4000001u,card_ok(p)?4:0x2000,40000);} break; }
    case 0xb07: ev_deliver(a0,a1); break;
    case 0xb20: for(int i=0;i<32;i++)if(K.ev[i].st==0x4000&&K.ev[i].cls==a0&&K.ev[i].spec==a1)K.ev[i].st=0x2000; break;
    case 0xb08: { int i; for(i=0;i<32&&K.ev[i].st;i++); if(i==32){R(2)=~0u;break;} K.ev[i].cls=a0;K.ev[i].spec=a1;K.ev[i].mode=a2;K.ev[i].func=a3;K.ev[i].st=0x1000;R(2)=0xf1000000u|i;break;}
    case 0xb09: K.ev[a0&31].st=0;R(2)=1;break;
    case 0xb0a: { int i=a0&31; while(K.ev[i].st==0x2000){cpu_ie=1;hw_skip();c->cyc=-1;hw_tick(0xb0a);} if(K.ev[i].st==0x4000)K.ev[i].st=0x2000; R(2)=1; break; }
    case 0xb0b: { int i=a0&31; if(K.ev[i].st==0x4000){K.ev[i].st=0x2000;R(2)=1;}else R(2)=0; c->cyc-=100; break; }
    case 0xb0c: if(K.ev[a0&31].st)K.ev[a0&31].st=0x2000;R(2)=1;break;
    case 0xb0d: if(K.ev[a0&31].st)K.ev[a0&31].st=0x1000;R(2)=1;break;
    case 0xb0e: { int i; for(i=1;i<NTH&&K.open[i];i++); if(i==NTH){R(2)=~0u;break;} K.open[i]=1;K.th[i].started=0; u32 t=TCB_BASE+i*TCBSZ; for(int k=0;k<TCBSZ;k+=4)wr32(t+k,0); wr32(t,0x4000);wr32(t+4,0x1000);wr32(t+8+34*4-8,0); 
        u32*tt=(u32*)(ram+(t&0x1fffff)); tt[34]=a0;tt[2+29]=tt[2+30]=a1;tt[2+28]=a2;tt[37]=0x40000404; R(2)=0xff000000u|i; lg("OpenTh %08x sp %08x -> %d",a0,a1,i); break; }
    case 0xb0f: K.open[a0&7]=0;K.th[a0&7].started=0;wr32(TCB_BASE+(a0&7)*TCBSZ,0x1000);R(2)=1;break;
    case 0xb10: th_change(a0); break;
    case 0xb12: K.padbuf[0]=a0;K.padlen[0]=a1;K.padbuf[1]=a2;K.padlen[1]=a3;R(2)=1;break;
    case 0xb13: K.padrun=1;i_mask|=1;R(2)=1;break; case 0xb14: K.padrun=0;break;
    case 0xb15: R(2)=1;break;
    case 0xb17: if(!irq_jb)psx_die("ReturnFromException outside irq"); longjmp(*irq_jb,1);
    case 0xb18: K.hook=0;break; case 0xb19: K.hook=a0;break;
    case 0xb32: R(2)=f_open(a0,a1);break;
    case 0xb33: if(a0<8&&K.fd[a0].used){K.fd[a0].pos=a2==1?K.fd[a0].pos+a1:a1;R(2)=K.fd[a0].pos;}else R(2)=~0u;break;
    case 0xb34: R(2)=f_rw(a0,a1,a2,0);break; case 0xb35: R(2)=f_rw(a0,a1,a2,1);break;
    case 0xb36: if(a0<8){K.fd[a0].used=0;}R(2)=a0;break;
    case 0xb42: { char s[40];gstr(s,a0,40);int p=parse(s,K.ff_pat); if(p!=0||!card_ok(0)){R(2)=0;ev_deliver(0xf0000011u,0x100);break;} K.ff_port=p;K.ff_i=0;u32 rv=f_next(a1);ev_deliver(0xf0000011u,4);R(2)=rv;break;}
    case 0xb43: R(2)=f_next(a0);break;
    case 0xb41: { char s[40],n[24];gstr(s,a0,40);if(parse(s,n)==0){card_format(0);R(2)=1;}else R(2)=0;break;}
    case 0xb45: { char s[40],n[24];gstr(s,a0,40);int p=parse(s,n);int e=p==0?cfind(0,n):-1; if(e<0){R(2)=0;break;} while(e<15){u8*d=dirent(0,e);d[0]=(d[0]&0xf)|0xa0;e=d[8]|d[9]<<8;ck(d);} card_dirty=1;R(2)=1;break;}
    case 0xb4a: case 0xb4b: case 0xb4c: R(2)=1;break;
    case 0xb4e: case 0xb4f: { int p=a0>>4&1; R(2)=1; if(p){kev(0xf0000011u,0x100,30000);break;} if(a1<1024){u8*m=card_img[p]+a1*128; if(id==0xb4e){if(a2)for(int i=0;i<128;i++)m[i]=rd8(a2+i);card_dirty=1;K.new_card[p]=0;}else for(int i=0;i<128;i++)wr8(a2+i,m[i]);} kev(0xf0000011u,4,30000); break; }
    case 0xb50: K.new_card[0]=0;R(2)=1; break;
    case 0xb51: R(2)=(a0>=F16_LO&&a0<=F16_HI)?KFONT+(a0-F16_LO)*30:~0u;break; /* 16x15 font lookup */
    case 0xb56: case 0xb57: R(2)=KTAB;break;
    case 0xb5b: R(2)=K.padclr;K.padclr=a0;break;
    case 0xc02: { u32 p=a0&3; if(K.chain[p]!=a1){wr32(a1,K.chain[p]);K.chain[p]=a1;} R(2)=0;break;}
    case 0xc03: { u32 p=a0&3,e=K.chain[p],pr=0; int g=0; while(e&&g++<16){if(e==a1){if(pr)wr32(pr,rd32(e));else K.chain[p]=rd32(e);R(2)=a1;return;}pr=e;e=rd32(e);} R(2)=0;break;}
    case 0xc0a: R(2)=K.rclr[a0&3];K.rclr[a0&3]=a1;break;
    default: lg("bios %X:%02X(%x,%x,%x,%x) ra %08x UNHANDLED",tab,fn,a0,a1,a2,a3,R(31)); R(2)=0;
    }
}
void kernel_state(void**p,u32*n){*p=&K;*n=sizeof K;}
