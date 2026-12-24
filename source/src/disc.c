/* disc image access: plain 2352-byte-per-sector .bin with a read-ahead buffer */
#include "hw.h"
#define RA 32
static FILE*f; int disc_sectors; static u8 buf[RA*2352]; static int b0=-1,bn;
int disc_open(const char*p){ f=fopen(p,"rb"); if(!f)return -1; setvbuf(f,0,_IONBF,0); fseek(f,0,SEEK_END); disc_sectors=ftell(f)/2352; return disc_sectors>1000?0:-2; }
int disc_read(int l,u8*o){ if(l<0||l>=disc_sectors)return -1; if(b0<0||l<b0||l>=b0+bn){ fseek(f,(long)l*2352,SEEK_SET); bn=fread(buf,2352,RA,f); b0=l; if(bn<1){b0=-1;return -1;} } memcpy(o,buf+(l-b0)*2352,2352); return 0; }
