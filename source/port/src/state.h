#ifndef STATE_H
#define STATE_H
#include "hw.h"
enum{STATE_OK,STATE_NONE,STATE_OTHER,STATE_BAD};
/* call between frames (host side), with the graphics thread idle */
int state_pack(void);                 /* copies the game into the pack buffer; 0 on failure */
int state_write(const char*path);     /* writes the pack buffer; may run on another thread */
int state_check(const char*path);
int state_load(const char*path);
#endif
