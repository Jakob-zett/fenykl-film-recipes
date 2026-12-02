/*
 * main: trap focus (page "Focus"). With "Trap focus" on Show or Shoot, in MF stills live view
 * while the own contrast client runs (sdk/docs/afc.md), the trigger (main_trap.c) follows the
 * focus meter's level of the metered area and the tag "TRAP" (second column, under the film roll
 * counter) turns from white to green for TRAP_SHOW_MS each time it fires: the subject has just
 * come into focus. Show presses nothing. Shoot also asks the shutter release library
 * (sdk/docs/release.md) for one still: half press, full press once TAKE is ready, both released.
 * Not while pre-capture is armed or busy (it would take our half press for the user's), not
 * outside stills live view or in movie. The half press detaches the own client: the trap disarms
 * as the still is taken and arms again with a new baseline. After a release failure the tag turns
 * yellow and Shoot stays inert until Trap focus is set to another mode and back. Shoot is not run
 * on the camera yet.
 *
 * "Trap sens" Low/Mid/High sets the rise the peak needs over the baseline (main_trap_cfgs). The
 * client detaches at any half press (afc gate 0x010), so the trap is armed only while the shutter
 * button is up. Each trigger logs its last levels, the baseline and the peak, for tuning.
 */
#include <body.h>
#include "main.h"
#include "main_fmeter.h"
#include "main_trap.h"
#if FENYKL_HAS_RELEASE
#include <release.h>
#endif
#if FENYKL_HAS_PRECAP
#include <precap.h>
#endif

#define TRAP_SHOW_MS 1000u	/* green after a trigger */
#define TRAP_TEXT "TRAP"
#define TRAP_SHORT "TR"		/* if TRAP_TEXT does not fit the element */

enum { TRAP_OFF, TRAP_SHOW, TRAP_SHOOT };
#if FENYKL_HAS_RELEASE
static const char *const trap_modes[] = { "Off", "Show", "Shoot" };
#else
static const char *const trap_modes[] = { "Off", "Show" };
#endif
static const char *const trap_sens_names[] = { "Low", "Mid", "High" };
_Static_assert(sizeof(trap_sens_names) / sizeof(trap_sens_names[0]) ==
	       sizeof(main_trap_cfgs) / sizeof(main_trap_cfgs[0]), "one setting per name");

static FENYKL_LOG_MODULE(feat_trap_log, "trap", FENYKL_LOG_INFO);

static FENYKL_CFG_GROUP(feat_trap_grp, "Focus", 5);
FENYKL_CFG_ENUM(feat_trap_mode, "main.trap.mode", "Trap focus", &feat_trap_grp, TRAP_OFF,
		trap_modes);
FENYKL_CFG_ENUM(feat_trap_sens, "main.trap.sens", "Trap sens", &feat_trap_grp, 1, trap_sens_names);

enum trap_tag { TRAP_TAG_NONE, TRAP_TAG_ARMED, TRAP_TAG_FIRED, TRAP_TAG_FAILED };

static const uint8_t trap_inks[][3] = {
	FENYKL_HUD_WHITE, FENYKL_HUD_WHITE, FENYKL_HUD_GREEN, FENYKL_HUD_YELLOW,
};

struct feat_trap_state {
	struct fenykl_hud_elem elem;
	struct main_trap trap;
	const char *text;		/* TRAP_TEXT or TRAP_SHORT */
	enum trap_tag shown;
	uint32_t now;			/* ms, MAIN_TICK_MS per tick */
	uint32_t green_until;		/* ms; 0 = none */
	uint32_t samples, refused;
	uint32_t shoots, shoot_refused;	/* Shoot: stills asked for, not asked (gate or library) */
	int mode;			/* the last tick's mode */
	bool armed;
};

