/*
 * The main plugin's "Film roll" (sdk/projects/main/main_roll.c) with the Fn actions "Next recipe"
 * (act_recipe.c) and "Next look" (act_look.c, also the name box), stand-ins for the five Look-group
 * options (as in test_act_recipe.c) and for fenykl_cfg_set (range check, store, call count; the
 * library's saver needs firmware services the simulator lacks). Checks: the counter text; a new
 * frame is a PRIM block that was free, several in one tick count once, a held or released block
 * does not count, a skipped frame is counted as skipped; Off: no roll, every press goes on; a length
 * loaded from the file keeps the saved frame, one changed by the user rewinds; before the first
 * frame a press picks the recipe; a running roll refuses both actions (options untouched, "Film
 * n/len" in the name box's message, which a hide ends); a full roll and one past its
 * end load a new roll in the same press; the option declarations fit cfg and the settings tab.
 * Logging is compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define fenykl_cfg_set sim_cfg_set
#include "../../../sdk/projects/main/act_look.c"
#include "../../../sdk/projects/main/act_recipe.c"
#include "../../../sdk/projects/main/main_roll.c"

static unsigned int sim_sets;

int sim_cfg_set(const struct fenykl_cfg_opt *o, int32_t v)
{
	sim_sets++;
	if (v < o->min || v > o->max)
		return FENYKL_CFG_EINVAL;
	{
		int32_t old = *o->value;

		*o->value = v;
		if (old != v && o->on_change)
			o->on_change(o, old);
	}
	return 0;
}

FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
FENYKL_CFG_GROUP(main_grp_hud, "HUD", 1);
static const char *const sim_look_names[] = {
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

static bool sim_streq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

static bool sim_text(unsigned int frame, unsigned int len, bool shrt, const char *want)
{
	char buf[8];

	memset(buf, 'x', sizeof(buf));
	main_roll_text(buf, frame, len, shrt);
	return sim_streq(buf, want);
}

/* sets "Film roll" to the length's index without the user's on_change path */
static void sim_len_set(unsigned int len)
{
	for (unsigned int i = 0; i < sizeof(main_roll_lens); i++)
		if (main_roll_lens[i] == len)
			main_roll_len_sel = (int32_t)i;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	struct main_roll_stats st;
	int32_t look;

	(void)load_base, (void)image_size;

	/* the counter text */
	CHECK(1, sim_text(0, 36, false, "0/36") && sim_text(12, 36, false, "12/36"));
	CHECK(2, sim_text(99, 36, false, "99/36") && sim_text(150, 36, false, "99/36"));
	CHECK(3, sim_text(7, 12, true, "7") && sim_text(37, 36, true, "37"));
	CHECK(4, sim_len(ROLL_WIDEST) < ROLL_TEXT && sim_len("Film 99/36") <= FENYKL_HUD_TEXT_MAX);

	/* new frames: a block that was free; held, released, several at once */
	CHECK(5, main_roll_step(0, false) == 0);
	CHECK(6, main_roll_step(0x1, false) == 1 && main_roll_step(0x1, false) == 0);
	CHECK(7, main_roll_step(0x3, false) == 1 && main_roll_step(0x2, false) == 0);
	CHECK(8, main_roll_step(0, false) == 0 && main_roll_step(0x1, false) == 1);
	CHECK(9, main_roll_step(0xE, false) == 1);		/* NR: three blocks, one frame */
	CHECK(10, main_roll_step(0, false) == 0 && main_roll_step(0x1, true) == 0);
	main_roll_get_stats(&st);
	CHECK(11, st.skipped == 1 && main_roll_step(0x1, false) == 0);	/* the skipped block held */

	/* Off: no roll, presses go on */
	CHECK(12, main_roll_len() == 0 && !main_roll_full() && !main_roll_locked());
	main_roll_frame = 5;
	CHECK(13, main_roll_fn_gate() && main_roll_frame == 5);

	/* a length loaded from the file: the saved frame stays */
	CHECK(14, sim_cfg_set(&fenykl_cfg_main_roll_len_sel, 3) == 0);
	CHECK(15, main_roll_len() == 36 && main_roll_frame == 5 && main_roll_locked());
	main_roll_get_stats(&st);
	CHECK(16, st.resets == 0);

	/* started: the user's change of the length rewinds */
	main_roll_start();
	CHECK(17, sim_cfg_set(&fenykl_cfg_main_roll_len_sel, 2) == 0);
	main_roll_get_stats(&st);
	CHECK(18, main_roll_len() == 24 && main_roll_frame == 0 && st.resets == 1);
	CHECK(19, !main_roll_locked() && !main_roll_full());

	/* before the first frame: a press picks the roll's recipe */
	CHECK(20, act_recipe_find() == 0 && act_recipe.start(0) != 0 && act_recipe_find() == 1);

	/* running: both actions refuse, options untouched, the message in the name box */
	main_roll_frame = 3;
	look = main_look_sel;
	sim_sets = 0;
	CHECK(21, main_roll_locked() && act_recipe.start(0) != 0 && act_look.start(0) != 0);
	main_roll_get_stats(&st);
	CHECK(22, sim_sets == 0 && main_look_sel == look && act_recipe_find() == 1 && st.locked == 2);
	CHECK(23, sim_streq(act_look_st.msg, "Film 3/24"));

	/* hiding the name box ends the message (feat_look_tick, which keeps it until then, reads the
	   GUI state and is left to the camera run) */
	act_look_st.drawn = act_look_st.msg;
	act_look_st.showing_msg = true;
	act_look_hide();
	CHECK(24, !act_look_st.showing_msg && act_look_st.drawn == NULL);

	/* full: the press loads a new roll and picks the next recipe */
	main_roll_frame = 24;
	CHECK(27, main_roll_full() && !main_roll_locked());
	CHECK(28, act_recipe.start(0) != 0 && main_roll_frame == 0 && act_recipe_find() == 2);
	main_roll_get_stats(&st);
	CHECK(29, st.rolls == 1 && st.locked == 2);

	/* past the end ("26/24"): still full, a new roll */
	main_roll_frame = 26;
	look = main_look_sel;
	CHECK(30, main_roll_full() && act_look.start(0) != 0 && main_roll_frame == 0 &&
		  main_look_sel != look);

	/* 12 frames */
	sim_len_set(12);
	main_roll_frame = 11;
	CHECK(31, main_roll_len() == 12 && main_roll_locked());
	main_roll_frame = 12;
	CHECK(32, main_roll_full());

	/* the declarations as cfg and the settings tab take them */
	CHECK(33, sim_len(fenykl_cfg_main_roll_len_sel.label) <= FENYKL_CFG_LABEL_MAX &&
		  sim_len(fenykl_cfg_main_roll_frame.label) <= FENYKL_CFG_LABEL_MAX);
	CHECK(34, sim_len(fenykl_cfg_main_roll_len_sel.name) <= FENYKL_CFG_NAME_MAX &&
		  sim_len(fenykl_cfg_main_roll_frame.name) <= FENYKL_CFG_NAME_MAX);
	CHECK(35, fenykl_cfg_main_roll_len_sel.max == 3 && fenykl_cfg_main_roll_len_sel.def == 0 &&
		  fenykl_cfg_main_roll_frame.min == 0 &&
		  fenykl_cfg_main_roll_frame.max == MAIN_ROLL_FRAME_MAX);
	/* "Film roll" before "Roll frame" in the section: a late load sets the length first */
	CHECK(36, &fenykl_cfg_main_roll_len_sel < &fenykl_cfg_main_roll_frame);

	sim_exit_code = sim_fail;
}
