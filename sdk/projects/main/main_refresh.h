/*
 * main: option "Auto update" (Look group, default Off): a changed look is put in place at the next
 * plugin tick instead of the next periodic check (main_refresh.c).
 */
#ifndef _MAIN_REFRESH_H
#define _MAIN_REFRESH_H

#include <stdbool.h>
#include <stdint.h>

extern int32_t main_refresh_auto;

/* Asks for the selected look to be put in place now: descriptor words, tone curve. Any CPU0
   context (an option's on_change, a Button Function action); only records the request, the work
   runs in the plugin task. Does nothing while "Auto update" is Off. */
void main_look_refresh(void);

/* main_look.c, plugin task, once per tick: a refresh is waiting (also counts the ticks). */
bool main_refresh_due(void);
/* main_look.c, plugin task, after a pass that main_refresh_due() asked for: the look is in place
   (words and curve as selected), or not yet (a copy still resting: the next tick tries again). */
void main_refresh_done(bool in_place);

void main_refresh_status(void);
void main_refresh_set_level(unsigned int level);

#endif
