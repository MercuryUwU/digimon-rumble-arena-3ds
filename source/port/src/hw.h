#ifndef HW_H
#define HW_H
#include "recomp.h"
#include <stdio.h>
#include <stdlib.h>
#define NOSTATE __attribute__((section(".bss.nostate")))   /* kept out of save states */
#define CPU_HZ 33868800
#define VBL_CYC (CPU_HZ/60)      /* 60 Hz; the 3DS panel runs at 59.83 */
#define LINES 263
/* scheduler */
enum{EV_VBL,EV_VBLEND,EV_T0,EV_T1,EV_T2,EV_CDCMD,EV_CDIRQ,EV_CDSEC,EV_SIO,EV_DMA0,EV_DMA1,EV_DMA2,EV_DMA3,EV_DMA4,EV_DMA5,EV_DMA6,EV_KEV,EV_N};
void ev_set(int e,s32 in); void ev_off(int e); int ev_on(int e);
u64 hw_now(void);
void irq_raise(int n);
void hw_reset(void);
void hw_skip(void);           /* idle: jump to the next event */
extern u32 i_stat,i_mask; extern int cpu_ie;
extern u32 vbl_count;
void irq_deliver(void);
/* kernel */
void kernel_init(void); void kernel_boot(u32 pc,u32 sp); void kernel_kev(void);
void game_resume(void);       /* host -> game until next frame */
void game_yield(void);        /* game -> host, called on vblank */
void bios_call(int tab);
/* pads: active-low 16 bit */
extern u16 pad_btn[2]; extern int pad_present[2];
/* card */
extern u8 card_img[2][0x20000]; extern int card_dirty;
/* gpu */
void gpu_reset(void); void gpu_gp0(u32 w); void gpu_gp0n(const u32*p,int n); void gpu_gp1(u32 w); u32 gpu_read(void); u32 gpu_stat(void);
void gpu_vblank(void); extern u16 vram[1024*512];
typedef struct{int x,y,w,h,bpp24,off;}GpuDisp; void gpu_disp(GpuDisp*);
u32 gpu_hdiv(void);
/* spu */
void spu_reset(void); u16 spu_rd(u32 a); void spu_wr(u32 a,u16 v); void spu_dma_wr(const u32*p,int n); void spu_dma_rd(u32*p,int n);
void spu_mix(s16*out,int n);
void xa_push(const u8*sector); void xa_reset(void);
extern u8 cd_atv[4]; extern int cd_mute;
/* cd */
void cd_reset(void); u8 cd_rd(int r); void cd_wr(int r,u8 v); void cd_ev_cmd(void); void cd_ev_irq(void); void cd_ev_sec(void); void cd_dma(u32*p,int n);
int disc_open(const char*path); int disc_ready(int); int disc_read(int lba,u8*buf2352);
/* mdec */
void mdec_reset(void); void mdec_wr(int r,u32 v); u32 mdec_rd(int r); void mdec_in(const u32*p,int n); void mdec_out(u32*p,int n); int mdec_out_avail(void);
/* log */
void lg(const char*f,...); 
void psx_die(const char*f,...);
extern int g_verbose;
#endif
