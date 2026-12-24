#ifndef RECOMP_H
#define RECOMP_H
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;
#ifdef __cplusplus
extern "C" {
#endif
typedef struct { u32 r[32],hi,lo; s32 cyc; u32 pc; } Cpu;
extern Cpu cpu;
#define RAM_SIZE 0x200000
extern u8 ram[RAM_SIZE+8]; extern u8 spad[0x400];
#define LIKELY(x) __builtin_expect(!!(x),1)
#define UNLIKELY(x) __builtin_expect(!!(x),0)
#define CPU Cpu*const c=&cpu;(void)c
#define R(n) c->r[n]
#define CYC(n) c->cyc-=(n)*2
void hw_tick(u32 pc);
#ifdef TRACE_FN
extern u32 fn_ring[4096]; extern unsigned fn_ri;
#define ENTER(a) do{fn_ring[fn_ri++&4095]=a;if(UNLIKELY(c->cyc<0))hw_tick(a);}while(0)
#else
#define ENTER(a) do{if(UNLIKELY(c->cyc<0))hw_tick(a);}while(0)
#endif
#define CHECK(a) do{if(UNLIKELY(c->cyc<0))hw_tick(a);}while(0)
#define ISRAM(a) LIKELY(!((a)&0x1f800000u))
u32 mem_rd(u32 a,int sz); void mem_wr(u32 a,u32 v,int sz);
#define RAMP(T,a) (*(T __attribute__((may_alias))*)(ram+((a)&0x1fffff)))
static inline u32 rd8(u32 a){return ISRAM(a)?RAMP(u8,a):mem_rd(a,1);}
static inline u32 rd16(u32 a){return ISRAM(a)?RAMP(u16,a):mem_rd(a,2);}
static inline u32 rd32(u32 a){return ISRAM(a)?RAMP(u32,a):mem_rd(a,4);}
static inline void wr8(u32 a,u32 v){if(ISRAM(a))RAMP(u8,a)=(u8)v;else mem_wr(a,v,1);}
static inline void wr16(u32 a,u32 v){if(ISRAM(a))RAMP(u16,a)=(u16)v;else mem_wr(a,v,2);}
static inline void wr32(u32 a,u32 v){if(ISRAM(a))RAMP(u32,a)=v;else mem_wr(a,v,4);}
static inline u32 do_lwl(u32 a,u32 t){u32 w=rd32(a&~3u);int s=(a&3)*8;return (t&(0x00ffffffu>>s))|(w<<(24-s));}
static inline u32 do_lwr(u32 a,u32 t){u32 w=rd32(a&~3u);int s=(a&3)*8;return s?((t&(0xffffff00u<<(24-s)))|(w>>s)):w;}
static inline void do_swl(u32 a,u32 t){u32 w=rd32(a&~3u);int s=(a&3)*8;wr32(a&~3u,s==24?t:((w&(0xffffff00u<<s))|(t>>(24-s))));}
static inline void do_swr(u32 a,u32 t){u32 w=rd32(a&~3u);int s=(a&3)*8;wr32(a&~3u,s?((w&(0x00ffffffu>>(24-s)))|(t<<s)):t);}
#define DIV(n,d) do{s32 n_=(s32)(n),d_=(s32)(d);if(!d_){c->hi=n_;c->lo=n_>=0?0xffffffffu:1;}else if(d_==-1){c->lo=0u-(u32)n_;c->hi=0;}else{s32 q_=n_/d_;c->lo=q_;c->hi=n_-q_*d_;}}while(0)
#define DIVU(n,d) do{u32 n_=(n),d_=(d);if(!d_){c->hi=n_;c->lo=0xffffffffu;}else{u32 q_=n_/d_;c->lo=q_;c->hi=n_-q_*d_;}}while(0)
typedef void(*Fn)(void);
typedef struct{u32 a;Fn f;}FnEnt;
typedef struct{const char*name;int slot,oid;u32 lo,hi;const FnEnt*e;int n;}FnMod;
extern const FnMod fn_mods[]; extern const int fn_mods_n;
void psx_call(u32 a); void psx_syscall(void); void psx_break(u32 pc,int code); void psx_badop(u32 pc,u32 op);
u32 cop0_rd(int r); void cop0_wr(int r,u32 v); void cop0_rfe(void);
u32 gte_rd(int r); u32 gte_rc(int r); void gte_wd(int r,u32 v); void gte_wc(int r,u32 v); void gte_cmd(u32 op); int gte_cond(void);
#ifdef __cplusplus
}
#endif
#endif
