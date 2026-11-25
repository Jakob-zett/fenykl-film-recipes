/*
 * The E-M10 II "Grain size" option (sdk/projects/main/main_grain_size.c, main_grain_size_stub.S) on
 * fake firmware words at their real addresses, with grain_size_fw.S for the dispatcher's calls, the
 * fake stock kind-3 entry, the interrupt mask and the D-cache flush. Checks:
 *  - the option declaration as cfg and the settings tab accept it;
 *  - nothing changes before the firmware checks or while Off; a level stores its factor, then points
 *    the kind-3 entry 0x605D1108 at the stub; Off puts the stock target back;
 *  - the stub, entered as the dispatcher does, shrinks only the grain texture request (stage 0xF002,
 *    formats 0x0304 -> 0x03A2, 1:1) to destination * q / 4096 (width, height, resize input, halves),
 *    counts on core 0, keeps the last destination, and reaches the stock entry with a0, d2, d3, a2,
 *    a3, sp and MDR as the dispatcher passed them; any other request reaches it unchanged;
 *  - a foreign word is left alone; a failed firmware check makes the option inert.
 * Logging is compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#include "../../../sdk/projects/main/main_grain_size.c"

/* main_grp_look comes from main_look.c, not linked here */
FENYKL_CFG_GROUP(main_grp_look, "Look", 2);

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_flushes;
uint32_t sim_sp_in, sim_sp_out, sim_a0, sim_d2, sim_d3, sim_a2, sim_a3, sim_mdr, sim_hits;
static uint32_t sim_fail;

void sim_enter_kind3(uint32_t local);
extern char sim_after_calls[], sim_kind3[], sim_kind3_end[];

static uint8_t sim_fake[64];		/* the fake kind-3 entry's code */
static uint32_t sim_request[624 / 4];
static uint32_t sim_context[2], sim_local[2];

static void sim_stock(void)
{
	for (unsigned int i = 0; i < sizeof(gsize_checks) / sizeof(gsize_checks[0]); i++)
		fenykl_wr32(gsize_checks[i].addr, gsize_checks[i].value);
	for (unsigned int k = 0; k < sizeof(gsize_code) / sizeof(gsize_code[0]); k++)
		for (unsigned int i = 0; i < gsize_code[k].n; i++)
			fenykl_wr8(gsize_code[k].addr + i, gsize_code[k].bytes[i]);
	fenykl_wr32(GSIZE_WORD, GSIZE_STOCK);
}

/* the fake entry back over the stock bytes the check read */
static void sim_fake_back(void)
{
	for (unsigned int i = 0; i < sizeof(sim_fake); i++)
		fenykl_wr8(GSIZE_STOCK + i, sim_fake[i]);
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_grain_size_tick();
}

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

static uint16_t sim_h(unsigned int offset)
{
	return ((volatile uint16_t *)sim_request)[offset / 2];
}

static void sim_set_h(unsigned int offset, uint16_t v)
{
	((volatile uint16_t *)sim_request)[offset / 2] = v;
}

/* the texture builder's first request for a format: source 1536 wide, 1:1 */
static void sim_texture_request(uint16_t w, uint16_t h, uint16_t stride_dst)
{
	for (unsigned int i = 0; i < 624 / 4; i++)
		sim_request[i] = 0xA5A5A5A5u;
	sim_set_h(12, 0xF002);
	((volatile uint8_t *)sim_request)[16] = 3;
	sim_set_h(28, 0x0304);
	sim_set_h(30, 1536);
	sim_set_h(32, w);
	sim_set_h(34, h);
	sim_set_h(36, w);
	sim_set_h(38, h);
	sim_set_h(40, 0);
	sim_set_h(42, 0);
	sim_set_h(44, w / 2);
	sim_set_h(46, h / 2);
	sim_set_h(284, 0x03A2);
	sim_set_h(286, stride_dst);
	sim_set_h(288, w);
	sim_set_h(290, h);
}

static bool sim_request_is(uint16_t w, uint16_t h)
{
	return sim_h(32) == w && sim_h(34) == h && sim_h(36) == w && sim_h(38) == h &&
	       sim_h(44) == w / 2 && sim_h(46) == h / 2 && sim_h(40) == 0 && sim_h(42) == 0 &&
	       sim_h(30) == 1536 && sim_request[12 / 4] != 0xA5A5A5A5u && sim_request[48 / 4] == 0xA5A5A5A5u &&
	       sim_request[292 / 4] == 0xA5A5A5A5u;
}

/* one dispatch: the fake entry was reached with the dispatcher's registers */
static bool sim_dispatch(void)
{
	uint32_t hits = sim_hits;

	sim_context[1] = (uint32_t)sim_request;
	sim_local[0] = (uint32_t)sim_context;
	sim_local[1] = 0;
	sim_enter_kind3((uint32_t)sim_local);
	return sim_hits == hits + 1 && sim_a0 == (uint32_t)sim_local && sim_d2 == 0x11111111u &&
	       sim_d3 == 0x33333333u && sim_a2 == 0x22222222u && sim_a3 == 0x44444444u &&
	       sim_mdr == (uint32_t)sim_after_calls && sim_sp_out == sim_sp_in;
}

