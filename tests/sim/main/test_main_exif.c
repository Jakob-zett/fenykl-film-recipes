/*
 * The "Name in EXIF" option (sdk/projects/main/main_exif.c) on a fake property registry at the real
 * data.prop_table / prop_override addresses (entry heads {id, count} as the parser 0x600760D6
 * writes them, objects standing in for the Mode store's), a fake settings-layer cache at
 * 0xA1C187D4 / 0xA1C19EE0, the GUI super state for the menu, stand-ins for the "Muted look" option
 * and for act_recipe.c's table and finder, and rbswap_fw.S for the interrupt mask. Checks: Off
 * changes nothing; On with the user's Copyright switch On repoints only the Artist word, under the
 * mask, to an uncached copy holding "fenykl: <recipe> (<look>)" (the look alone without a recipe,
 * once when they are the same, cut at 63 characters), the store objects untouched; a new text goes
 * into the other buffer with one word switch; a menu gives every word back; with the switch Off the
 * switch and Copyright words get copies (1, empty) only while the setting cache word holds the
 * store object (an empty one is filled with it, a disabled cache or a foreign word keeps them), a
 * cache word holding the copy is repaired; Off gives back; a wrong head waits; a slot moved to the
 * override table is given back and taken again there; a changed word and a write into a copy make
 * the module give the rest back and stay off. Logging is compiled out.
 * plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#include "../../../sdk/projects/main/main_exif.c"

FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
static const char *const sim_look_names[] = {
	"Stock", "Test", "ClassicChrome", "ClassicNeg", "Provia", "Astia", "Velvia",
};
FENYKL_CFG_ENUM(main_look_sel, "main.look.muted", "Muted look", &main_grp_look, 0, sim_look_names);

/* act_recipe.c stand-ins: the recipe the options hold is whatever sim_recipe says. */
const struct act_recipe act_recipes[] = {
	{ "Stock", 0, 0, 0, 0, 0 },
	{ "Portra 400", 2, 3, 0, 1, 0 },
	{ "A recipe name that is much too long for the field", 3, 2, 1, 1, 2 },
};
const unsigned int act_recipe_count = sizeof(act_recipes) / sizeof(act_recipes[0]);
static int sim_recipe = -1;

int act_recipe_find(void)
{
	return sim_recipe;
}

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_psw;	/* rbswap_fw.S */
static unsigned int sim_fail;

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

/* The store objects (Mode store working buffer stand-ins). */
static uint8_t sim_gate[4] __attribute__((aligned(4)));
static char sim_artist[64] __attribute__((aligned(4))) = "Lab Artist";
static char sim_copyright[64] __attribute__((aligned(4))) = "Lab Copyright";
static uint8_t sim_other[4] __attribute__((aligned(4)));

#define SIM_CACHE (EXIF_SETTING_CACHE + 4u * EXIF_GATE_SETTING)

static uint32_t sim_slot(unsigned int id)
{
	return FW_PROP_TABLE + 8u * (id >> 4) + 4u;
}

static uint32_t sim_ovr(unsigned int id)
{
	return FW_PROP_OVERRIDE + 8u * (id >> 4) + 4u;
}

static void sim_registry(void)
{
	fenykl_wr32(sim_slot(EXIF_GATE) - 4u, EXIF_HEAD(EXIF_GATE, 1));
	fenykl_wr32(sim_slot(EXIF_GATE), (uint32_t)sim_gate);
	fenykl_wr32(sim_slot(EXIF_ARTIST) - 4u, EXIF_HEAD(EXIF_ARTIST, 63));
	fenykl_wr32(sim_slot(EXIF_ARTIST), (uint32_t)sim_artist);
	fenykl_wr32(sim_slot(EXIF_COPYRIGHT) - 4u, EXIF_HEAD(EXIF_COPYRIGHT, 63));
	fenykl_wr32(sim_slot(EXIF_COPYRIGHT), (uint32_t)sim_copyright);
}

static bool sim_stock(void)
{
	return fenykl_rd32(sim_slot(EXIF_GATE)) == (uint32_t)sim_gate &&
	       fenykl_rd32(sim_slot(EXIF_ARTIST)) == (uint32_t)sim_artist &&
	       fenykl_rd32(sim_slot(EXIF_COPYRIGHT)) == (uint32_t)sim_copyright;
}

