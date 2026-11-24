/*
 * main: option "Grain diag": which core runs the Grainy Film colour chain (main_diag.c).
 */
#ifndef _MAIN_DIAG_H
#define _MAIN_DIAG_H

#include <log.h>

extern int32_t main_diag_on;
extern struct fenykl_log_module main_diag_log;
extern const struct fenykl_cfg_group main_grp_look;

/* plugin task */
void main_diag_start(void);
void main_diag_tick(void);
void main_diag_set_level(unsigned int level);
void main_diag_status(void);

#endif
