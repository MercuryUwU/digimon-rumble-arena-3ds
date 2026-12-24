#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <glib.h>
#include "qemu-plugin.h"
QEMU_PLUGIN_EXPORT int qemu_plugin_version=QEMU_PLUGIN_VERSION;
/* counts instructions and L1/L2 data cache misses per function while "on"; prof_mark toggles */
#define NF 20000
static struct{char n[64];uint64_t i,m,l2;}F[NF]; static int nf; static GHashTable*ht; static int on; static int win;
static uint32_t l1[128][4]; static uint32_t l2[4096][16]; static uint8_t p1[128],p2[4096];
static int fidx(const char*s){ if(!s)s="?"; gpointer v=g_hash_table_lookup(ht,s); if(v)return GPOINTER_TO_INT(v)-1; if(nf>=NF)return 0; snprintf(F[nf].n,64,"%s",s); g_hash_table_insert(ht,g_strdup(s),GINT_TO_POINTER(nf+1)); return nf++; }
static int cmp(const void*a,const void*b){ uint64_t x=F[*(int*)a].i+F[*(int*)a].m*12+F[*(int*)a].l2*80,y=F[*(int*)b].i+F[*(int*)b].m*12+F[*(int*)b].l2*80; return x<y?1:x>y?-1:0; }
static void dump(void){ static int o[NF]; uint64_t t=0,m=0,l=0,gi=0,gm=0,gl=0; for(int i=0;i<nf;i++){o[i]=i;t+=F[i].i;m+=F[i].m;l+=F[i].l2; } qsort(o,nf,sizeof(int),cmp);
  char b[400]; snprintf(b,400,"== window %d total insn %.2fM miss1 %.0fk miss2 %.0fk\n",win++,t/1e6,m/1e3,l/1e3); qemu_plugin_outs(b); int top=getenv("TOP")?atoi(getenv("TOP")):25;
  for(int k=0;k<top&&k<nf;k++){int i=o[k]; snprintf(b,400,"  %-28s insn %8.3fM  l1miss %7.1fk  l2miss %6.1fk\n",F[i].n,F[i].i/1e6,F[i].m/1e3,F[i].l2/1e3); qemu_plugin_outs(b);} for(int i=0;i<nf;i++)F[i].i=F[i].m=F[i].l2=0; }
static void mark(unsigned c,void*u){ if(on)dump(); on=!on; }
static void ex(unsigned c,void*u){ if(on){uint64_t v=(uint64_t)u; F[v>>32].i+=(uint32_t)v;} }
static void mem(unsigned c,qemu_plugin_meminfo_t mi,uint64_t a,void*u){ if(!on)return; uint32_t ln=a>>5,s=ln&127; for(int i=0;i<4;i++)if(l1[s][i]==ln)return; l1[s][p1[s]++&3]=ln; int f=GPOINTER_TO_INT(u); F[f].m++; s=ln&4095; for(int i=0;i<16;i++)if(l2[s][i]==ln)return; l2[s][p2[s]++&15]=ln; F[f].l2++; }
static void tb(qemu_plugin_id_t id,struct qemu_plugin_tb*t){ size_t n=qemu_plugin_tb_n_insns(t); struct qemu_plugin_insn*i0=qemu_plugin_tb_get_insn(t,0); const char*s=qemu_plugin_insn_symbol(i0); int f=fidx(s);
  if(s&&!strcmp(s,"prof_mark"))  {static uint64_t at; uint64_t a=qemu_plugin_tb_vaddr(t); if(!at)at=a; if(a==at)qemu_plugin_register_vcpu_tb_exec_cb(t,mark,QEMU_PLUGIN_CB_NO_REGS,0);}
  qemu_plugin_register_vcpu_tb_exec_cb(t,ex,QEMU_PLUGIN_CB_NO_REGS,(void*)((uint64_t)f<<32|n));
  for(size_t i=0;i<n;i++)qemu_plugin_register_vcpu_mem_cb(qemu_plugin_tb_get_insn(t,i),mem,QEMU_PLUGIN_CB_NO_REGS,QEMU_PLUGIN_MEM_RW,GINT_TO_POINTER(f)); }
QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id,const qemu_info_t*info,int c,char**v){ ht=g_hash_table_new(g_str_hash,g_str_equal); fidx("?"); qemu_plugin_register_vcpu_tb_trans_cb(id,tb); return 0; }