static bool sim_streq(const volatile char *a, const char *b)
{
	unsigned int i = 0;

	for (; b[i]; i++)
		if (a[i] != b[i])
			return false;
	return a[i] == 0;
}

/* The string the next shot's Artist gets: the object the Artist word names. */
static const volatile char *sim_exif_artist(void)
{
	return (const volatile char *)fenykl_rd32(sim_slot(EXIF_ARTIST));
}

static bool sim_user_untouched(void)
{
	return sim_streq(sim_artist, "Lab Artist") && sim_streq(sim_copyright, "Lab Copyright");
}

static void sim_reset(void)
{
	memset(&exif, 0, sizeof(exif));
	sim_registry();
	fenykl_wr8(FW_GUI_SUPER, FENYKL_GUI_SS_LV);
	fenykl_wr16(FW_PROP_OVERRIDE_VALID, 0);
	fenykl_wr8(EXIF_CACHE_ON, 1);
	fenykl_wr32(SIM_CACHE, 0);
	sim_gate[0] = 0;
	main_exif_sel = 1;
	main_look_sel = 2;
	sim_recipe = 1;
}

static void sim_text(void)
{
	char t[MAIN_EXIF_TEXT];

	main_look_sel = 2;
	sim_recipe = 1;
	main_exif_text(t);
	CHECK(1, sim_streq(t, "fenykl: Portra 400 (ClassicChrome)"));
	sim_recipe = -1;
	main_look_sel = 6;
	main_exif_text(t);
	CHECK(2, sim_streq(t, "fenykl: Velvia"));
	sim_recipe = 0;
	main_look_sel = 0;
	main_exif_text(t);
	CHECK(3, sim_streq(t, "fenykl: Stock"));
	sim_recipe = 2;
	main_look_sel = 3;
	main_exif_text(t);
	CHECK(4, t[62] && !t[63]);		/* cut at 63 characters */
	CHECK(5, t[0] == 'f' && t[8] == 'A' && t[7] == ' ');
}

static void sim_switch_on(void)
{
	struct main_exif_stats st;

	sim_reset();
	main_exif_sel = 0;
	sim_gate[0] = 1;
	main_exif_tick();
	CHECK(10, sim_stock() && !exif.w[EW_ARTIST].slot);

	main_exif_sel = 1;
	sim_masked = 0;
	main_exif_tick();
	main_exif_get_stats(&st);
	CHECK(11, st.installed && !st.gate && st.installs == 1);
	CHECK(12, fenykl_rd32(sim_slot(EXIF_ARTIST)) >= 0xA0000000u && exif_ours(fenykl_rd32(sim_slot(EXIF_ARTIST))));
	CHECK(13, sim_streq(sim_exif_artist(), "fenykl: Portra 400 (ClassicChrome)"));
	CHECK(14, fenykl_rd32(sim_slot(EXIF_GATE)) == (uint32_t)sim_gate &&
		  fenykl_rd32(sim_slot(EXIF_COPYRIGHT)) == (uint32_t)sim_copyright);
	CHECK(15, sim_user_untouched() && sim_gate[0] == 1 && sim_masked && sim_psw == 0x700);
	CHECK(16, fenykl_rd32(SIM_CACHE) == 0);	/* switch On: the cache is not touched */

	/* A new text: the other buffer, one switch. */
	uint32_t first = fenykl_rd32(sim_slot(EXIF_ARTIST));

	main_exif_tick();
	CHECK(17, fenykl_rd32(sim_slot(EXIF_ARTIST)) == first && exif.texts == 0);
	sim_recipe = -1;
	main_look_sel = 6;
	main_exif_tick();
	CHECK(18, fenykl_rd32(sim_slot(EXIF_ARTIST)) != first && exif.texts == 1);
	CHECK(19, sim_streq(sim_exif_artist(), "fenykl: Velvia"));

	/* A menu: everything back; out of it: again. */
	fenykl_wr8(FW_GUI_SUPER, FENYKL_GUI_SS_MENU);
	main_exif_tick();
	CHECK(20, sim_stock() && !exif.w[EW_ARTIST].slot && exif.removals == 1);
	main_exif_tick();
	CHECK(21, sim_stock() && exif.removals == 1);
	fenykl_wr8(FW_GUI_SUPER, FENYKL_GUI_SS_LV);
	main_exif_tick();
	CHECK(22, sim_streq(sim_exif_artist(), "fenykl: Velvia") && exif.installs == 2);

	/* Off: back. */
	main_exif_sel = 0;
	main_exif_tick();
	CHECK(23, sim_stock() && sim_user_untouched() && sim_gate[0] == 1);
}

