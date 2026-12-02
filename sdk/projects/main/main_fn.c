/*
 * main: the Button Function entry (sdk/docs/fnfunc.md). The action, chosen by the option "Fn
 * button" (Look group) when the entry is installed at boot: "Next look" (act_look.c, default),
 * "Screenshot" (act_shot.c) or "Next recipe" (act_recipe.c, a whole film recipe), appears under
 * its name (help "(Fenykl) ...") in the stock function pickers of Fn1, Fn2, Fn3, REC and L-Fn; a
 * press of a button holding it runs the action in the plugin task. The press still reaches the
 * firmware, which treats the entry like Off. Presses while the action is busy are ignored and
 * logged. There is one entry per boot (one ghost function ID), so a change of "Fn button" applies
 * after the next power-on.
 *
 * While a photo is in flight (main_still.c: its raw frame not yet developed) presses are held and
 * then all applied, so a recipe change never reaches the photo just taken; after MAIN_FN_HOLD_MAX
 * they are applied anyway (logged).
 */
#include "main.h"
#include "main_still.h"
#include "main_roll.h"
#include <event.h>
#include <fnfunc.h>

#define MAIN_FN_STOCK_TRIES 5u
#define MAIN_FN_STOCK_TICKS (1000u / MAIN_TICK_MS)	/* between two tries after ESTOCK */
#define MAIN_FN_HOLD_MAX (4000u / MAIN_TICK_MS)	/* ticks a press waits for a photo in flight */

/* The entry's one action, chosen at install; a body without it gets no entry (MAIN_FN). */
#if MAIN_FN
static const char *const main_fn_names[] = { "NextLook", "Screenshot", "NextRecipe" };
static const struct main_fn_act *const main_fn_acts[] = { &act_look, &act_shot, &act_recipe };
_Static_assert(sizeof(main_fn_names) / sizeof(main_fn_names[0]) ==
	       sizeof(main_fn_acts) / sizeof(main_fn_acts[0]), "one action per name");

/* main_look.c */
extern const struct fenykl_cfg_group main_grp_look;

static void main_fn_choice(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_ENUM(main_fn_sel, "main.fn.action", "Fn button", &main_grp_look, 0, main_fn_names,
		.on_change = main_fn_choice);

static const struct main_fn_act *main_fn_act = &act_look;

struct main_fn_state {
	volatile uint32_t req;		/* presses, written by the press callback */
	volatile uint32_t press_us;
	volatile uint32_t refused;	/* presses outside the action's GUI states */
	volatile uint8_t button;	/* of the last press */
	uint32_t done;			/* presses the task has taken */
	uint32_t ignored;		/* presses while busy */
	uint32_t hold;			/* ticks the open presses waited for a photo in flight */
	uint32_t held, overdue;		/* presses held; holds given up after MAIN_FN_HOLD_MAX */
	unsigned int stock_tries;	/* installs refused with ESTOCK */
	unsigned int wait;		/* ticks until the next try */
	bool busy, installed, failed;
};

static struct main_fn_state main_fn_st;

static FENYKL_LOG_MODULE(main_fn_log, "fn", FENYKL_LOG_INFO);

static const char *const main_fn_buttons[FENYKL_FNFUNC_BUTTONS] = {
	[FENYKL_FNFUNC_FN1] = "Fn1", [FENYKL_FNFUNC_FN2] = "Fn2", [FENYKL_FNFUNC_FN3] = "Fn3",
	[FENYKL_FNFUNC_REC] = "REC", [FENYKL_FNFUNC_LFN] = "L-Fn",
};

/* event hook context */
static void main_fn_press(enum fenykl_fnfunc_button b, void *arg)
{
	struct main_fn_state *st = &main_fn_st;

	(void)arg;
	if (!main_fn_act->claim()) {
		st->refused++;
		return;
	}
	st->press_us = FENYKL_TIMER_NOW();
	st->button = (uint8_t)b;
	st->req++;
}

static struct fenykl_fnfunc main_fn_func = { .press = main_fn_press };

static void main_fn_choice(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_fn_log, "Fn button %s (was %s): after the next power-on",
			main_fn_names[main_fn_sel], main_fn_names[old]);
}

