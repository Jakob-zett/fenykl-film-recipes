/*
 * main: the "Next look" action of the Button Function entry (main_fn.c) and its HUD element. A
 * press in live view sets the option "Muted look" (main_look.c) to the next recipe, through
 * fenykl_cfg_set like the settings tab, so the menu, the log and the saved file follow; "Test" is
 * skipped. The element shows the new look's name for ACT_LOOK_SHOW_MS in the middle of the live
 * view, then hides. Each press is done at once (start() returns non-zero: never busy), so presses
 * in a row step through the looks.
 *
 * "Next recipe" (act_recipe.c) shows its names in the same element (act_look_show).
 *
 * The option "Recipe name" (HUD group) also shows what is set without a press: the film recipe's
 * name when the five Look options match one (act_recipe_find), else the look's. Brief: for
 * ACT_LOOK_SHOW_MS whenever the live view starts (power-on, back from menu or playback) and whenever
 * the name changes; Always: for as long as the live view runs; Off: only after a press.
 *
 * The recipe reaches photos once the camera rebuilds its colour configuration: today after a
 * picture mode change (olympus-e120-lab e120_lab/RECIPES.md), or by the "Auto update" option once
 * that exists.
 */
#include "main.h"
#include "main_layout.h"
#include "main_look.h"
#include "main_roll.h"
#include <body.h>
#include <fenykl.h>

#define ACT_LOOK_SHOW_MS 2500u
#define ACT_LOOK_SKIP 1		/* "Test": the diagnostic recipe, not a look */

extern const struct fenykl_cfg_opt fenykl_cfg_main_look_sel;

enum { ACT_NAME_BRIEF, ACT_NAME_ALWAYS, ACT_NAME_OFF };
static const char *const act_name_modes[] = { "Brief", "Always", "Off" };

FENYKL_CFG_ENUM(act_look_name_mode, "main.look.name", "Recipe name", &main_grp_hud, ACT_NAME_BRIEF,
		act_name_modes);

FENYKL_LOG_MODULE(act_look_log, "lookfn", FENYKL_LOG_INFO);

struct act_look_state {
	struct fenykl_hud_elem elem;
	uint32_t hide_tick;	/* tick count at which to hide; 0 = hidden */
	uint32_t ticks;
	uint32_t presses, refused;
	const char *drawn;	/* the name last drawn, NULL while hidden */
	const char *last;	/* what was set at the last live-view tick */
	char msg[FENYKL_HUD_TEXT_MAX + 1];	/* act_look_msg's text while it is shown */
	bool started, lv;
	bool showing_msg;	/* drawn is msg: kept until its time is up */
};

static struct act_look_state act_look_st = {
	.elem = {
		.x = MAIN_LAYOUT_LOOK_X,
		.y = MAIN_LAYOUT_LOOK_Y,
		.w = MAIN_LAYOUT_LOOK_W,
		.h = FENYKL_HUD_LINE_H,
		.bg = FENYKL_HUD_TRANSLUCENT,
		.align = FENYKL_HUD_CENTER,
		.style = FENYKL_HUD_PLAIN,
		.ink = FENYKL_HUD_WHITE,
	},
};

/* The next recipe after cur, wrapping, skipping ACT_LOOK_SKIP; max is the option's last index. */
int act_look_next(int cur, int max)
{
	int n = cur;

	if (max < 1)
		return 0;
	do
		n = n >= max || n < 0 ? 0 : n + 1;
	while (n == ACT_LOOK_SKIP && max > ACT_LOOK_SKIP);
	return n;
}

static bool act_look_claim(void)
{
	return fenykl_gui_live_view();
}

/* What is set now: the matching film recipe's name, else the look's. */
const char *act_look_current(void)
{
	int r = act_recipe_find();
	int s = main_look_sel;

	if (r >= 0)
		return act_recipes[r].name;
	if (s < 0 || s > fenykl_cfg_main_look_sel.max)
		s = 0;
	return fenykl_cfg_main_look_sel.names[s];
}

/* Draws name (at most FENYKL_HUD_TEXT_MAX characters) and sets its time: ACT_LOOK_SHOW_MS, or
   until the live view ends when keep. */
