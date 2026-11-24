/*
 * The E-M10 II "Grain" option (sdk/projects/main/main_grain.c, main_grain_stub.S) on fake firmware
 * words and tables at their real addresses, with grain_fw.S for the stubs' firmware targets, the
 * interrupt mask and the D-cache flush. Checks:
 *  - the chroma stub reaches the null return 0x604BA604 through a1 with d2, d3, a2, a3 and sp as the
 *    caller had them, and counts on core 0;
 *  - the mixer stub calls the helper with the block (context +8 + 6056), writes the stock block words
 *    except source-0 Cb/Cr (1024) and source-1 Y (the gain), and returns for the builder with d0 = d1
 *    = 0 and the builder's caller's registers and stack;
 *  - nothing changes while Off or before the firmware checks; Weak and Strong change the three
 *    words, fill the two key rows (Muted code, key), copy the Muted curve into both tone tables and
 *    set the gain; a new Muted curve is copied again; Off puts every word, row and table back;
 *  - a word, a row or a table holding something else is left alone; a failed firmware check makes
 *    the option inert; the option declaration as cfg and the settings tab accept it.
 * Logging is compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define GRAIN_FNV_I 0x33D6C789u		/* sim tone I: (i * i) >> 6 */
#define GRAIN_FNV_II 0x442BE45Bu	/* sim tone II: min(1023, 5 i) */
#include "../../../sdk/projects/main/main_grain.c"

/* main_grp_look comes from main_look.c, not linked here */
FENYKL_CFG_GROUP(main_grp_look, "Look", 2);

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_flushes;
uint32_t sim_sp_in, sim_sp_out, sim_d0, sim_d1, sim_d2, sim_d3, sim_a1, sim_a2, sim_a3, sim_hits;
uint32_t sim_helper_a0, sim_helper_hits;
static uint32_t sim_fail;

void sim_enter_chroma(void);
void sim_enter_mixer(uint32_t context);

#define SIM_MUTED_TONE GRAIN_TONE_MUTED

static uint16_t sim_tone_i(unsigned int i)
{
	return (uint16_t)((i * i) >> 6);
}

static uint16_t sim_tone_ii(unsigned int i)
{
	return (uint16_t)(5u * i > 1023u ? 1023u : 5u * i);
}

static uint16_t sim_muted(unsigned int i, unsigned int k)
{
	uint32_t v = k ? 1023u - (1023u - 4u * i) * (1023u - 4u * i) / 1023u : 4u * i;

	return (uint16_t)(v > 1023u ? 1023u : v);
}

static void sim_stock(void)
{
	for (unsigned int i = 0; i < sizeof(grain_checks) / sizeof(grain_checks[0]); i++)
		fenykl_wr32(grain_checks[i].addr, grain_checks[i].value);
	for (unsigned int i = 0; i < sizeof(grain_code_head); i++)
		fenykl_wr8(GRAIN_CODE_HEAD + i, grain_code_head[i]);
	for (unsigned int i = 0; i < sizeof(grain_code_tail); i++)
		fenykl_wr8(GRAIN_CODE_TAIL + i, grain_code_tail[i]);
	for (unsigned int i = 0; i < GRAIN_WORDS; i++)
		fenykl_wr32(grain_words[i].word, grain_words[i].stock);
	for (unsigned int i = 0; i < GRAIN_ROWS; i++) {
		fenykl_wr32(grain_rows[i].row, 0);
		fenykl_wr32(grain_rows[i].row + 4u, GRAIN_ROW_EMPTY);
	}
	for (unsigned int i = 0; i < 256; i++) {
		fenykl_wr16(grain_tones[0].addr + 2u * i, sim_tone_i(i));
		fenykl_wr16(grain_tones[1].addr + 2u * i, sim_tone_ii(i));
		fenykl_wr16(SIM_MUTED_TONE + 2u * i, sim_muted(i, 0));
	}
}

