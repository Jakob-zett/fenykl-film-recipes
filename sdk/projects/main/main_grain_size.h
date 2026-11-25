/*
 * main: option "Grain size": coarser ART grain through the texture job's own resizer
 * (main_grain_size.c, main_grain_size_stub.S).
 */
#ifndef _MAIN_GRAIN_SIZE_H
#define _MAIN_GRAIN_SIZE_H

#include <log.h>

extern int32_t main_grain_size_sel;
extern struct fenykl_log_module main_grain_size_log;
extern const struct fenykl_cfg_group main_grp_look;

/* plugin task */
void main_grain_size_start(void);
void main_grain_size_tick(void);
void main_grain_size_set_level(unsigned int level);
void main_grain_size_status(void);

#endif
