/*
 * main: option "Tint": per-channel RGB gamma curves (tone-dependent colour, e.g. Classic Neg's cool
 * shadows and warm highlights) on the Grainy Film colour carrier of "Grain" (main_tint.c,
 * main_tint_stub.S).
 */
#ifndef _MAIN_TINT_H
#define _MAIN_TINT_H

#include <log.h>

extern int32_t main_tint_sel;
extern struct fenykl_log_module main_tint_log;
extern const struct fenykl_cfg_group main_grp_look;

/* plugin task */
void main_tint_start(void);
void main_tint_tick(void);
void main_tint_set_level(unsigned int level);
void main_tint_status(void);

#endif
