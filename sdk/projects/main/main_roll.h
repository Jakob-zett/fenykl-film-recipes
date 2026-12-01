/*
 * main: option "Film roll", a roll of film in the camera (main_roll.c).
 */
#ifndef _MAIN_ROLL_H
#define _MAIN_ROLL_H

#include <stdbool.h>
#include <stdint.h>
#include <log.h>
#include "main.h"

#define MAIN_ROLL_FRAME_MAX 99		/* "Roll frame" stops here (frames past a full roll count on) */

extern int32_t main_roll_len_sel;	/* "Film roll": index into main_roll_lens, 0 = Off */
extern int32_t main_roll_frame;		/* "Roll frame": frames taken on the roll in the camera */
extern struct fenykl_log_module main_roll_log;

/* What the module holds, for the status log and the tests. */
struct main_roll_stats {
	uint32_t frames;		/* frames counted while a roll was in */
	uint32_t skipped;		/* new frames not counted (screenshot or movie) */
	uint32_t rolls;			/* rolls loaded by a Fn press on a full roll */
	uint32_t locked;		/* Fn presses refused while the roll was running */
	uint32_t resets;		/* rolls started by a change of "Film roll" */
};

#if MAIN_FN
/* plugin task */
void main_roll_start(void);
/* Every plugin tick: reads the PRIM in-use mask; skip = a screenshot holds a PRIM block. */
void main_roll_tick(bool skip);

/* The roll's length in frames, 0 = Off. */
unsigned int main_roll_len(void);
/* A roll is in and it is full (frame >= length). */
bool main_roll_full(void);
/* A roll is in, its first frame is taken and it is not full: recipes stay as they are. */
bool main_roll_locked(void);

/*
 * The Fn actions "Next look" and "Next recipe", before they change anything: true = go on. On a
 * running roll (main_roll_locked) the press is refused and "Film n/len" is shown in the name box;
 * on a full roll it loads a new one (frame 0) and goes on, so the press picks the new roll's
 * recipe; without a roll or before its first frame it just goes on.
 */
bool main_roll_fn_gate(void);

/* One tick with the PRIM in-use mask used: 1 if a new frame came in (a bit that was clear), else
   0. skip: a new frame is not counted (the mask is still followed). For the tests. */
int main_roll_step(uint32_t used, bool skip);
/* The counter text for len and frame: "12/36" (long) or "12" (short), at most 5 characters. */
void main_roll_text(char *buf, unsigned int frame, unsigned int len, bool shrt);
void main_roll_get_stats(struct main_roll_stats *st);
#else
/* No Fn actions or PRIM mask on this body: no roll. */
static inline void main_roll_start(void)
{
}

static inline bool main_roll_fn_gate(void)
{
	return true;
}
#endif

#endif
