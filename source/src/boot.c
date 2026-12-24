/* load the program from the disc image (nothing from the game ships with the port) */
#include "hw.h"
static u32 le(const u8*p){return p[0]|p[1]<<8|p[2]<<16|(u32)p[3]<<24;}
int game_boot(void){
    static u8 s[2352]; if(disc_read(16,s))return -1; if(memcmp(s+24+1,"CD001",5))return -2;
    u32 dl=le(s+24+156+2); if(disc_read(dl,s))return -1; u32 lba=0; const u8*d=s+24; for(int o=0;o<2048&&d[o];o+=d[o])if(d[o+32]>=11&&!memcmp(d+o+33,"SLUS_014.04",11))lba=le(d+o+2); if(!lba)return -3;
    if(disc_read(lba,s)||memcmp(s+24,"PS-X EXE",8))return -4; u32 pc=le(s+24+16),ta=le(s+24+24),ts=le(s+24+28); if(pc!=0x8003dd50||ts!=0x10c800)return -5;
    hw_reset(); memset(ram,0,RAM_SIZE); for(u32 i=0;i<ts/2048;i++){if(disc_read(lba+1+i,s))return -1;memcpy(ram+((ta+i*2048)&0x1fffff),s+24,2048);}
    kernel_boot(pc,0x801fff00); return 0; }
