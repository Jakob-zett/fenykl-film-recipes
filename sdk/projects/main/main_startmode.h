/*
 * main: option "Start mode" (Look group, default Off): at power-on the camera is put into the film
 * mode, picture mode ART Grainy Film I with the colour carrier on (main_startmode.c).
 */
#ifndef _MAIN_STARTMODE_H
#define _MAIN_STARTMODE_H

#include <stdint.h>
#include <fenykl.h>

#if FENYKL_HAS_PMODE
extern int32_t main_startmode_sel;

/* plugin task */
void main_startmode_tick(void);
void main_startmode_status(void);
void main_startmode_set_level(unsigned int level);
#else
static inline void main_startmode_tick(void)
{
}

static inline void main_startmode_status(void)
{
}

static inline void main_startmode_set_level(unsigned int level)
{
	(void)level;
}
#endif

#endif
