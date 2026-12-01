/*
 * main: trap focus's trigger, free of firmware calls so that the simulator test runs the real code
 * (main_trap.c). Fed with the focus meter's level of the metered area (main_fmeter.h: log2 of HPF3
 * in 1/256 units) at every tick with a new frame of the own contrast client (MF).
 */
#ifndef _MAIN_TRAP_H
#define _MAIN_TRAP_H

#include <stdbool.h>
#include <stdint.h>

#define MAIN_TRAP_RING 32u		/* samples the baseline is the minimum of (~1.6 s at 20/s) */
#define MAIN_TRAP_TRACE 12u		/* last levels kept for the log of a trigger */
#define MAIN_TRAP_STALE_MS 500u		/* no sample this long: start over */
#define MAIN_TRAP_COOL_MS 2000u		/* after a trigger: no new one */
#define MAIN_TRAP_MIN_SAMPLES 6u	/* samples before the first trigger (a baseline) */
#define MAIN_TRAP_SETTLE 3u		/* samples at the top (no new peak, within drop) that trigger */

/* The trigger's thresholds, 1/256 log2 units (main_fmeter.h scale). */
struct main_trap_cfg {
	int32_t rise;		/* the peak must be this far above the baseline */
	int32_t drop;		/* a level this far below the peak ends the rise: the trigger */
	int32_t floor;		/* the peak must reach at least this level */
};

/* Sensitivity Low, Mid, High: the rise needed (2.5, 1.5, 0.8 log2). */
extern const struct main_trap_cfg main_trap_cfgs[3];

struct main_trap {
	int32_t ring[MAIN_TRAP_RING];	/* last levels, for the baseline */
	int32_t trace[MAIN_TRAP_TRACE];	/* last levels, oldest first once full */
	uint32_t n;			/* samples since the start over */
	uint32_t last_t;		/* ms of the last sample */
	uint32_t cool_until;		/* ms; 0 = none */
	int32_t peak;			/* highest level since the baseline was passed by rise */
	int32_t base;			/* the baseline when the rise started */
	uint32_t top;			/* samples since the peak last rose */
	bool rising;			/* a rise of at least cfg.rise is under way */
	bool settled;			/* the last trigger was a settle, not a drop */
	uint32_t triggers, starts;
};

/* Forgets everything: the next samples build a new baseline. */
void main_trap_reset(struct main_trap *t);

/*
 * One sample at now ms; true = trigger: the level rose at least cfg->rise above the baseline (the
 * minimum of the last MAIN_TRAP_RING samples) to a peak of at least cfg->floor and has now fallen
 * cfg->drop below that peak, i.e. focus has just passed its best, or it stayed within cfg->drop of
 * the peak for MAIN_TRAP_SETTLE samples (the subject stopped in focus). No trigger for
 * MAIN_TRAP_COOL_MS after one; a gap of MAIN_TRAP_STALE_MS starts over.
 */
bool main_trap_step(struct main_trap *t, int32_t level, uint32_t now,
		    const struct main_trap_cfg *cfg);

/* The baseline now (the ring's minimum), for the log. */
int32_t main_trap_base(const struct main_trap *t);

#endif