static bool sim_tone_is(unsigned int t, int what)
{
	for (unsigned int i = 0; i < 256; i++) {
		uint16_t want = what < 0 ? (t ? sim_tone_ii(i) : sim_tone_i(i)) : sim_muted(i, (unsigned)what);

		if (fenykl_rd16(grain_tones[t].addr + 2u * i) != want)
			return false;
	}
	return true;
}

static bool sim_all_stock(void)
{
	bool ok = sim_tone_is(0, -1) && sim_tone_is(1, -1);

	for (unsigned int i = 0; i < GRAIN_WORDS; i++)
		ok &= fenykl_rd32(grain_words[i].word) == grain_words[i].stock;
	for (unsigned int i = 0; i < GRAIN_ROWS; i++)
		ok &= fenykl_rd32(grain_rows[i].row) == 0 &&
		      fenykl_rd32(grain_rows[i].row + 4u) == GRAIN_ROW_EMPTY;
	return ok;
}

static bool sim_all_on(int muted)
{
	bool ok = sim_tone_is(0, muted) && sim_tone_is(1, muted);

	for (unsigned int i = 0; i < GRAIN_WORDS; i++)
		ok &= fenykl_rd32(grain_words[i].word) == (uint32_t)grain_words[i].stub;
	for (unsigned int i = 0; i < GRAIN_ROWS; i++)
		ok &= fenykl_rd32(grain_rows[i].row) == grain_rows[i].key &&
		      fenykl_rd32(grain_rows[i].row + 4u) == GRAIN_MUTED_CODE;
	return ok;
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_grain_tick();
}

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

/* The option as cfg and the settings tab accept it (as test_main_look.c). */
static void sim_option(void)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_grain_sel;

	CHECK(60, o->type == FENYKL_CFG_ENUM && o->min == 0 && o->def == 0);
	CHECK(61, o->max == (int32_t)GRAIN_LEVELS - 1 && o->max + 1 <= 26);
	CHECK(62, o->label && sim_len(o->label) <= FENYKL_CFG_LABEL_MAX &&
		  sim_len(o->name) <= FENYKL_CFG_NAME_MAX);
	for (int32_t i = 0; i <= o->max; i++) {
		const char *n = o->names[i];

		CHECK(63, n != NULL);
		if (!n)
			return;
		CHECK(64, sim_len(n) >= 1 && sim_len(n) <= FENYKL_CFG_LABEL_MAX);
		for (const char *c = n; *c; c++)
			CHECK(65, *c > ' ' && *c != '=' && *c < 127);
	}
	CHECK(66, grain_levels[1].gain > 0 && grain_levels[2].gain > grain_levels[1].gain &&
		  grain_levels[2].gain <= 1024u);
	for (unsigned int i = 0; i < GRAIN_LEVELS; i++) {
		const struct grain_level *l = &grain_levels[i];

		/* each level: stock but for at most one word (T6 also sets the Y gain) */
		CHECK(67, (l->mode1 == GRAIN_MODE1_STOCK || l->mode1 == 0) && l->gain <= 2048u &&
			  l->coef <= 2048u);
	}
}

/* The mixer stub's block: context +8 holds (block - 6056). */
static uint32_t sim_block[44];
static uint32_t sim_context[4];