static void sim_switch_off(void)
{
	struct main_exif_stats st;

	sim_reset();
	main_exif_tick();
	main_exif_get_stats(&st);
	CHECK(30, st.installed && st.gate && st.cache_fills == 1);
	CHECK(31, fenykl_rd32(SIM_CACHE) == (uint32_t)sim_gate);	/* filled with the store object */
	CHECK(32, fenykl_rd8(fenykl_rd32(sim_slot(EXIF_GATE))) == 1 && sim_gate[0] == 0);
	CHECK(33, sim_streq((const volatile char *)fenykl_rd32(sim_slot(EXIF_COPYRIGHT)), ""));
	CHECK(34, sim_streq(sim_exif_artist(), "fenykl: Portra 400 (ClassicChrome)"));
	CHECK(35, sim_user_untouched());

	/* The cache word found holding the copy: put back to the store object. */
	fenykl_wr32(SIM_CACHE, fenykl_rd32(sim_slot(EXIF_GATE)));
	main_exif_tick();
	CHECK(36, fenykl_rd32(SIM_CACHE) == (uint32_t)sim_gate && exif.cache_repairs == 1);
	CHECK(37, exif.w[EW_GATE].slot && !exif.refused);

	/* A menu gives the switch back too; the cache keeps the store object. */
	fenykl_wr8(FW_GUI_SUPER, FENYKL_GUI_SS_MENU);
	main_exif_tick();
	CHECK(38, sim_stock() && fenykl_rd32(SIM_CACHE) == (uint32_t)sim_gate);
	fenykl_wr8(FW_GUI_SUPER, FENYKL_GUI_SS_LV);
	main_exif_tick();
	CHECK(39, exif.w[EW_GATE].slot && exif.cache_fills == 1);
	main_exif_sel = 0;
	main_exif_tick();
	CHECK(40, sim_stock() && sim_gate[0] == 0 && sim_user_untouched());

	/* A disabled cache: Artist only (no name in the photo while the switch is Off). */
	sim_reset();
	fenykl_wr8(EXIF_CACHE_ON, 0);
	main_exif_tick();
	CHECK(41, exif.w[EW_ARTIST].slot && !exif.w[EW_GATE].slot && !exif.w[EW_COPYRIGHT].slot);
	CHECK(42, fenykl_rd32(SIM_CACHE) == 0);
	/* the cache comes on later: the switch is taken at the next tick */
	fenykl_wr8(EXIF_CACHE_ON, 1);
	main_exif_tick();
	CHECK(43, exif.w[EW_GATE].slot && exif.w[EW_COPYRIGHT].slot);

	/* A cache word holding something else: the switch is left alone. */
	sim_reset();
	fenykl_wr32(SIM_CACHE, (uint32_t)sim_other);
	main_exif_tick();
	CHECK(44, exif.w[EW_ARTIST].slot && !exif.w[EW_GATE].slot);
	CHECK(45, fenykl_rd32(sim_slot(EXIF_GATE)) == (uint32_t)sim_gate);
	main_exif_sel = 0;
	main_exif_tick();
}

