/*
 * The E-M10 II option "Start mode" (sdk/projects/main/main_startmode.c) with startmode_fw.S for the
 * picture-mode setting and the mode dial, the GUI state bytes written directly, stand-ins for
 * "Muted look", "Grain", act_recipe.c's table and fenykl_cfg_set. Checks: the option declaration;
 * Off decides once and writes nothing; FilmMode waits for a settled live view, then on P sets
 * picture mode 12 (Grainy Film I) once and Grain from Off to the look's recipe level; on ART
 * nothing; Grainy Film II kept, Grain Off -> None for a look without a recipe; a Grain level the
 * user set is kept; no live view: nothing; after the decision later ticks never write again.
 * Logging is compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define fenykl_cfg_set sim_cfg_set
#include "../../../sdk/projects/main/main_startmode.c"

static unsigned int sim_cfg_sets;

int sim_cfg_set(const struct fenykl_cfg_opt *o, int32_t v)
{
	sim_cfg_sets++;
	if (v < o->min || v > o->max)
		return FENYKL_CFG_EINVAL;
	*o->value = v;
	return 0;
}

FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
static const char *const sim_look_names[] = { "Stock", "Test", "ClassicChrome", "ClassicNeg" };
FENYKL_CFG_ENUM(main_look_sel, "main.look.muted", "Muted look", &main_grp_look, 0, sim_look_names);
static const char *const sim_grain_names[] = { "Off", "None", "Weak", "Strong", "Heavy" };
FENYKL_CFG_ENUM(main_grain_sel, "main.grain", "Grain", &main_grp_look, 0, sim_grain_names);

/* act_recipe.c: Stock, and one recipe on ClassicChrome with Grain Strong */
const struct act_recipe act_recipes[] = {
	{ "Stock", 0, 0, 0, 0, 0 },
	{ "Sim", 2, 3, 0, 1, 0 },
};
const unsigned int act_recipe_count = 2;

uint32_t sim_exit_code = 99;
uint32_t sim_pmode, sim_dial, sim_sets, sim_set_id;	/* startmode_fw.S */
static unsigned int sim_fail;

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

static void sim_lv(bool on)
{
	fenykl_wr8(FW_GUI_SUPER, on ? FENYKL_GUI_SS_LV : 0x04u);
	fenykl_wr8(FW_GUI_STATE, on ? FENYKL_GUI_ST_LV : 0x03u);
}

static void sim_boot(int sel, uint32_t dial, uint32_t pmode, int look, int grain)
{
	start_st = (__typeof__(start_st)){ .grain_from = -1, .grain_to = -1 };
	main_startmode_sel = sel;
	sim_dial = dial;
	sim_pmode = pmode;
	main_look_sel = look;
	main_grain_sel = grain;
	sim_sets = sim_cfg_sets = 0;
	sim_lv(false);
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_startmode_tick();
}

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_startmode_sel;

	(void)load_base, (void)image_size;
	CHECK(1, o->type == FENYKL_CFG_ENUM && o->def == 0 && o->max == 1 && o->group == &main_grp_look);
	CHECK(2, sim_len(o->label) <= FENYKL_CFG_LABEL_MAX && sim_len(o->name) <= FENYKL_CFG_NAME_MAX);
	CHECK(3, o->names[0] && o->names[1] && sim_len(o->names[1]) <= FENYKL_CFG_LABEL_MAX);

	/* Off: decided once the live view settled, nothing written on P in Natural */
	sim_boot(0, 1, 1, 2, 0);
	sim_lv(true);
	sim_run(3 * START_SETTLE);
	CHECK(4, start_st.result == START_OFF && sim_sets == 0 && sim_cfg_sets == 0 && sim_pmode == 1);
	main_startmode_sel = 1;		/* switched on later: not before the next power-on */
	sim_run(3 * START_SETTLE);
	CHECK(19, sim_sets == 0);

	/* the saved FilmMode is loaded late (before the live view settled): still applied */
	sim_boot(0, 1, 1, 2, 0);
	sim_lv(true);
	sim_run(START_SETTLE / 2u);
	main_startmode_sel = 1;
	sim_run(START_SETTLE);
	CHECK(20, start_st.result == START_SET && sim_pmode == 12);

	/* FilmMode on P in Natural: waits for a settled live view, then Grainy Film I and Grain Strong */
	sim_boot(1, 1, 1, 2, 0);
	sim_run(100);
	CHECK(5, start_st.result == START_WAITING && sim_sets == 0);
	sim_lv(true);
	sim_run(START_SETTLE - 2u);
	sim_lv(false);			/* a menu in between: the settle time starts again */
	sim_run(1);
	sim_lv(true);
	sim_run(START_SETTLE - 1u);
	CHECK(6, sim_sets == 0);
	sim_run(1);
	CHECK(7, start_st.result == START_SET && sim_sets == 1 && sim_set_id == 111 && sim_pmode == 12);
	CHECK(8, start_st.before == 1 && start_st.after == 12 && start_st.dial == 1);
	CHECK(9, main_grain_sel == 3 && start_st.grain_from == 0 && start_st.grain_to == 3);
	/* never again this boot, whatever the user does */
	sim_pmode = 1;
	main_grain_sel = 0;
	sim_run(10 * START_SETTLE);
	CHECK(10, sim_sets == 1 && sim_pmode == 1 && main_grain_sel == 0);

	/* FilmMode on M: also set */
	sim_boot(1, 4, 7, 0, 0);
	sim_lv(true);
	sim_run(START_SETTLE);
	CHECK(11, start_st.result == START_SET && sim_pmode == 12 && main_grain_sel == 1);	/* None */

	/* ART on the dial: nothing */
	sim_boot(1, 0x33, 1, 2, 0);
	sim_lv(true);
	sim_run(2 * START_SETTLE);
	CHECK(12, start_st.result == START_DIAL && sim_sets == 0 && sim_cfg_sets == 0 && sim_pmode == 1);

	/* already Grainy Film II on A: kept; Grain Off -> None (Stock look has no recipe) */
	sim_boot(1, 2, 13, 0, 0);
	sim_lv(true);
	sim_run(START_SETTLE);
	CHECK(13, start_st.result == START_KEPT && sim_sets == 0 && sim_pmode == 13);
	CHECK(14, main_grain_sel == 1 && sim_cfg_sets == 1);

	/* Grain the user set: kept */
	sim_boot(1, 3, 12, 2, 2);
	sim_lv(true);
	sim_run(START_SETTLE);
	CHECK(15, start_st.result == START_KEPT && main_grain_sel == 2 && sim_cfg_sets == 0);

	/* no live view within the give-up time: nothing */
	sim_boot(1, 1, 1, 2, 0);
	sim_run(START_GIVE_UP);
	CHECK(16, start_st.result == START_NO_LV && sim_sets == 0 && main_grain_sel == 0);
	sim_lv(true);
	sim_run(2 * START_SETTLE);
	CHECK(17, sim_sets == 0);

	sim_exit_code = sim_fail;
}
