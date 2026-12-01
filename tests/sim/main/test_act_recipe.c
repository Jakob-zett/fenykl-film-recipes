/*
 * The "Next recipe" Button Function action (sdk/projects/main/act_recipe.c) with act_look.c (its
 * name box), stand-ins for the five Look-group options it sets (names arrays as in main_look.c with
 * look_recipes.h, main_grain.c, main_grain_size.c, main_tint.c, main_vignette.c) and for
 * fenykl_cfg_set (range check, store, call count, one option refused on request; the library's
 * saver needs firmware services the simulator lacks). Checks: the table (names fit the HUD; every
 * recipe but "Stock" turns the Grainy Film colour carrier on, grain size only with grain; "Stock"
 * first and all stock; values in range; no two recipes alike); presses set all five options, step on, wrap, and go on from a recipe found in
 * the options, else from the last one set; a look name not at its index keeps the look; a refused
 * option is counted. main_roll.c is linked for its Fn gate (no roll: every press goes on).
 * Logging is compiled out.
 * plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define fenykl_cfg_set sim_cfg_set
#include "../../../sdk/projects/main/act_look.c"
#include "../../../sdk/projects/main/act_recipe.c"
#include "../../../sdk/projects/main/main_roll.c"

static unsigned int sim_sets;
static const struct fenykl_cfg_opt *sim_refuse;

int sim_cfg_set(const struct fenykl_cfg_opt *o, int32_t v)
{
	sim_sets++;
	if (o == sim_refuse || v < o->min || v > o->max)
		return FENYKL_CFG_EINVAL;
	*o->value = v;
	return 0;
}

FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
FENYKL_CFG_GROUP(main_grp_hud, "HUD", 1);
/* not const: check 30 moves a name */
static const char *sim_look_names[] = {
	"Stock", "Test", "ClassicChrome", "ClassicNeg", "Provia", "Astia", "Velvia", "ProNegStd",
	"Eterna", "RealaAce", "EternaBB", "Acros", "AcrosYe", "AcrosR", "AcrosG", "Monochrome", "Leiter",
};
static const char *const sim_grain_names[] = { "Off", "None", "Weak", "Strong", "Heavy" };
static const char *const sim_gsize_names[] = { "Off", "x1.5", "x2", "x3" };
static const char *const sim_tint_names[] = { "Off", "Look", "Test" };
static const char *const sim_vig_names[] = { "Stock", "Off", "Soft", "Strong", "Heavy" };
FENYKL_CFG_ENUM(main_look_sel, "main.look.muted", "Muted look", &main_grp_look, 0, sim_look_names);
FENYKL_CFG_ENUM(main_grain_sel, "main.grain", "Grain", &main_grp_look, 0, sim_grain_names);
FENYKL_CFG_ENUM(main_grain_size_sel, "main.grain.size", "Grain size", &main_grp_look, 0,
		sim_gsize_names);
FENYKL_CFG_ENUM(main_tint_sel, "main.tint", "Tint", &main_grp_look, 0, sim_tint_names);
FENYKL_CFG_ENUM(main_vignette_sel, "main.look.vignette", "Vignette", &main_grp_look, 0,
		sim_vig_names);

uint32_t sim_exit_code = 99;
static unsigned int sim_fail;

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

static bool sim_ends(const char *s, const char *tail)
{
	unsigned int a = sim_len(s), b = sim_len(tail);

	return a > b && act_recipe_streq(s + a - b, tail);
}

