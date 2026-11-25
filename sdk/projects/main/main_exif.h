/*
 * main: option "Name in EXIF": the film recipe or look in each photo's EXIF Artist (main_exif.c).
 */
#ifndef _MAIN_EXIF_H
#define _MAIN_EXIF_H

#include <stdbool.h>
#include <log.h>

#define MAIN_EXIF_TEXT 64u		/* Artist field: 63 characters and the NUL */

extern int32_t main_exif_sel;
extern struct fenykl_log_module main_exif_log;
extern const struct fenykl_cfg_group main_grp_look;

/* What the module holds, for the status log and the tests. */
struct main_exif_stats {
	bool installed;			/* Artist registry word holds a copy */
	bool gate;			/* gate and Copyright words hold copies too */
	bool refused;			/* left alone for good (foreign value or a write through a copy) */
	uint32_t installs, removals, texts, cache_fills, cache_repairs, foreign;
};

/* plugin task */
void main_exif_start(void);
void main_exif_tick(void);
void main_exif_set_level(unsigned int level);
void main_exif_status(void);

/* The text written now into buf (MAIN_EXIF_TEXT bytes, NUL-terminated): "fenykl: " and the film
   recipe the Look options hold with its look in brackets, else the "Muted look" name. */
void main_exif_text(char *buf);
void main_exif_get_stats(struct main_exif_stats *st);

#endif
