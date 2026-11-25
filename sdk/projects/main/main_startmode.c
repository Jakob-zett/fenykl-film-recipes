/*
 * main: option "Start mode" (E-M10 II v1.4, Look group, default Off).
 *
 * FilmMode: once per power-on, when the live view is up and the mode dial is on P, A, S or M, the
 * picture mode is set to ART Grainy Film I unless it already is Grainy Film I or II, and "Grain" is
 * taken off Off (the recipe's level for the current look, else None), so the film recipes
 * (act_recipe.c) apply from the first photo and the picture is in colour, not stock black and white.
 * On ART, SCN, movie, iAUTO or Photo Story nothing is done: the dial wins. Everything is logged.
 *
 * The picture mode is written the way the firmware writes it, through its public setting write
 * (body.h fenykl_pmode_set: on the E-M10 II firmware.toml setting_set 0x6029C270, setting 111 =
 * 0x6F, API value 12 = Grainy Film I) and read back (fenykl_pmode_get). olympus-e120-lab e120_lab/START-MODE.md, start_mode.py (on the
 * exact 1.4 main, building on mode_capture.py): the write runs to completion with the setting
 * layer's semaphore and memory exclusion, reaches the per-mode hook 0x602A0CD6 with
 * api_rec_Notify_Rec_Mode_Change and the change listeners (one only logs, the other queues a list
 * of ids without 0x6F and posts to its task), and a capture afterwards carries key 0x01010068.
 * Writing the value the setting already has changes no data, so it is not used as a refresh.
 *
 * Call context: this plugin task on CPU0, between the GUI's own edits (the setting layer takes its
 * semaphore; the menu and the live-view control panel change the picture mode the same way while
 * the live view runs). Only once per boot, never again after the user changed anything: the
 * camera never fights the user's choice.
 */
#include "main.h"
#include "main_startmode.h"
#include "main_look.h"
#include "main_grain.h"
#include <body.h>
#include <fenykl.h>

FENYKL_LOG_MODULE(main_startmode_log, "start", FENYKL_LOG_INFO);

#define START_PMODE_GRAINY_I FENYKL_PMODE_GRAINY_I
#define START_PMODE_GRAINY_II FENYKL_PMODE_GRAINY_II
#define START_SETTLE (1000u / MAIN_TICK_MS)	/* live view shown this long before the edit */
#define START_GIVE_UP (60000u / MAIN_TICK_MS)	/* no live view by then: nothing done */
#define START_GRAIN_OFF 0
#define START_GRAIN_NONE 1		/* main_grain.c grain_names: Off, None, Weak, ... */

static const char *const start_names[] = { "Off", "FilmMode" };

FENYKL_CFG_ENUM(main_startmode_sel, "main.start", "Start mode", &main_grp_look, 0, start_names);

extern const struct fenykl_cfg_opt fenykl_cfg_main_grain_sel;

enum start_result {
	START_WAITING, START_OFF, START_NO_LV, START_DIAL, START_KEPT, START_SET, START_FAILED,
};

static struct {
	uint32_t ticks, lv;		/* plugin ticks; ticks the live view has been shown in a row */
	enum start_result result;
	uint32_t dial, before, after;
	int grain_from, grain_to;
} start_st = { .grain_from = -1, .grain_to = -1 };

/* "Grain" for the current look: the first film recipe with this look and a grain level, else None. */
static int start_grain_level(void)
{
	int look = main_look_sel;

	for (unsigned int i = 0; i < act_recipe_count; i++)
		if (act_recipes[i].look == look && look != 0 && act_recipes[i].grain != START_GRAIN_OFF)
			return act_recipes[i].grain;
	return START_GRAIN_NONE;
}

static void start_grain(void)
{
	int now = main_grain_sel;

	if (now != START_GRAIN_OFF)
		return;
	int want = start_grain_level();
	int r = fenykl_cfg_set(&fenykl_cfg_main_grain_sel, want);

	start_st.grain_from = now;
	start_st.grain_to = r == 0 ? want : -1;
	fenykl_log_info(&main_startmode_log, "grain %s -> %s: %d", fenykl_cfg_main_grain_sel.names[now],
			fenykl_cfg_main_grain_sel.names[want], r);
}