static void sim_stubs(void)
{
	const volatile uint32_t *cc = grain_counts(&grain_chroma), *cm = grain_counts(&grain_mixer);

	sim_enter_chroma();
	CHECK(1, sim_hits == 1 && sim_a1 == 0x604BA604u && sim_sp_in == sim_sp_out);
	CHECK(2, sim_d2 == 0x11111111u && sim_d3 == 0x33333333u && sim_a2 == 0x22222222u &&
		 sim_a3 == 0x44444444u);
	CHECK(3, cc[0] == 1 && cc[1] == 0 && cc[2] == 0 && cm[0] == 0);

	for (unsigned int i = 0; i < 44; i++)
		sim_block[i] = 0xA5A5A5A5u;
	sim_context[2] = (uint32_t)sim_block - 6056u;
	main_grain_mode1 = 0x00150000u;
	main_grain_gain = 300;
	main_grain_coef = 700;
	sim_enter_mixer((uint32_t)sim_context);
	CHECK(4, sim_helper_hits == 1 && sim_helper_a0 == (uint32_t)sim_block && sim_block[14] == 0x00FF8000u);
	CHECK(5, sim_block[1] == 0x0EEE2001u && sim_block[16] == 0x002A0000u && sim_block[27] == 0x00150000u);
	CHECK(6, sim_block[17] == 0x04000400u && sim_block[18] == 1024u);	/* source 0: Y, Cb | Cr */
	CHECK(7, sim_block[28] == 300u && sim_block[29] == 0u);		/* source 1: Y gain, Cr 0 */
	CHECK(8, sim_block[0] == 0xA5A5A5A5u && sim_block[19] == 0xA5A5A5A5u && sim_block[30] == 0xA5A5A5A5u &&
		 sim_block[37] == 0xA5A5A5A5u && sim_block[39] == 0xA5A5A5A5u && sim_block[43] == 0xA5A5A5A5u);
	CHECK(43, sim_block[38] == 700u);				/* +152 */
	CHECK(9, sim_d0 == 0 && sim_d1 == 0 && sim_d2 == 0x11111111u && sim_d3 == 0x33333333u &&
		 sim_a2 == 0x22222222u && sim_a3 == 0x44444444u && sim_sp_in == sim_sp_out);
	CHECK(10, cm[0] == 1 && cm[1] == 0 && cc[0] == 1);
	main_grain_mode1 = GRAIN_MODE1_STOCK;
	main_grain_gain = 1024;
	main_grain_coef = 1024;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;
	sim_option();
	sim_stock();

	/* before the firmware checks: inert */
	main_grain_sel = 1;
	sim_run(2 * GRAIN_PERIOD);
	CHECK(11, sim_all_stock());

	main_grain_start();
	CHECK(12, grain_st.ready && main_grain_chroma_base >= 0xA0000000u && main_grain_mixer_base >= 0xA0000000u);
	sim_stubs();

	/* Off: nothing changes */
	main_grain_sel = 0;
	sim_run(2 * GRAIN_PERIOD);
	CHECK(13, sim_all_stock() && !grain_st.on);

	/* Weak: every change in place, the gain */
	main_grain_sel = 1;
	sim_run(GRAIN_PERIOD);
	CHECK(14, sim_tone_is(0, 0) && sim_tone_is(1, 0));
	CHECK(33, fenykl_rd32(grain_rows[0].row) == GRAIN_KEY_I && fenykl_rd32(grain_rows[1].row) == GRAIN_KEY_II);
	CHECK(34, fenykl_rd32(0x605F9D28u) == (uint32_t)main_grain_mixer_stub &&
		  fenykl_rd32(0x6060255Cu) == (uint32_t)main_grain_chroma_stub);
	CHECK(36, fenykl_rd32(0x60602554u) == (uint32_t)main_grain_chroma_stub);
	CHECK(37, fenykl_rd32(grain_rows[0].row + 4u) == GRAIN_MUTED_CODE &&
		  fenykl_rd32(grain_rows[1].row + 4u) == GRAIN_MUTED_CODE);
	CHECK(42, grain_words[0].ours && grain_rows[0].ours && grain_tones[0].ours);
	CHECK(38, grain_st.on);
	CHECK(39, main_grain_gain == grain_levels[1].gain && main_grain_coef == 1024u &&
		  main_grain_mode1 == GRAIN_MODE1_STOCK);
	CHECK(35, sim_all_on(0) && grain_st.on);
	CHECK(15, grain_st.tone_writes == 1 && sim_masked >= 7 && sim_flushes > 0);

	/* kept: no new writes */
	sim_run(2 * GRAIN_PERIOD);
	CHECK(16, sim_all_on(0) && grain_st.tone_writes == 1);

	/* Strong: only the gain */
	main_grain_sel = 2;
	sim_run(GRAIN_PERIOD);
	CHECK(17, sim_all_on(0) && main_grain_gain == grain_levels[2].gain && grain_st.tone_writes == 1);

	/* a test level: its three words, nothing else changes */
	main_grain_sel = 6;
	sim_run(GRAIN_PERIOD);
	CHECK(44, sim_all_on(0) && main_grain_gain == 1024u && main_grain_coef == 0u &&
		  main_grain_mode1 == GRAIN_MODE1_STOCK && grain_st.tone_writes == 1);
	main_grain_sel = 8;
	sim_run(GRAIN_PERIOD);
	CHECK(45, main_grain_mode1 == 0u && main_grain_gain == 256u && main_grain_coef == 1024u);
	main_grain_sel = 2;
	sim_run(GRAIN_PERIOD);

	/* a new Muted curve (main_look.c wrote a recipe's tone): copied again */
	for (unsigned int i = 0; i < 256; i++)
		fenykl_wr16(SIM_MUTED_TONE + 2u * i, sim_muted(i, 1));
	sim_run(GRAIN_PERIOD);
	CHECK(18, sim_all_on(1) && grain_st.tone_writes == 2);

	/* Off: everything back */
	main_grain_sel = 0;
	sim_run(GRAIN_PERIOD);
	CHECK(19, sim_all_stock() && !grain_st.on && grain_st.restores == 1);
	CHECK(20, !grain_words[0].ours && !grain_rows[1].ours && !grain_tones[1].ours);

	/* a foreign mixer word and a foreign tone II: left alone, the rest on, then back */
	fenykl_wr32(0x605F9D28u, 0x60123456u);
	fenykl_wr16(grain_tones[1].addr + 20u, 777u);
	main_grain_sel = 1;
	sim_run(GRAIN_PERIOD);
	CHECK(21, fenykl_rd32(0x605F9D28u) == 0x60123456u && !grain_words[2].ours && grain_st.refused > 0);
	CHECK(22, fenykl_rd32(0x60602554u) == (uint32_t)main_grain_chroma_stub && grain_words[0].ours);
	CHECK(23, fenykl_rd16(grain_tones[1].addr + 20u) == 777u && !grain_tones[1].ours);
	CHECK(24, sim_tone_is(0, 1) && grain_tones[0].ours && grain_rows[0].ours && grain_rows[1].ours);
	main_grain_sel = 0;
	sim_run(GRAIN_PERIOD);
	CHECK(25, fenykl_rd32(0x605F9D28u) == 0x60123456u && fenykl_rd32(0x60602554u) == 0x604BA53Du);
	CHECK(26, sim_tone_is(0, -1) && fenykl_rd16(grain_tones[1].addr + 20u) == 777u);
	CHECK(27, fenykl_rd32(grain_rows[0].row) == 0 && fenykl_rd32(grain_rows[1].row + 4u) == GRAIN_ROW_EMPTY);

	/* a key row someone else filled: left alone */
	sim_stock();
	fenykl_wr32(grain_rows[1].row, 0x01020099u);
	main_grain_sel = 1;
	sim_run(GRAIN_PERIOD);
	CHECK(28, fenykl_rd32(grain_rows[1].row) == 0x01020099u && !grain_rows[1].ours && grain_rows[0].ours);
	main_grain_sel = 0;
	sim_run(GRAIN_PERIOD);
	CHECK(29, fenykl_rd32(grain_rows[0].row) == 0 && fenykl_rd32(grain_rows[1].row) == 0x01020099u);

	/* a failed firmware check (Muted's descriptor row differs): inert */
	sim_stock();
	fenykl_wr32(0x60601FA8u, 0x604B9170u);
	main_grain_start();
	CHECK(30, !grain_st.ready);
	main_grain_sel = 2;
	sim_run(2 * GRAIN_PERIOD);
	fenykl_wr32(0x60601FA8u, GRAIN_MUTED_CODE);
	CHECK(31, sim_all_stock() && !grain_st.on);

	/* a tone table that is not the exact stock: inert */
	sim_stock();
	fenykl_wr16(grain_tones[0].addr, 1u);
	main_grain_start();
	CHECK(32, !grain_st.ready);

	sim_exit_code = sim_fail;
}
