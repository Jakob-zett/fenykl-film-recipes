/* main_still.c: a photo in flight (PRIM frame in use), for main_fn.c; plugin task. */
#ifndef _MAIN_STILL_H
#define _MAIN_STILL_H

#include <stdbool.h>
#include <stdint.h>

/* One tick with the PRIM in-use mask used: true while a frame is in flight and shortly after. */
bool main_still_step(uint32_t used);
/* Reads the mask (body.h fenykl_shot_cond) and steps; every plugin tick. */
void main_still_tick(void);
/* The last step's answer. */
bool main_still_busy(void);
void main_still_status(void);
void main_still_set_level(unsigned int level);

#endif