static bool sim_holds(const struct act_recipe *r)
{
	return main_look_sel == r->look && main_grain_sel == r->grain &&
	       main_grain_size_sel == r->grain_size && main_tint_sel == r->tint &&
	       main_vignette_sel == r->vignette;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;

	/* the table */
	CHECK(1, act_recipe_count >= 8 && act_recipe_count <= 16);
	CHECK(2, act_recipe_streq(act_recipes[0].name, "Stock") && act_recipes[0].look == 0 &&
		 act_recipes[0].grain == 0 && act_recipes[0].grain_size == 0 &&
		 act_recipes[0].tint == 0 && act_recipes[0].vignette == 0);
	for (unsigned int i = 0; i < act_recipe_count; i++) {
		const struct act_recipe *r = &act_recipes[i];
		unsigned int n = sim_len(r->name);

		CHECK(3, n > 0 && n <= FENYKL_HUD_TEXT_MAX);
		CHECK(4, r->look <= fenykl_cfg_main_look_sel.max && r->look != ACT_LOOK_SKIP);
		CHECK(5, r->grain <= fenykl_cfg_main_grain_sel.max &&
			 r->grain_size <= fenykl_cfg_main_grain_size_sel.max &&
			 r->tint <= fenykl_cfg_main_tint_sel.max && r->tint != 2 &&
			 r->vignette <= fenykl_cfg_main_vignette_sel.max);
		if (i > 0) {
			/* one mode: every recipe turns the Grainy Film colour carrier on (None or grain) */
			CHECK(6, r->grain != 0);
			/* grain size only with grain */
			CHECK(7, r->grain >= 2 || !r->grain_size);
		}
		for (unsigned int j = 0; j < i; j++) {
			const struct act_recipe *q = &act_recipes[j];

			CHECK(8, !act_recipe_streq(r->name, q->name));
			CHECK(9, r->look != q->look || r->grain != q->grain ||
				 r->grain_size != q->grain_size || r->tint != q->tint ||
				 r->vignette != q->vignette);
		}
		CHECK(10, act_recipe_look_ok(r));
	}
	CHECK(11, act_recipe.name[0] && act_recipe.help[0] == '(' &&
		  sim_len(act_recipe.name) <= 32 && sim_len(act_recipe.help) <= 32);

	/* all options stock: that is "Stock", the next is the first film recipe */
	CHECK(12, act_recipe_find() == 0 && act_recipe_next() == 1);

	/* presses: every recipe in turn, five options each, never busy, then back to Stock */
	for (unsigned int p = 1; p <= act_recipe_count; p++) {
		unsigned int want = p % act_recipe_count;

		sim_sets = 0;
		CHECK(13, act_recipe.start(0) != 0);
		CHECK(14, sim_holds(&act_recipes[want]) && sim_sets == 5);
		CHECK(15, act_recipe_find() == (int)want && act_recipe_st.last == (int)want);
		CHECK(24, act_look_current() == act_recipes[want].name);	/* the recipe's name */
	}
	CHECK(16, act_recipe_st.presses == act_recipe_count && act_recipe_st.failed == 0);
	CHECK(17, act_look_st.hide_tick == 0 && !act_recipe.step());

	/* a saved recipe (power-on): the next press goes on from it */
	act_recipe_st.last = -1;
	main_look_sel = act_recipes[3].look, main_grain_sel = act_recipes[3].grain;
	main_grain_size_sel = act_recipes[3].grain_size, main_tint_sel = act_recipes[3].tint;
	main_vignette_sel = act_recipes[3].vignette;
	CHECK(18, act_recipe_next() == 4);

	/* an option changed by hand: no recipe matches, go on from the last one set */
	act_recipe_apply(5);
	main_grain_size_sel = act_recipes[5].grain_size == 3 ? 2 : 3;
	CHECK(19, act_recipe_find() < 0 && act_recipe_next() == 6);
	act_recipe_st.last = (int)act_recipe_count - 1;
	CHECK(20, act_recipe_next() == 0);
	act_recipe_st.last = -1;
	CHECK(21, act_recipe_next() == 0);

	/* a refused option: counted, the others still set */
	sim_refuse = &fenykl_cfg_main_vignette_sel;
	main_vignette_sel = 4;
	act_recipe_st.last = 0;
	CHECK(22, act_recipe.start(0) != 0);
	CHECK(23, act_recipe_st.failed == 1 && main_vignette_sel == 4 &&
		  main_look_sel == act_recipes[1].look && main_grain_sel == act_recipes[1].grain);
	sim_refuse = NULL;

	/* a header in another order: the look name is not at its index, the look is kept */
	sim_look_names[act_recipes[1].look] = "Moved";
	main_look_sel = 0;
	sim_sets = 0;
	CHECK(30, act_recipe_apply(1) == 0);
	CHECK(31, main_look_sel == 0 && main_grain_sel == act_recipes[1].grain && sim_sets == 4 &&
		  act_recipe_st.look_kept == 1);

	sim_exit_code = sim_fail;
}