static void sim_option(void)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_grain_size_sel;

	CHECK(60, o->type == FENYKL_CFG_ENUM && o->min == 0 && o->def == 0);
	CHECK(61, o->max == (int32_t)GSIZE_LEVELS - 1 && o->max + 1 <= 26);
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
	CHECK(66, gsize_q[0] == 4096u);
	for (unsigned int i = 1; i < GSIZE_LEVELS; i++)
		CHECK(67, gsize_q[i] >= 1024u && gsize_q[i] < gsize_q[i - 1]);
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	const volatile uint32_t *n = gsize_counts();

	(void)load_base, (void)image_size;
	CHECK(59, sim_kind3 == (char *)GSIZE_STOCK && sim_kind3_end - sim_kind3 <= (int)sizeof(sim_fake));
	for (unsigned int i = 0; i < sizeof(sim_fake); i++)
		sim_fake[i] = fenykl_rd8(GSIZE_STOCK + i);
	sim_option();
	sim_stock();

	/* before the firmware checks: inert */
	main_grain_size_sel = 2;
	sim_run(2 * GSIZE_PERIOD);
	CHECK(1, fenykl_rd32(GSIZE_WORD) == GSIZE_STOCK);

	main_grain_size_start();
	CHECK(2, gsize_st.ready && main_grain_size_base >= 0xA0000000u);
	sim_fake_back();

	/* Off: nothing changes */
	main_grain_size_sel = 0;
	sim_run(2 * GSIZE_PERIOD);
	CHECK(3, fenykl_rd32(GSIZE_WORD) == GSIZE_STOCK && !gsize_st.ours && main_grain_size_q == 4096u);

	/* stock target: a texture request reaches the stock entry unchanged */
	sim_texture_request(1536, 736, 736);
	CHECK(4, sim_dispatch() && sim_request_is(1536, 736) && n[0] == 0);

	/* x2: factor, then the word */
	main_grain_size_sel = 2;
	sim_run(GSIZE_PERIOD);
	CHECK(5, fenykl_rd32(GSIZE_WORD) == (uint32_t)main_grain_size_stub && gsize_st.ours &&
		 main_grain_size_q == 2048u && sim_masked > 0 && sim_flushes > 0);

	sim_texture_request(1536, 736, 736);
	CHECK(6, sim_dispatch());
	CHECK(7, sim_request_is(768, 368));
	CHECK(8, n[0] == 1 && n[1] == 0 && n[2] == 0 && main_grain_size_last == (1536u | 736u << 16));

	/* format 2 (896 x 480) and 4 (first job 1536 x 1088) */
	sim_texture_request(896, 480, 480);
	CHECK(9, sim_dispatch() && sim_request_is(448, 240) && n[0] == 2);
	sim_texture_request(1536, 1088, 1088);
	CHECK(10, sim_dispatch() && sim_request_is(768, 544) && n[0] == 3);

	/* the same request again (already scaled): left alone */
	CHECK(11, sim_dispatch() && sim_request_is(768, 544) && n[0] == 3);

	/* other requests: unchanged */
	sim_texture_request(1536, 736, 736);
	sim_set_h(12, 0x0100);
	CHECK(12, sim_dispatch() && sim_request_is(1536, 736) && n[0] == 3);
	sim_texture_request(1536, 736, 736);
	sim_set_h(28, 0x0300);
	CHECK(13, sim_dispatch() && sim_request_is(1536, 736) && n[0] == 3);
	sim_texture_request(1536, 736, 736);
	sim_set_h(284, 0x03A4);
	CHECK(14, sim_dispatch() && sim_request_is(1536, 736) && n[0] == 3);

	/* x3 and x1.5: the factor only, the word stays */
	main_grain_size_sel = 3;
	sim_run(GSIZE_PERIOD);
	CHECK(15, main_grain_size_q == 1365u && gsize_st.ours && gsize_st.q_set == 2);
	sim_texture_request(1536, 736, 736);
	CHECK(16, sim_dispatch() && sim_request_is(511, 245) && n[0] == 4);
	main_grain_size_sel = 1;
	sim_run(GSIZE_PERIOD);
	sim_texture_request(1536, 736, 736);
	CHECK(17, sim_dispatch() && sim_request_is(1024, 490) && n[0] == 5);

	/* a factor out of range in the stub (not a level): 1:1 */
	main_grain_size_q = 1000u;
	sim_texture_request(1536, 736, 736);
	CHECK(18, sim_dispatch() && sim_request_is(1536, 736) && n[0] == 5);
	main_grain_size_q = gsize_q[1];

	/* Off: stock target back */
	main_grain_size_sel = 0;
	sim_run(GSIZE_PERIOD);
	CHECK(19, fenykl_rd32(GSIZE_WORD) == GSIZE_STOCK && !gsize_st.ours && gsize_st.restores == 1 &&
		  main_grain_size_q == 4096u);
	sim_texture_request(1536, 736, 736);
	CHECK(20, sim_dispatch() && sim_request_is(1536, 736) && n[0] == 5);

	/* a foreign word: left alone, also when going Off */
	fenykl_wr32(GSIZE_WORD, 0x60123456u);
	main_grain_size_sel = 2;
	sim_run(GSIZE_PERIOD);
	CHECK(21, fenykl_rd32(GSIZE_WORD) == 0x60123456u && !gsize_st.ours && gsize_st.refused > 0);
	main_grain_size_sel = 0;
	sim_run(GSIZE_PERIOD);
	CHECK(22, fenykl_rd32(GSIZE_WORD) == 0x60123456u);

	/* a failed firmware check (dispatcher code differs): inert */
	sim_stock();
	fenykl_wr8(0x6046E9C6u + 2u, 0x11);
	main_grain_size_start();
	CHECK(23, !gsize_st.ready);
	main_grain_size_sel = 2;
	sim_run(2 * GSIZE_PERIOD);
	CHECK(24, fenykl_rd32(GSIZE_WORD) == GSIZE_STOCK);

	/* the kind table differs: inert */
	sim_stock();
	fenykl_wr32(0x605D1134u, 0x6046EDD3u);
	main_grain_size_start();
	CHECK(25, !gsize_st.ready);

	sim_exit_code = sim_fail;
}
