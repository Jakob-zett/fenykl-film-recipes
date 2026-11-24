/*
 * The E-M10 II "Muted look" option (sdk/projects/main/main_look.c) on fake Muted descriptor words and
 * stock tables at their real addresses (a deterministic byte pattern with its own checksums), with
 * look_fw.S for the interrupt mask and the D-cache flush. Checks: nothing stored while Stock; the
 * first store (uncached copy = stock + recipe, stock untouched, both tables); kept without a new
 * store; a recipe change into the other copy, the old one left as it was; no refill of a copy that
 * rested less than the quiet time; the restore to Stock; the refusal on a stock checksum mismatch
 * and on a word holding neither stock nor copy; a word the firmware put back to stock (copy dropped,
 * stored again); and the option declaration as cfg and the settings tab accept it. Logging is
 * compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failed check.
 */
/* The log library is not initialised in the simulator: every log call compiles to nothing. */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define LOOK_TONE_FNV 0xF31391C5u	/* sim tone table: min(1023, 4 i) */
#define LOOK_FNV_SRGB 0xFB520E15u
#define LOOK_FNV_ADOBE 0xD4F34CBDu
#include "../../../sdk/projects/main/main_look.c"
#include "../../../sdk/projects/main/main_refresh.c"

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_psw, sim_flushes;	/* look_fw.S */
static uint32_t sim_fail;

#define SIM_LO 0x605EEFF0u
#define SIM_HI (0x605EFBC4u + LOOK_TABLE_BYTES)

static uint8_t sim_pat(uint32_t a)
{
	return (uint8_t)(a * 7u + (a >> 8) * 13u + 3u);
}

static void sim_stock(void)
{
	for (uint32_t a = SIM_LO; a < SIM_HI; a++)
		fenykl_wr8(a, sim_pat(a));
	fenykl_wr32(look_tables[0].word, look_tables[0].stock);
	fenykl_wr32(look_tables[1].word, look_tables[1].stock);
}

static bool sim_stock_intact(void)
{
	for (uint32_t a = SIM_LO; a < SIM_HI; a++)
		if (fenykl_rd8(a) != sim_pat(a))
			return false;
	return true;
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_look_tick();
}

/* Copy (table t, copy k) equals the stock table with recipe r applied. */
/* Copy (table t, copy k) holds recipe r: the stock bytes, for a recipe with coefficients the PEN-F
   template over the first 3028 bytes with the recipe's H/S/L in every record, the stock bytes after
   it. */
static bool sim_copy_is(unsigned int t, unsigned int k, int r)
{
	const volatile uint8_t *c = look_copy(t, k);
	const struct look_recipe *rc = &look_recipes[r];

	for (uint32_t i = 0; i < LOOK_TABLE_BYTES; i++) {
		uint8_t want = sim_pat(look_tables[t].stock + i);

		if (rc->coef && i < LOOK_TEMPLATE_BYTES) {
			uint32_t rec = i / LOOK_RECORD_BYTES, off = i % LOOK_RECORD_BYTES;

			want = look_penf_template[i];
			if (rec < LOOK_RECORDS && off >= 12u && off < 18u) {
				uint16_t v = (uint16_t)rc->coef[rec][(off - 12u) / 2u];

				want = (off & 1u) ? (uint8_t)(v >> 8) : (uint8_t)v;
			}
		}
		if (c[i] != want)
			return false;
	}
	return true;
}

static uint32_t sim_word(unsigned int t)
{
	return fenykl_rd32(look_tables[t].word);
}

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

/* The option as cfg (fcfg_opt_ok) and the settings tab (fui_opt_ok) accept it: one plain, short,
   non-NULL name per recipe, at most the tab's 26 values, label and name within their limits. */