static struct feat_trap_state feat_trap_st = {
	.elem = {
		.x = MAIN_LAYOUT_TRAP_X,
		.y = MAIN_LAYOUT_TRAP_Y,
		.w = MAIN_LAYOUT_TRAP_W,
		.h = FENYKL_HUD_LV_LINE_H,
		.bg = MAIN_LAYOUT_BG,
		.align = MAIN_LAYOUT_ALIGN,
		.style = MAIN_LAYOUT_STYLE,
		.ink = FENYKL_HUD_WHITE,
	},
	.text = TRAP_TEXT,
};

bool feat_trap_on(void)
{
	return feat_trap_mode != TRAP_OFF;
}

static int feat_trap_start(void)
{
	struct feat_trap_state *st = &feat_trap_st;
	int w = fenykl_hud_text_width(MAIN_LAYOUT_STYLE, TRAP_TEXT);
	int r;

	if (w < 0) {
		fenykl_log_err(&feat_trap_log, "text width %d: no usable font", w);
		return w;
	}
	if (w + FENYKL_HUD_LV_MARGIN > st->elem.w) {
		st->text = TRAP_SHORT;
		fenykl_log_warn(&feat_trap_log, "%d px tag does not fit %d px: \"%s\"", w, st->elem.w,
				TRAP_SHORT);
	}
	r = fenykl_hud_add(&st->elem);
	if (r) {
		fenykl_log_err(&feat_trap_log, "hud add %d", r);
		return r;
	}
#if FENYKL_HAS_RELEASE
	/* without the task Shoot only refuses; Show keeps working */
	if (fenykl_release_start())
		fenykl_log_err(&feat_trap_log, "no shutter release task: Shoot is inert");
#endif
	return 0;
}

/* The last levels, the baseline and the peak of a trigger, in log2 hundredths. */
static void feat_trap_log_trigger(const struct main_trap *t)
{
	int32_t c[MAIN_TRAP_TRACE];

	for (unsigned int i = 0; i < MAIN_TRAP_TRACE; i++)
		c[i] = t->trace[i] * 100 / MAIN_FMETER_LOG2_ONE;
	fenykl_log_info(&feat_trap_log, "trigger #%u (%s): base %d peak %d (log2 x100)",
			t->triggers, t->settled ? "settled" : "passed",
			t->base * 100 / MAIN_FMETER_LOG2_ONE, t->peak * 100 / MAIN_FMETER_LOG2_ONE);
	for (unsigned int i = 0; i + 3 < MAIN_TRAP_TRACE; i += 4)
		fenykl_log_info(&feat_trap_log, "  %d %d %d %d", c[i], c[i + 1], c[i + 2], c[i + 3]);
}

static void feat_trap_draw(enum trap_tag tag)
{
	struct feat_trap_state *st = &feat_trap_st;
	int r;

	if (tag == st->shown)
		return;
	if (tag == TRAP_TAG_NONE) {
		fenykl_hud_hide(&st->elem);
		st->shown = tag;
		return;
	}
	for (unsigned int i = 0; i < 3; i++)
		st->elem.ink[i] = trap_inks[tag][i];
	r = fenykl_hud_text(&st->elem, st->text);
	if (r) {
		/* retried every tick: log the first only */
		if (st->refused++ == 0)
			fenykl_log_warn(&feat_trap_log, "tag not drawn: %d", r);
		return;
	}
	st->shown = tag;
}

#if FENYKL_HAS_RELEASE
/* Why Shoot may not take a still now, NULL if it may. */
static const char *feat_trap_shoot_gate(void)
{
	if (!fenykl_gui_live_view())
		return "not in live view";
	if (fenykl_cnt_movie())
		return "movie";
#if FENYKL_HAS_PRECAP
	if (fenykl_precap_state() != FENYKL_PRECAP_OFF)
		return "pre-capture armed";
#endif
	return NULL;
}