static void sim_heads(void)
{
	sim_reset();
	fenykl_wr32(sim_slot(EXIF_ARTIST) - 4u, EXIF_HEAD(EXIF_ARTIST, 64));
	main_exif_tick();
	CHECK(50, !exif.w[EW_ARTIST].slot && sim_stock() && !exif.refused);
	fenykl_wr32(sim_slot(EXIF_ARTIST) - 4u, EXIF_HEAD(EXIF_ARTIST, 63));
	fenykl_wr32(sim_slot(EXIF_ARTIST), 0);		/* not registered yet */
	main_exif_tick();
	CHECK(51, !exif.w[EW_ARTIST].slot && fenykl_rd32(sim_slot(EXIF_ARTIST)) == 0);
	fenykl_wr32(sim_slot(EXIF_ARTIST), (uint32_t)sim_artist);
	main_exif_tick();
	CHECK(52, exif.w[EW_ARTIST].slot);
	/* the gate's head wrong: Artist only */
	sim_reset();
	fenykl_wr32(sim_slot(EXIF_GATE) - 4u, EXIF_HEAD(EXIF_GATE, 2));
	main_exif_tick();
	CHECK(53, exif.w[EW_ARTIST].slot && !exif.w[EW_GATE].slot);
	main_exif_sel = 0;
	main_exif_tick();
	CHECK(54, fenykl_rd32(sim_slot(EXIF_ARTIST)) == (uint32_t)sim_artist);
}

static void sim_override(void)
{
	static char ovr_artist[64] __attribute__((aligned(4))) = "Override";

	sim_reset();
	main_exif_tick();
	CHECK(60, exif.w[EW_ARTIST].slot == sim_slot(EXIF_ARTIST));
	fenykl_wr16(FW_PROP_OVERRIDE_VALID, 1);
	fenykl_wr32(sim_ovr(EXIF_ARTIST) - 4u, EXIF_HEAD(EXIF_ARTIST, 63));
	fenykl_wr32(sim_ovr(EXIF_ARTIST), (uint32_t)ovr_artist);
	main_exif_tick();
	CHECK(61, !exif.w[EW_ARTIST].slot && sim_stock() && !exif.refused);
	main_exif_tick();
	CHECK(62, exif.w[EW_ARTIST].slot == sim_ovr(EXIF_ARTIST));
	CHECK(63, sim_streq((const volatile char *)fenykl_rd32(sim_ovr(EXIF_ARTIST)),
			    "fenykl: Portra 400 (ClassicChrome)"));
	main_exif_sel = 0;
	main_exif_tick();
	CHECK(64, fenykl_rd32(sim_ovr(EXIF_ARTIST)) == (uint32_t)ovr_artist && sim_stock());
	fenykl_wr32(sim_ovr(EXIF_ARTIST), 0);
	fenykl_wr16(FW_PROP_OVERRIDE_VALID, 0);
}

static void sim_refusals(void)
{
	/* A word changed by someone else: the rest goes back, that one is left, off for good. */
	sim_reset();
	main_exif_tick();
	CHECK(70, exif.w[EW_GATE].slot);
	fenykl_wr32(sim_slot(EXIF_ARTIST), (uint32_t)sim_other);
	main_exif_tick();
	CHECK(71, exif.refused && fenykl_rd32(sim_slot(EXIF_ARTIST)) == (uint32_t)sim_other);
	CHECK(72, fenykl_rd32(sim_slot(EXIF_GATE)) == (uint32_t)sim_gate &&
		  fenykl_rd32(sim_slot(EXIF_COPYRIGHT)) == (uint32_t)sim_copyright);
	CHECK(73, exif.foreign == 1);
	fenykl_wr32(sim_slot(EXIF_ARTIST), (uint32_t)sim_artist);
	main_exif_tick();
	CHECK(74, sim_stock() && exif.refused);

	/* A write through the switch copy (a setter past the cache): all back, off. */
	sim_reset();
	main_exif_tick();
	fenykl_wr8(fenykl_rd32(sim_slot(EXIF_GATE)), 0);
	main_exif_tick();
	CHECK(75, exif.refused && sim_stock() && exif.foreign == 0);

	/* A write through the Artist copy (an edit while repointed): all back, off. */
	sim_reset();
	main_exif_tick();
	fenykl_wr8(fenykl_rd32(sim_slot(EXIF_ARTIST)), 'X');
	main_exif_tick();
	CHECK(76, exif.refused && sim_stock() && sim_user_untouched());
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base;
	(void)image_size;
	sim_text();
	sim_switch_on();
	sim_switch_off();
	sim_heads();
	sim_override();
	sim_refusals();
	sim_exit_code = sim_fail;
}
