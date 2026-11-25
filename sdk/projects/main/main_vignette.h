/*
 * main: option "Vignette": strength of the firmware's vignette (shading) masks (main_vignette.c).
 */
#ifndef _MAIN_VIGNETTE_H
#define _MAIN_VIGNETTE_H

#include <log.h>

extern int32_t main_vignette_sel;
extern struct fenykl_log_module main_vignette_log;
extern const struct fenykl_cfg_group main_grp_look;

/* plugin task */
void main_vignette_start(void);
void main_vignette_tick(void);
void main_vignette_set_level(unsigned int level);
void main_vignette_status(void);

#endif
