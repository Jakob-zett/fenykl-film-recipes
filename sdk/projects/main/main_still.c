/*
 * main: "a photo is in flight", for the Button Function actions (E-M10 II v1.4).
 *
 * Camera run 5 (olympus-e120-lab e120_lab/CAMERA-RUN-5.md, 25.11.2026): the camera builds a still's
 * colour configuration some 0.5 to 1.4 s after the shutter, from the Muted words, tone curve and the
 * grain and tint state as they are at that moment. A "Next recipe" press inside that window gave
 * the photo just taken the next recipe's colours, while its EXIF (written at the shutter) named
 * the old one: PB250076 (Reala 100, grey as Acros 100) and PB250077 (Acros 100, colour as Stock).
 *
 * The still path holds its raw frame in the PRIM image pool until the frame is developed
 * (body.h fenykl_shot_cond: pool_used, the in-use mask without the reserve). main_fn.c holds Fn
 * presses while a frame is in flight and for STILL_MARGIN after, then applies them, so a photo
 * keeps the recipe it was taken with, colours and name alike. Each flight is logged with its
 * length, for the next camera run to check against the configuration times.
 *
 * Reads only; writes nothing.
 */
#include "main.h"
#include "main_still.h"
#include <body.h>
#include <fenykl.h>

#if MAIN_FN		/* with main_fn.c: the shot capability gives the PRIM mask */
FENYKL_LOG_MODULE(main_still_log, "still", FENYKL_LOG_INFO);

#define STILL_MARGIN (200u / MAIN_TICK_MS)	/* ticks held after the last frame is free */

static struct {
	uint32_t ticks, since, free_at;
	uint32_t mask;			/* in-use mask at the start of the flight */
	uint32_t flights, longest_ms;
	bool inflight, busy;
} still_st;

bool main_still_step(uint32_t used)
{
	still_st.ticks++;
	if (used) {
		if (!still_st.inflight) {
			still_st.inflight = true;
			still_st.since = still_st.ticks;
			still_st.mask = used;
			still_st.flights++;
		}
		still_st.free_at = 0;
		return true;
	}
	if (still_st.inflight) {
		uint32_t ms = (still_st.ticks - still_st.since) * MAIN_TICK_MS;

		still_st.inflight = false;
		still_st.free_at = still_st.ticks + STILL_MARGIN;
		if (!still_st.free_at)
			still_st.free_at = 1;
		if (ms > still_st.longest_ms)
			still_st.longest_ms = ms;
		fenykl_log_info(&main_still_log, "photo in flight %u ms (mask %08x)", ms, still_st.mask);
	}
	if (still_st.free_at && (int32_t)(still_st.ticks - still_st.free_at) < 0)
		return true;
	still_st.free_at = 0;
	return false;
}

void main_still_tick(void)
{
	struct fenykl_shot_cond c;

	fenykl_shot_cond(&c);
	still_st.busy = main_still_step(c.pool_used);
}

bool main_still_busy(void)
{
	return still_st.busy;
}

void main_still_status(void)
{
	fenykl_log_info(&main_still_log, "photos in flight %u, longest %u ms, now %d", still_st.flights,
			still_st.longest_ms, still_st.busy);
}

void main_still_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_still_log, level);
}
#endif
