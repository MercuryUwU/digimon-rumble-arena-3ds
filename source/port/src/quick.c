/* Quick digivolving. The game stops the battle for about six seconds while a Digimon digivolves: the
   tamer's picture, the DIGIVOLUTION text and the ball of light are "events", and while there are any only
   those are moved on, one step per game frame. During a digivolution each game frame takes several steps
   instead. The battle, its music and all other events (special moves and so on) keep their speed. */
#include "recomp.h"
#include "funcs.h"
void lg(const char*f,...); extern u32 vbl_count;
#define STEPS 4
int quick_steps=STEPS;
static u32 began;
static int evolving;    /* a digivolution was seen in the events that are running now */
/* moves on one Digimon's digivolving (a0); +0x34 is set from the start until the new form is there */
void f_game_8007f5d8(void){ u32 d=cpu.r[4]; f_game_8007f5d8_orig(); if(rd32(d+0x34)&&!evolving){evolving=1;began=vbl_count;} }
static int events(u32 battle){ cpu.r[4]=battle; f_game_8006f0ec(); return cpu.r[2]!=0; }
/* moves the battle (a0) on by one game frame */
void f_game_80070300(void){ u32 b=cpu.r[4];
    f_game_80070300_orig();
    if(!evolving)return;
    for(int i=1;i<quick_steps&&events(b);i++){
        cpu.r[4]=b+0x5c; cpu.r[5]=b; f_main_8002c010();     /* the events */
        cpu.r[4]=b; f_game_80070c14(); }                    /* the camera */
    if(!events(b)){ evolving=0; lg("digivolved in %d/60 s",(int)(vbl_count-began)); }
}