static void sim_option(void)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_look_sel;

	CHECK(40, o->type == FENYKL_CFG_ENUM && o->min == 0 && o->def == 0);
	CHECK(41, o->max == (int32_t)LOOK_RECIPES - 1 && o->max + 1 <= 26);
	CHECK(42, o->label && sim_len(o->label) <= FENYKL_CFG_LABEL_MAX &&
		  sim_len(o->name) <= FENYKL_CFG_NAME_MAX);
	for (int32_t i = 0; i <= o->max; i++) {
		const char *n = o->names[i];

		CHECK(43, n != NULL);
		if (!n)
			return;
		CHECK(44, sim_len(n) >= 1 && sim_len(n) <= FENYKL_CFG_LABEL_MAX);
		for (const char *c = n; *c; c++)
			CHECK(45, *c > ' ' && *c != '=' && *c < 127);
		CHECK(46, n == look_recipes[i].name || sim_len(n) == sim_len(look_recipes[i].name));
	}
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;
	sim_option();
	sim_stock();
	for (unsigned int i = 0; i < 256; i++)
		fenykl_wr16(LOOK_TONE_ADDR + 2u * i, (uint16_t)(4u * i > 1023u ? 1023u : 4u * i));
	main_look_start();
	CHECK(50, look_tone.ready);

	/* Stock: nothing stored */
	main_look_sel = 0;
	sim_run(30);
	CHECK(1, sim_word(0) == look_tables[0].stock && sim_word(1) == look_tables[1].stock);
	CHECK(2, look_st.stores == 0 && sim_masked == 0);

	/* recipe 1 (Test): both tables point at copy 0 = stock + recipe, under the mask, flushed */
	main_look_sel = 1;
	sim_run(LOOK_PERIOD);
	CHECK(3, sim_word(0) == look_ptr(0, 0) && sim_word(1) == look_ptr(1, 0));
	CHECK(4, look_ptr(0, 0) >= 0xA0000000u && look_ptr(0, 0) % 64 == 0);
	CHECK(5, sim_copy_is(0, 0, 1) && sim_copy_is(1, 0, 1));
	CHECK(6, sim_stock_intact());
	CHECK(7, sim_masked == 2 && sim_psw == 0x700 && sim_flushes >= 4);
	CHECK(8, look_st.stores == 2);
	CHECK(47, look_copy(0, 0)[3024] == 0xFF && look_copy(0, 0)[3025] == 0x0F);	/* all 12 records */

	/* kept */
	sim_run(5 * LOOK_PERIOD);
	CHECK(9, look_st.stores == 2 && sim_word(0) == look_ptr(0, 0));

	/* recipe 2: into copy 1, copy 0 untouched */
	main_look_sel = 2;
	sim_run(LOOK_PERIOD);
	CHECK(10, sim_word(0) == look_ptr(0, 1) && sim_word(1) == look_ptr(1, 1));
	CHECK(11, sim_copy_is(0, 1, 2));
	CHECK(31, sim_copy_is(0, 0, 1));
	CHECK(32, sim_copy_is(1, 1, 2));

	/* recipe 3 at once: copy 0 rests for LOOK_QUIET first, then takes it */
	main_look_sel = 3;
	sim_run(LOOK_PERIOD);
	CHECK(12, sim_word(0) == look_ptr(0, 1) && sim_copy_is(0, 0, 1));
	sim_run(LOOK_QUIET + LOOK_PERIOD);
	CHECK(13, sim_word(0) == look_ptr(0, 0) && sim_copy_is(0, 0, 3) && sim_copy_is(0, 1, 2));

	/* Stock again: stock words back */
	main_look_sel = 0;
	sim_run(LOOK_PERIOD);
	CHECK(14, sim_word(0) == look_tables[0].stock && sim_word(1) == look_tables[1].stock);
	CHECK(15, look_st.active[0] == -1 && look_st.restores == 2 && sim_stock_intact());

	/* a stock table that is not the expected one: refused, word left alone */
	fenykl_wr8(0x605EEFF0u + 100u, (uint8_t)(sim_pat(0x605EEFF0u + 100u) ^ 0x5A));
	main_look_sel = 1;
	sim_run(LOOK_QUIET + 2 * LOOK_PERIOD);
	CHECK(16, sim_word(0) == look_tables[0].stock && look_st.refused > 0);
	fenykl_wr8(0x605EEFF0u + 100u, sim_pat(0x605EEFF0u + 100u));
	sim_run(LOOK_PERIOD);
	CHECK(17, sim_word(0) == look_ptr(0, (unsigned int)look_st.active[0]) && look_st.active[0] >= 0);
	CHECK(18, sim_copy_is(0, (unsigned int)look_st.active[0], 1));

	/* the firmware put the stock word back (reload): copy dropped, stored again */
	unsigned int was = (unsigned int)look_st.active[0];

	fenykl_wr32(look_tables[0].word, look_tables[0].stock);
	sim_run(LOOK_PERIOD);
	CHECK(19, look_st.active[0] == -1 || sim_word(0) != look_tables[0].stock);
	sim_run(LOOK_QUIET + 2 * LOOK_PERIOD);
	CHECK(20, look_st.active[0] >= 0 && sim_word(0) == look_ptr(0, (unsigned int)look_st.active[0]));
	CHECK(21, sim_copy_is(0, (unsigned int)look_st.active[0], 1));
	(void)was;

	/* a word holding something else: never written */
	main_look_sel = 0;
	sim_run(LOOK_PERIOD);
	fenykl_wr32(look_tables[1].word, 0x61234560u);
	main_look_sel = 4;
	sim_run(LOOK_QUIET + 2 * LOOK_PERIOD);
	CHECK(22, sim_word(1) == 0x61234560u && look_st.active[1] == -1);
	CHECK(23, sim_word(0) == look_ptr(0, (unsigned int)look_st.active[0]));
	CHECK(24, sim_stock_intact());

	/* tone and WB: recipe 2 (first Fuji look) writes its curve and reports its gains */
	main_look_sel = 2;
	sim_run(LOOK_PERIOD);
	CHECK(51, look_tone_is(look_recipes[2].tone) && look_tone.now == look_recipes[2].tone);
	CHECK(52, main_look_wb_gain_r() == look_recipes[2].wb_r && main_look_wb_gain_b() == look_recipes[2].wb_b);
	/* Stock: stock curve back, unity gains */
	main_look_sel = 0;
	sim_run(LOOK_PERIOD);
	CHECK(53, look_tone_is(NULL) && fenykl_rd16(LOOK_TONE_ADDR + 2u * 100u) == 400u);
	CHECK(54, main_look_wb_gain_r() == 4096 && main_look_wb_gain_b() == 4096);
	/* a table the firmware changed is left alone */
	fenykl_wr16(LOOK_TONE_ADDR + 2u * 10u, 7u);
	main_look_sel = 2;
	sim_run(LOOK_PERIOD);
	CHECK(55, fenykl_rd16(LOOK_TONE_ADDR + 2u * 10u) == 7u && look_tone.refused);

	sim_exit_code = sim_fail;
}