static void main_fn_install(void)
{
	struct main_fn_state *st = &main_fn_st;
	int r;

	if (main_fn_sel >= 0 && (unsigned int)main_fn_sel < sizeof(main_fn_acts) / sizeof(main_fn_acts[0]))
		main_fn_act = main_fn_acts[main_fn_sel];
	main_fn_func.name = main_fn_act->name;
	main_fn_func.help = main_fn_act->help;
	if (st->wait) {
		st->wait--;
		return;
	}
	r = fenykl_fnfunc_install(&main_fn_func);
	if (r == FENYKL_FNFUNC_EAGAIN)
		return;
	/* the boot may still be building what the check reads */
	if (r == FENYKL_FNFUNC_ESTOCK && ++st->stock_tries < MAIN_FN_STOCK_TRIES) {
		fenykl_log_warn(&main_fn_log, "button function install refused, try %u of %u",
				st->stock_tries, MAIN_FN_STOCK_TRIES);
		st->wait = MAIN_FN_STOCK_TICKS;
		return;
	}
	if (r) {
		st->failed = true;
		fenykl_log_err(&main_fn_log, "button function install %d: not in the pickers", r);
		return;
	}
	st->installed = true;
}

void main_fn_tick(void)
{
	struct main_fn_state *st = &main_fn_st;
	uint32_t req = st->req, n;

	main_still_tick();
	/* a screenshot holds PRIM block 0 from its press to its last step: not a frame */
	main_roll_tick(st->busy && main_fn_act == &act_shot);
	if (!st->installed) {
		if (!st->failed)
			main_fn_install();
		return;
	}
	fenykl_fnfunc_tick();
	if (st->busy) {
		if (req != st->done) {
			st->ignored += req - st->done;
			fenykl_log_info(&main_fn_log, "%u presses while %s is busy: ignored",
					req - st->done, main_fn_act->name);
			st->done = req;
		}
		st->busy = main_fn_act->step();
		return;
	}
	if (req == st->done)
		return;
	if (main_still_busy() && st->hold < MAIN_FN_HOLD_MAX) {
		if (!st->hold++) {
			st->held++;
			fenykl_log_info(&main_fn_log, "%s press held: a photo is in flight",
					main_fn_buttons[st->button]);
		}
		return;
	}
	if (st->hold >= MAIN_FN_HOLD_MAX) {
		st->overdue++;
		fenykl_log_warn(&main_fn_log, "press held %u ms, photo still in flight: taken",
				st->hold * MAIN_TICK_MS);
	} else if (st->hold) {
		fenykl_log_info(&main_fn_log, "press taken after %u ms", st->hold * MAIN_TICK_MS);
	}
	st->hold = 0;
	n = req - st->done;
	st->done = req;
	if (n > 1)
		fenykl_log_info(&main_fn_log, "%s: %u presses", main_fn_buttons[st->button], n);
	else
		fenykl_log_info(&main_fn_log, "%s press", main_fn_buttons[st->button]);
	do
		st->busy = !main_fn_act->start(st->press_us);
	while (--n && !st->busy);
	if (n) {
		st->ignored += n;
		fenykl_log_info(&main_fn_log, "%u presses while %s is busy: ignored", n,
				main_fn_act->name);
	}
}

void main_fn_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_fn_log, level);
	fenykl_log_set_level(&fenykl_fnfunc_log, level);
	fenykl_log_set_level(main_fn_act->log, level);
	main_still_set_level(level);
}

void main_fn_status(void)
{
	struct main_fn_state *st = &main_fn_st;
	struct fenykl_event_stats es;

	if (!st->installed)
		return;
	fenykl_log_info(&main_fn_log, "%s: presses %u ignored %u refused %u", main_fn_act->name,
			st->done, st->ignored, st->refused);
	fenykl_log_info(&main_fn_log, "  held %u, overdue %u", st->held, st->overdue);
	main_still_status();
	fenykl_event_get_stats(&es);
	fenykl_log_dbg(&main_fn_log, "  events %u consumed %u injected %u nested %u", es.events,
		       es.consumed, es.injected, es.nested);
	fenykl_log_dbg(&main_fn_log, "  events bypassed %u cpu1 %u", es.bypassed, es.cpu1);
	main_fn_act->status();
}
#endif