static void act_look_draw(const char *name, bool keep)
{
	struct act_look_state *st = &act_look_st;
	char text[FENYKL_HUD_TEXT_MAX + 1];
	unsigned int i;
	int r;

	if (!st->started)
		return;
	for (i = 0; i < FENYKL_HUD_TEXT_MAX && name[i]; i++)
		text[i] = name[i];
	text[i] = 0;
	r = fenykl_hud_text(&st->elem, text);
	if (r) {
		if (st->refused++ == 0)
			fenykl_log_warn(&act_look_log, "name not drawn: %d", r);
		return;
	}
	st->drawn = name;
	st->showing_msg = false;
	if (keep) {
		st->hide_tick = 0;
		return;
	}
	st->hide_tick = st->ticks + ACT_LOOK_SHOW_MS / MAIN_TICK_MS;
	if (!st->hide_tick)
		st->hide_tick = 1;
}

/* Shows name: for ACT_LOOK_SHOW_MS, or until the live view ends with "Recipe name" Always; plugin
   task. Shared with "Next recipe" (act_recipe.c). */
void act_look_show(const char *name)
{
	act_look_draw(name, act_look_name_mode == ACT_NAME_ALWAYS);
}

/* Shows text (copied) for ACT_LOOK_SHOW_MS whatever "Recipe name" says; the recipe's name does not
   replace it before its time is up. Plugin task; for "Film roll" (main_roll.c). */
void act_look_msg(const char *text)
{
	struct act_look_state *st = &act_look_st;
	unsigned int i;

	for (i = 0; i < FENYKL_HUD_TEXT_MAX && text[i]; i++)
		st->msg[i] = text[i];
	st->msg[i] = 0;
	act_look_draw(st->msg, false);
	st->showing_msg = st->drawn == st->msg;
}

static void act_look_hide(void)
{
	struct act_look_state *st = &act_look_st;

	if (st->drawn)
		fenykl_hud_hide(&st->elem);
	st->drawn = NULL;
	st->hide_tick = 0;
	st->showing_msg = false;
}

static int act_look_start(uint32_t press_us)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_look_sel;
	int next;
	int r;

	(void)press_us;
	if (!main_roll_fn_gate())
		return 1;	/* a roll is running: refused, not busy */
	next = act_look_next(main_look_sel, o->max);
	r = fenykl_cfg_set(o, next);
	act_look_st.presses++;
	fenykl_log_info(&act_look_log, "look -> %s: %d", o->names[main_look_sel], r);
	act_look_show(o->names[main_look_sel]);
	return 1;	/* done: not busy */
}

static bool act_look_step(void)
{
	return false;
}

static void act_look_status(void)
{
	fenykl_log_info(&act_look_log, "next look: presses %u refused %u", act_look_st.presses,
			act_look_st.refused);
}

const struct main_fn_act act_look = {
	.name = "Next look",
	.help = "(Fenykl) Next Muted look recipe",
	.log = &act_look_log,
	.claim = act_look_claim,
	.start = act_look_start,
	.step = act_look_step,
	.status = act_look_status,
};

/* --- the name element, a HUD feature ---------------------------------------------------------- */

static int feat_look_start(void)
{
	int r = fenykl_hud_add(&act_look_st.elem);

	act_look_st.started = r == 0;
	return r;
}

static void feat_look_tick(void)
{
	struct act_look_state *st = &act_look_st;
	bool lv = fenykl_gui_live_view(), entered = lv && !st->lv;
	const char *now;

	st->ticks++;
	st->lv = lv;
	if (st->hide_tick && (int32_t)(st->ticks - st->hide_tick) >= 0)
		act_look_hide();
	if (!lv || st->showing_msg)
		return;
	now = act_look_current();
	switch (act_look_name_mode) {
	case ACT_NAME_ALWAYS:
		if (now != st->drawn || st->hide_tick)
			act_look_show(now);
		break;
	case ACT_NAME_BRIEF:
		if (entered || (st->drawn && now != st->drawn) || (!st->drawn && now != st->last))
			act_look_show(now);
		break;
	default:	/* Off: a name left from Always goes; one shown after a press keeps its time */
		if (st->drawn && !st->hide_tick)
			act_look_hide();
		break;
	}
	st->last = now;
}

static void feat_look_stop(void)
{
	act_look_hide();
}

static void feat_look_status(void)
{
}

const struct main_feat feat_look = {
	.name = "look",
	.log = &act_look_log,
	.period = 1,
	.start = feat_look_start,
	.tick = feat_look_tick,
	.stop = feat_look_stop,
	.status = feat_look_status,
};
