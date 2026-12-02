/*
 * The "Next look" Button Function action (sdk/projects/main/act_look.c) with a stand-in for
 * main_look.c's option "Muted look" (11 recipes as on the camera: Stock, Test, nine looks) and for
 * fenykl_cfg_set (range check, store, call count; the library's saver needs firmware services the
 * simulator lacks). Checks: the step order wraps and skips "Test"; a press (start) sets the
 * option through fenykl_cfg_set, reports "not busy" so presses in a row step on, and counts; the
 * name element is not drawn before its feature started. main_roll.c is linked for its Fn gate
 * (no roll: every press goes on). Logging is compiled out.
 * plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define fenykl_cfg_set sim_cfg_set
#include "../../../sdk/projects/main/act_look.c"
#include "../../../sdk/projects/main/main_roll.c"

static unsigned int sim_sets;

int sim_cfg_set(const struct fenykl_cfg_opt *o, int32_t v)
{
	sim_sets++;
	if (v < o->min || v > o->max)
		return FENYKL_CFG_EINVAL;
	*o->value = v;
	return 0;
}

FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
FENYKL_CFG_GROUP(main_grp_hud, "HUD", 1);

/* act_recipe.c is not linked here: no film recipe matches */
const struct act_recipe act_recipes[1];
int act_recipe_find(void)
{
	return -1;
}
static const char *const sim_names[] = {
	"Stock", "Test", "ClassicChrome", "ClassicNeg", "Provia", "Astia", "Velvia", "ProNegStd",
	"Eterna", "RealaAce", "EternaBB",
};
FENYKL_CFG_ENUM(main_look_sel, "main.look.muted", "Muted look", &main_grp_look, 0, sim_names);

uint32_t sim_exit_code = 99;
static unsigned int sim_fail;

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;

	/* order: Stock -> ClassicChrome (Test skipped) -> ... -> EternaBB -> Stock */
	CHECK(1, act_look_next(0, 10) == 2);
	CHECK(2, act_look_next(1, 10) == 2);
	CHECK(3, act_look_next(2, 10) == 3);
	CHECK(4, act_look_next(10, 10) == 0);
	CHECK(5, act_look_next(-3, 10) == 0 && act_look_next(42, 10) == 0);
	CHECK(6, act_look_next(0, 0) == 0);
	CHECK(7, act_look_next(0, 1) == 1);	/* only Stock and Test: Test is all there is */
	for (int i = 0; i <= 10; i++)
		CHECK(8, act_look_next(i, 10) != 1);

	CHECK(9, fenykl_cfg_main_look_sel.max == 10);

	/* presses step through every look and back to Stock, never busy */
	int seen = 0;

	for (unsigned int p = 1; p <= 10; p++) {
		int before = main_look_sel;

		CHECK(10, act_look.start(0) != 0);
		CHECK(11, main_look_sel == act_look_next(before, 10));
		seen |= 1 << main_look_sel;
	}
	CHECK(12, main_look_sel == 0 && seen == 0x7FD);	/* all but Test */
	CHECK(13, act_look_st.presses == 10 && sim_sets == 10 && act_look_st.hide_tick == 0);
	CHECK(14, !act_look.step());
	CHECK(15, act_look.name[0] && act_look.help[0] == '(');
	/* no recipe matches: the look's own name */
	CHECK(16, act_look_current() == fenykl_cfg_main_look_sel.names[main_look_sel]);

	sim_exit_code = sim_fail;
}
