/*
 * main: option "Muted look": recipe H/S/L tables for the stock Picture Mode Muted (main_look.c).
 */
#ifndef _MAIN_LOOK_H
#define _MAIN_LOOK_H

#include <log.h>

extern int32_t main_look_sel;
extern struct fenykl_log_module main_look_log;

/* plugin task */
void main_look_start(void);
void main_look_tick(void);
void main_look_set_level(unsigned int level);
void main_look_status(void);
/* The selected recipe's white-balance gains (Q12, 4096 = none), for the R/B-swap registry work. */
int32_t main_look_wb_gain_r(void);
int32_t main_look_wb_gain_b(void);

#endif