/* Shoot: one still for this trigger. */
static void feat_trap_shoot(void)
{
	struct feat_trap_state *st = &feat_trap_st;
	const char *why = feat_trap_shoot_gate();
	int r = FENYKL_RELEASE_ENOTASK;

	if (!why) {
		r = fenykl_release_shoot();
		if (!r) {
			st->shoots++;
			fenykl_log_info(&feat_trap_log, "shoot #%u", st->shoots);
			return;
		}
	}
	st->shoot_refused++;
	fenykl_log_warn(&feat_trap_log, "no shot: %s (%d)", why ? why : "release refused", r);
}

/* Shoot's tag after a release failure; leaving Shoot clears the failure. */
static bool feat_trap_failed(int mode)
{
	struct feat_trap_state *st = &feat_trap_st;
	bool failed = fenykl_release_state() == FENYKL_RELEASE_FAILED;

	if (mode != st->mode) {
		if (st->mode == TRAP_SHOOT && failed) {
			fenykl_release_clear();
			fenykl_log_info(&feat_trap_log, "release failure cleared");
		}
		st->mode = mode;
	}
	return mode == TRAP_SHOOT && failed;
}
#else
static void feat_trap_shoot(void)
{
}

static bool feat_trap_failed(int mode)
{
	(void)mode;
	return false;
}
#endif

static void feat_trap_tick(void)
{
	struct feat_trap_state *st = &feat_trap_st;
	const struct main_trap_cfg *cfg;
	int32_t level;
	bool armed, failed;
	int sens = feat_trap_sens, mode = feat_trap_mode;

	st->now += MAIN_TICK_MS;
	failed = feat_trap_failed(mode);
	armed = feat_trap_on() && feat_fmeter_mf_armed();
	if (armed != st->armed) {
		st->armed = armed;
		main_trap_reset(&st->trap);
		fenykl_log_dbg(&feat_trap_log, "%s", armed ? "armed" : "disarmed");
	}
	if (!armed) {
		st->green_until = 0;
		feat_trap_draw(TRAP_TAG_NONE);
		return;
	}
	if (sens < 0 || sens > 2)
		sens = 1;
	cfg = &main_trap_cfgs[sens];
	if (feat_fmeter_mf_level(&level)) {
		st->samples++;
		if (main_trap_step(&st->trap, level, st->now, cfg)) {
			feat_trap_log_trigger(&st->trap);
			if (mode == TRAP_SHOOT && !failed)
				feat_trap_shoot();
			st->green_until = st->now + TRAP_SHOW_MS;
			if (!st->green_until)
				st->green_until = 1;
		}
	}
	if (st->green_until && (int32_t)(st->now - st->green_until) >= 0)
		st->green_until = 0;
	feat_trap_draw(st->green_until ? TRAP_TAG_FIRED : failed ? TRAP_TAG_FAILED : TRAP_TAG_ARMED);
}

static void feat_trap_stop(void)
{
	feat_trap_draw(TRAP_TAG_NONE);
}

static void feat_trap_status(void)
{
	const struct feat_trap_state *st = &feat_trap_st;

	fenykl_log_info(&feat_trap_log, "Trap focus %s sens %s: armed %d",
			trap_modes[feat_trap_mode], trap_sens_names[feat_trap_sens], st->armed);
	fenykl_log_info(&feat_trap_log, "  samples %u triggers %u starts %u", st->samples,
			st->trap.triggers, st->trap.starts);
	if (st->refused)
		fenykl_log_warn(&feat_trap_log, "  tag refused %u", st->refused);
#if FENYKL_HAS_RELEASE
	fenykl_log_info(&feat_trap_log, "  shoots %u not shot %u", st->shoots, st->shoot_refused);
	fenykl_release_status();
#endif
}

const struct main_feat feat_trap = {
	.name = "trap",
	.log = &feat_trap_log,
	.period = 1,
	.start = feat_trap_start,
	.tick = feat_trap_tick,
	.stop = feat_trap_stop,
	.status = feat_trap_status,
};
