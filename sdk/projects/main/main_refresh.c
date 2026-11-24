/*
 * main: option "Auto update" (E-M10 II v1.4, Look group, default Off).
 *
 * What the firmware does with a changed Muted table (olympus-e120-lab e120_lab/AUTO-UPDATE.md,
 * emulator probe e120_lab/auto_update.py on the exact 1.4 main):
 *   Every still capture constructs a new image job (0x60485CF0) and with it a new 5624-byte
 *   companion whose cached request key is invalid (0x60476CDD writes 0xFF 0xFF 0xFFFF). Its first
 *   colour configuration therefore rebuilds the H/S/L coefficients from the descriptor word
 *   (0x60600CF8 / 0x60600D2C) as it is at that moment; the Muted tone curve and the colour-matrix
 *   bases are read the same way. Only a job that is kept and configured again keeps old H/S/L, and
 *   a picture-mode change Natural -> Muted rebuilds it because the request key differs from the
 *   companion's cached key, not because of a new HSL generation: the generation counter
 *   (0xA1C21644) is only compared for jobs with a parameter block (request +960), which a stock
 *   still job does not have. Bumping it would change nothing.
 *
 * So no firmware state needs poking for photos: a look reaches the next photo once the plugin has
 * stored it. Without this option main_look.c stores it at its next periodic check (every 500 ms);
 * with it, at the next plugin tick (50 ms), and the refresh is logged with the time it took, so a
 * camera run can tell whether a photo taken right after a change already had the new look. The
 * quiet time of a copy (main_look.c LOOK_QUIET) still applies: a request waits for it tick by tick.
 * Nothing is written by this module: it only schedules main_look.c's own checked stores.
 */
#include "main.h"
#include "main_refresh.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_refresh_log, "refresh", FENYKL_LOG_INFO);

#define REFRESH_GIVE_UP (10000u / MAIN_TICK_MS)	/* ticks a request waits before it is dropped */

/* main_look.c */
extern const struct fenykl_cfg_group main_grp_look;

FENYKL_CFG_BOOL(main_refresh_auto, "main.look.auto", "Auto update", &main_grp_look, 0);

static struct {
	volatile uint32_t requests;	/* main_look_refresh while on; written by any CPU0 context */
	uint32_t taken;			/* requests the plugin task has seen */
	uint32_t ticks, since;		/* plugin ticks; tick of the oldest open request */
	bool open;
	uint32_t skipped, done, dropped, waits;
} refresh_st;

void main_look_refresh(void)
{
	if (!*(volatile int32_t *)&main_refresh_auto) {
		refresh_st.skipped++;
		return;
	}
	refresh_st.requests++;		/* one aligned word store: any CPU0 context */
}

bool main_refresh_due(void)
{
	uint32_t req = refresh_st.requests;

	refresh_st.ticks++;
	if (req != refresh_st.taken) {
		refresh_st.taken = req;
		if (!refresh_st.open)
			refresh_st.since = refresh_st.ticks;
		refresh_st.open = true;
	}
	if (refresh_st.open && !*(volatile int32_t *)&main_refresh_auto)
		refresh_st.open = false;	/* switched off meanwhile: periodic path only */
	return refresh_st.open;
}

void main_refresh_done(bool in_place)
{
	uint32_t ms = (refresh_st.ticks - refresh_st.since + 1u) * MAIN_TICK_MS;

	if (!refresh_st.open)
		return;
	if (in_place) {
		refresh_st.open = false;
		refresh_st.done++;
		fenykl_log_info(&main_refresh_log, "look in place %u ms after the change", ms);
		return;
	}
	refresh_st.waits++;
	if (refresh_st.ticks - refresh_st.since >= REFRESH_GIVE_UP) {
		refresh_st.open = false;
		refresh_st.dropped++;
		fenykl_log_warn(&main_refresh_log, "look not in place after %u ms: left to the check", ms);
	}
}

void main_refresh_status(void)
{
	fenykl_log_info(&main_refresh_log, "auto %d: done %u, waits %u, dropped %u",
			main_refresh_auto, refresh_st.done, refresh_st.waits, refresh_st.dropped);
	fenykl_log_info(&main_refresh_log, "  requests %u, skipped (off) %u", refresh_st.requests,
			refresh_st.skipped);
}

void main_refresh_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_refresh_log, level);
}
