/*
 * main: option "Grain": colour grain on the ART filter Grainy Film with the Muted look's colours and
 * tone (main_grain.c, main_grain_stub.S).
 */
#ifndef _MAIN_GRAIN_H
#define _MAIN_GRAIN_H

#include <log.h>

extern int32_t main_grain_sel;
extern struct fenykl_log_module main_grain_log;
extern const struct fenykl_cfg_group main_grp_look;

/* plugin task */
void main_grain_start(void);
void main_grain_tick(void);
void main_grain_set_level(unsigned int level);
void main_grain_status(void);

#endif