static void start_run(void)
{
	start_st.dial = fenykl_dial();
	if (!fenykl_dial_pasm(start_st.dial)) {
		start_st.result = START_DIAL;
		fenykl_log_info(&main_startmode_log, "dial %u is not P/A/S/M: nothing done", start_st.dial);
		return;
	}
	start_st.before = fenykl_pmode_get();
	if (start_st.before == START_PMODE_GRAINY_I || start_st.before == START_PMODE_GRAINY_II) {
		start_st.result = START_KEPT;
		start_st.after = start_st.before;
		fenykl_log_info(&main_startmode_log, "dial %u, picture mode %u: already Grainy Film",
				start_st.dial, start_st.before);
	} else {
		fenykl_pmode_set(START_PMODE_GRAINY_I);
		start_st.after = fenykl_pmode_get();
		start_st.result = start_st.after == START_PMODE_GRAINY_I ? START_SET : START_FAILED;
		fenykl_log_info(&main_startmode_log, "dial %u, picture mode %u -> %u (read back %u)",
				start_st.dial, start_st.before, START_PMODE_GRAINY_I, start_st.after);
		if (start_st.result == START_FAILED) {
			fenykl_log_err(&main_startmode_log, "picture mode not set: grain left alone");
			return;
		}
	}
	start_grain();
}

/*
 * Settings watch (diagnosis, olympus-e120-lab e120_lab/CAMERA-RUN-6.md run 9): the settings the
 * picture-mode refresh resets together (EDIT-REFRESH.md: the 19-value block of 0x602a38c1) and 111,
 * read with the public getter once a second, every change logged. Finds the setting of the ART effect
 * "Pin-Hole", which Grainy Film needs for its vignette mask. Reads only.
 */
#define START_WATCH_TICKS (1000u / MAIN_TICK_MS)

static const uint16_t start_watch_ids[] = { 111, 8, 7, 59, 130, 131, 105, 967, 307, 362, 394, 395,
					     396, 424, 425, 593, 594, 666, 667, 397 };

#define START_WATCH_N (sizeof(start_watch_ids) / sizeof(start_watch_ids[0]))

static struct {
	uint32_t val[START_WATCH_N];
	uint32_t ticks, changes;
	bool read;
} start_watch;

static void start_watch_tick(void)
{
	if (start_watch.ticks++ % START_WATCH_TICKS)
		return;
	for (unsigned int i = 0; i < START_WATCH_N; i++) {
		uint32_t v = fenykl_setting_get(start_watch_ids[i]);

		if (start_watch.read && v == start_watch.val[i])
			continue;
		if (start_watch.read) {
			start_watch.changes++;
			fenykl_log_info(&main_startmode_log, "setting %u: %u -> %u", start_watch_ids[i],
					start_watch.val[i], v);
		} else {
			fenykl_log_info(&main_startmode_log, "setting %u = %u", start_watch_ids[i], v);
		}
		start_watch.val[i] = v;
	}
	start_watch.read = true;
}

void main_startmode_tick(void)
{
	start_watch_tick();
	if (start_st.result != START_WAITING)
		return;
	start_st.ticks++;
	start_st.lv = fenykl_gui_live_view() ? start_st.lv + 1u : 0u;
	if (start_st.lv >= START_SETTLE) {
		/* read only now: a saved option may be loaded late (cfg's saver, card gate) */
		if (!*(volatile int32_t *)&main_startmode_sel)
			start_st.result = START_OFF;	/* decided at power-on only */
		else
			start_run();
		return;
	}
	if (start_st.ticks >= START_GIVE_UP) {
		start_st.result = START_NO_LV;
		fenykl_log_warn(&main_startmode_log, "no live view after %u s: nothing done",
				START_GIVE_UP * MAIN_TICK_MS / 1000u);
	}
}

void main_startmode_status(void)
{
	fenykl_log_info(&main_startmode_log, "start %s: result %d, dial %u", start_names[main_startmode_sel],
			start_st.result, start_st.dial);
	fenykl_log_info(&main_startmode_log, "  picture mode %u -> %u, grain %d -> %d", start_st.before,
			start_st.after, start_st.grain_from, start_st.grain_to);
}

void main_startmode_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_startmode_log, level);
}
