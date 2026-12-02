/*
 * main: the plugin's shared declarations.
 */
#ifndef _MAIN_H
#define _MAIN_H

#include <stdbool.h>
#include <cfg.h>
#include <hud.h>
#include <log.h>
#include "main_layout.h"

/* A feature: one module with its own state struct, options and log module. */
struct main_feat {
	const char *name;
	struct fenykl_log_module *log;	/* level follows main.log.level */
	unsigned int period;		/* ticks between tick calls */
	int (*start)(void);		/* after the HUD is up: adds its elements; 0 ok */
	void (*tick)(void);		/* plugin task, every period * MAIN_TICK_MS */
	void (*stop)(void);		/* hides its elements for good */
	void (*status)(void);		/* logs its counters */
};

#define MAIN_TICK_MS 50
#define MAIN_SLOW 2u			/* ticks: the 100 ms period of the libraries and text blocks */

extern const struct fenykl_cfg_group main_grp_hud;
extern const struct main_feat feat_focus;
extern const struct main_feat feat_dof;
extern const struct main_feat feat_fmeter;
extern const struct main_feat feat_batt;
extern const struct main_feat feat_precap;
extern const struct main_feat feat_roll;
extern const struct main_feat feat_trap;

/* feat_fmeter.c, for feat_trap.c: the own contrast client's data was read this tick (MF stills
   live view, no half press), and its level (main_fmeter.h scale) if it was a new frame. */
bool feat_fmeter_mf_armed(void);
bool feat_fmeter_mf_level(int32_t *level);
/* feat_trap.c: trap focus wants the own client running */
bool feat_trap_on(void);

/* feat_focus.c, for feat_dof.c */
uint32_t feat_focus_read(void);
int feat_focus_add(struct fenykl_hud_elem *e, const char *label,
		   const struct fenykl_log_module *log);

/*
 * The action of the Button Function entry (main_fn.c): claim() at the press, in the posting
 * task, decides per GUI state; start() runs in the plugin task, 0 = busy until step() returns
 * false. step() runs once per tick while busy.
 */
struct main_fn_act {
	const char *name;		/* the entry's name and help in the stock pickers */
	const char *help;
	struct fenykl_log_module *log;	/* level follows main.log.level */
	bool (*claim)(void);
	int (*start)(uint32_t press_us);
	bool (*step)(void);
	void (*status)(void);
};

extern const struct main_fn_act act_shot;
extern const struct main_fn_act act_look;
extern const struct main_feat feat_look;
/* act_look.c: the recipe after cur (wrapping, "Test" skipped), for the tests */
int act_look_next(int cur, int max);
/* act_look.c: shows name in the look name box for 2 s (plugin task), also for act_recipe.c */
void act_look_show(const char *name);
/* act_look.c: shows text (copied) for 2.5 s, not replaced by the recipe's name before (plugin task) */
void act_look_msg(const char *text);
/* act_look.c: the matching film recipe's name, else the look's */
const char *act_look_current(void);

/* act_recipe.c: "Next recipe", one film recipe = five Look-group options, by names-array index */
struct act_recipe {
	const char *name;	/* HUD, at most FENYKL_HUD_TEXT_MAX; " ART" / " P" = the mode it needs */
	uint8_t look;		/* "Muted look" */
	uint8_t grain;		/* "Grain" */
	uint8_t grain_size;	/* "Grain size" */
	uint8_t tint;		/* "Tint" */
	uint8_t vignette;	/* "Vignette" */
};

extern const struct main_fn_act act_recipe;
extern const struct act_recipe act_recipes[];
extern const unsigned int act_recipe_count;
/* for the tests: the recipe the options hold (-1 = none), the next one, set one (refused count) */
int act_recipe_find(void);
int act_recipe_next(void);
int act_recipe_apply(unsigned int i);

/* main_fn.c, plugin task; no Button Function entry without the fnfunc and shot capabilities */
#define MAIN_FN (FENYKL_HAS_FNFUNC && FENYKL_HAS_SHOT)
#if MAIN_FN
void main_fn_tick(void);
void main_fn_set_level(unsigned int level);
void main_fn_status(void);
#else
static inline void main_fn_tick(void)
{
}

static inline void main_fn_set_level(unsigned int level)
{
	(void)level;
}

static inline void main_fn_status(void)
{
}
#endif

/* The "Image" page of the R/B swap option (main_rbswap.c). */
#if FENYKL_HAS_WB_BASE
extern const struct fenykl_cfg_group main_grp_image;
#endif

#endif
