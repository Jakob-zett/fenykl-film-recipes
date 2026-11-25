/*
 * The E-M10 II "Tint" option (sdk/projects/main/main_tint.c, main_tint_stub.S) on fake firmware words
 * and tables at their real addresses, with tint_fw.S for the stub's firmware targets, the interrupt
 * mask and the D-cache flush. Checks:
 *  - the stub returns three curve pointers from the published groups (set by the tone flag, group
 *    R/G/B, entry by mode and space flag) into the selector's three outputs, d0 = 1, with the
 *    builder's registers and stack; with no groups or request +1071 = 2 it goes on to the default;
 *    it counts on core 0;
 *  - nothing changes before the firmware checks, while Off, or while Grain is Off; Look (with Grain
 *    on) fills both key rows (stub, key) and publishes buffer 0 with every stock gamma curve tinted
 *    per channel; a new look goes into the other buffer after the quiet time, a look already built
 *    is published at once; Test has its own split; Off empties the rows and unpublishes;
 *  - a foreign row is left alone; a failed firmware check makes the option inert; the option
 *    declaration as cfg and the settings tab accept it.
 * Logging is compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
/* two looks: A lifts R by 10 and lowers B by 10 everywhere but white, B the reverse at 20 */
#define LOOK_TINT_KNOTS \
	{ "A", { { 10, 10, 10, 10, 10, 10, 10, 10, 0 }, { 0 }, { -10, -10, -10, -10, -10, -10, -10, -10, 0 } } }, \
	{ "B", { { -20, -20, -20, -20, -20, -20, -20, -20, 0 }, { 0 }, { 20, 20, 20, 20, 20, 20, 20, 20, 0 } } },
#include "../../../sdk/projects/main/main_tint.c"

/* from main_look.c and main_grain.c, not linked here */
FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
int32_t main_look_sel, main_grain_sel;

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_flushes, sim_req, sim_out[3], sim_default_hits;
uint32_t sim_sp_in, sim_sp_out, sim_d0, sim_d2, sim_d3, sim_a2, sim_a3;
static uint32_t sim_fail;

void sim_enter_rgb(uint32_t request);

/* fake stock gamma curve u: 4 i + u up to 1023 (rising, distinct per base) */
static uint16_t sim_gamma(unsigned int u, unsigned int i)
{
	return (uint16_t)(4u * i + u > 1023u ? 1023u : 4u * i + u);
}

static uint32_t sim_fnv(uint32_t h, uint32_t addr, uint32_t n)
{
	for (uint32_t i = 0; i < n; i++)
		h = (h ^ fenykl_rd8(addr + i)) * 0x01000193u;
	return h;
}

static void sim_stock(void)
{
	uint32_t h = 0x811C9DC5u;

	for (unsigned int r = 0; r < 16; r++) {
		static const uint32_t keys[16] = { 0, 1, 0xFF0031u, 2, 0x14u, 0x10014u, 6, 0x10006u, 0x20014u,
						   0, 0, 0, 0, 0, 0xFF002Eu, 0xFFFFu };

		fenykl_wr32(TINT_KEY_TABLE + 8u * r, keys[r]);
		fenykl_wr32(TINT_KEY_TABLE + 8u * r + 4u, keys[r] ? 0x604B8100u + r : TINT_ROW_EMPTY);
	}
	for (unsigned int s = 0; s < 2; s++)
		for (unsigned int j = 0; j < 8; j++)
			fenykl_wr32(TINT_GROUPS_STOCK + 32u * s + 4u * j, tint_bases[tint_group_stock[s][j]]);
	for (unsigned int u = 0; u < TINT_BASES; u++) {
		for (unsigned int i = 0; i < 256; i++)
			fenykl_wr16(tint_bases[u] + 2u * i, sim_gamma(u, i));
		h = sim_fnv(h, tint_bases[u], 512u);
	}
	tint_fnv_gamma = h;
	tint_fnv_table = sim_fnv(0x811C9DC5u, TINT_KEY_TABLE, 128u);
	tint_fnv_code = sim_fnv(sim_fnv(0x811C9DC5u, 0x604B8049u, 0x32Au), 0x604BDD42u, 0x4Fu);
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_tint_tick();
}

static bool sim_rows_stock(void)
{
	return fenykl_rd32(tint_rows[0].row) == 0 && fenykl_rd32(tint_rows[0].row + 4u) == TINT_ROW_EMPTY &&
	       fenykl_rd32(tint_rows[1].row) == 0 && fenykl_rd32(tint_rows[1].row + 4u) == TINT_ROW_EMPTY;
}

static bool sim_rows_on(void)
{
	uint32_t stub = (uint32_t)main_tint_rgb_stub;

	return fenykl_rd32(tint_rows[0].row) == 3u && fenykl_rd32(tint_rows[0].row + 4u) == stub &&
	       fenykl_rd32(tint_rows[1].row) == 0x10003u && fenykl_rd32(tint_rows[1].row + 4u) == stub;
}

/* buffer k holds every stock curve with R + r, G unchanged, B + b (clamped, white stock) */
static bool sim_buffer_is(unsigned int k, int r, int b)
{
	const struct tint_buf *buf = tint_buf(k);

	for (unsigned int u = 0; u < TINT_BASES; u++)
		for (unsigned int i = 0; i < 256; i++) {
			int x = sim_gamma(u, i), want[3] = { x + r, x, x + b };

			for (unsigned int ch = 0; ch < 3; ch++) {
				int w = want[ch] < 0 ? 0 : want[ch] > 1023 ? 1023 : want[ch];

				/* towards white the delta falls to 0 over the last knot interval */
				if (x > 895 && ch != 1)
					w = buf->c[u][ch][i];
				if (buf->c[u][ch][i] != w)
					return false;
			}
		}
	for (unsigned int s = 0; s < 2; s++)
		for (unsigned int ch = 0; ch < 3; ch++)
			for (unsigned int j = 0; j < 8; j++)
				if (buf->grp[s][ch][j] != (uint32_t)buf->c[tint_group_stock[s][j]][ch])
					return false;
	return buf->c[0][0][255] <= 1023u;
}

static unsigned int sim_len(const char *s)
{
	unsigned int n = 0;

	while (s[n])
		n++;
	return n;
}

static void sim_option(void)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_tint_sel;

	CHECK(60, o->type == FENYKL_CFG_ENUM && o->min == 0 && o->def == 0 && o->max == 2);
	CHECK(61, o->label && sim_len(o->label) <= FENYKL_CFG_LABEL_MAX &&
		  sim_len(o->name) <= FENYKL_CFG_NAME_MAX);
	for (int32_t i = 0; i <= o->max; i++) {
		const char *n = o->names[i];

		CHECK(62, n != NULL);
		if (!n)
			return;
		CHECK(63, sim_len(n) >= 1 && sim_len(n) <= FENYKL_CFG_LABEL_MAX);
		for (const char *c = n; *c; c++)
			CHECK(64, *c > ' ' && *c != '=' && *c < 127);
	}
	CHECK(65, TINT_LOOKS == 2);
	/* the Test curve is monotone in every channel, black and white stock */
	for (unsigned int ch = 0; ch < 3; ch++) {
		uint16_t last = 0;

		CHECK(66, tint_test.d[ch][0] == 0 && tint_test.d[ch][TINT_KNOTS - 1u] == 0);
		for (unsigned int x = 0; x <= 1023; x++) {
			uint16_t v = tint_point((uint16_t)x, tint_test.d[ch]);

			CHECK(67, v >= last);
			last = v;
		}
	}
}

/* request bytes the stub and the fakes read: +14 mode, +48 space bit 0, +1060 tone, +1071 */
static uint8_t sim_request[1100] __attribute__((aligned(4)));

static void sim_stub(void)
{
	static uint32_t groups[2][3][8];
	const volatile uint32_t *n = (const volatile uint32_t *)FENYKL_UNCACHED(tint_count.n);

	for (unsigned int s = 0; s < 2; s++)
		for (unsigned int ch = 0; ch < 3; ch++)
			for (unsigned int j = 0; j < 8; j++)
				groups[s][ch][j] = 0x1000u * s + 0x100u * ch + j;

	/* no groups: the default, outputs untouched */
	main_tint_groups = 0;
	sim_out[0] = sim_out[1] = sim_out[2] = 0xA5A5A5A5u;
	sim_enter_rgb((uint32_t)sim_request);
	CHECK(1, sim_default_hits == 1 && sim_d0 == 7 && sim_out[0] == 0xA5A5A5A5u && sim_out[2] == 0xA5A5A5A5u);
	CHECK(2, sim_d2 == 0x11111111u && sim_d3 == 0x33333333u && sim_a2 == 0x22222222u &&
		 sim_a3 == 0x44444444u && sim_sp_in == sim_sp_out && n[0] == 1);

	/* groups: three pointers, set 0, entry 2 * (mode & 3) + space */
	main_tint_groups = (uint32_t)groups;
	sim_request[14] = 2;
	sim_request[48] = 1;
	sim_enter_rgb((uint32_t)sim_request);
	CHECK(3, sim_d0 == 1 && sim_out[0] == 0x005u && sim_out[1] == 0x105u && sim_out[2] == 0x205u);
	CHECK(4, sim_d2 == 0x11111111u && sim_d3 == 0x33333333u && sim_a2 == 0x22222222u &&
		 sim_a3 == 0x44444444u && sim_sp_in == sim_sp_out && sim_default_hits == 1 && n[0] == 2);

	/* tone byte 2: the 0x60600940 set */
	sim_request[1060] = 2;
	sim_request[14] = 0;
	sim_request[48] = 0;
	sim_enter_rgb((uint32_t)sim_request);
	CHECK(5, sim_d0 == 1 && sim_out[0] == 0x1000u && sim_out[1] == 0x1100u && sim_out[2] == 0x1200u);

	/* +1071 = 2: the default */
	sim_request[1071] = 2;
	sim_out[1] = 0xA5A5A5A5u;
	sim_enter_rgb((uint32_t)sim_request);
	CHECK(6, sim_default_hits == 2 && sim_d0 == 7 && sim_out[1] == 0xA5A5A5A5u && sim_sp_in == sim_sp_out);
	sim_request[1071] = 0;
	sim_request[1060] = 0;
	main_tint_groups = 0;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;
	sim_option();
	sim_stock();

	/* before the firmware checks: inert */
	main_tint_sel = 1;
	main_grain_sel = 1;
	main_look_sel = 2;
	sim_run(2 * TINT_PERIOD);
	CHECK(10, sim_rows_stock() && main_tint_groups == 0);

	main_tint_start();
	CHECK(11, tint_st.ready && main_tint_count_base >= 0x80000000u);
	sim_stub();

	/* Grain Off: nothing */
	main_grain_sel = 0;
	sim_run(2 * TINT_PERIOD);
	CHECK(12, sim_rows_stock() && main_tint_groups == 0 && !tint_st.on);

	/* Look "A" (Muted look 2) with Grain on: rows, buffer 0 */
	main_grain_sel = 1;
	sim_run(TINT_PERIOD);
	CHECK(13, sim_rows_on() && tint_st.on && tint_st.active == 0 && tint_rows[0].ours && tint_rows[1].ours);
	CHECK(14, main_tint_groups == (uint32_t)tint_buf(0)->grp && main_tint_groups >= 0x80000000u);
	CHECK(15, sim_buffer_is(0, 10, -10));
	CHECK(30, tint_st.builds == 1);
	CHECK(31, sim_masked >= 4);

	/* kept */
	sim_run(2 * TINT_PERIOD);
	CHECK(16, sim_rows_on() && tint_st.builds == 1 && tint_st.active == 0);

	/* Look "B": into buffer 1 (its quiet time is long past) */
	main_look_sel = 3;
	sim_run(TINT_PERIOD);
	CHECK(17, tint_st.active == 1 && main_tint_groups == (uint32_t)tint_buf(1)->grp &&
		  sim_buffer_is(1, -20, 20) && sim_buffer_is(0, 10, -10) && tint_st.builds == 2);

	/* back to "A": buffer 0 still holds it, no build */
	main_look_sel = 2;
	sim_run(TINT_PERIOD);
	CHECK(18, tint_st.active == 0 && tint_st.builds == 2 && sim_rows_on());

	/* Test: buffer 1 was released just now, so it waits the quiet time, then builds */
	main_tint_sel = 2;
	sim_run(TINT_PERIOD);
	CHECK(19, tint_st.active == 0 && tint_st.builds == 2);
	sim_run(TINT_QUIET + TINT_PERIOD);
	CHECK(20, tint_st.active == 1 && tint_st.built[1] == &tint_test && tint_st.builds == 3);
	CHECK(21, tint_buf(1)->c[0][0][32] < sim_gamma(0, 32) && tint_buf(1)->c[0][2][32] > sim_gamma(0, 32) &&
		  tint_buf(1)->c[0][0][192] > sim_gamma(0, 192) && tint_buf(1)->c[0][2][192] < sim_gamma(0, 192) &&
		  tint_buf(1)->c[0][1][100] == sim_gamma(0, 100));

	/* a look without a tint (Muted look Stock): off */
	main_tint_sel = 1;
	main_look_sel = 0;
	sim_run(TINT_PERIOD);
	CHECK(22, sim_rows_stock() && main_tint_groups == 0 && !tint_st.on && tint_st.restores == 1);

	/* Grain Off takes it away too */
	main_look_sel = 2;
	sim_run(TINT_PERIOD);
	CHECK(23, sim_rows_on() && tint_st.on);
	main_grain_sel = 0;
	sim_run(TINT_PERIOD);
	CHECK(24, sim_rows_stock() && main_tint_groups == 0 && tint_st.restores == 2);

	/* a row someone else filled: left alone, the other one ours */
	fenykl_wr32(tint_rows[1].row, 0x00020003u);
	main_grain_sel = 1;
	sim_run(TINT_PERIOD);
	CHECK(25, fenykl_rd32(tint_rows[1].row) == 0x00020003u && !tint_rows[1].ours && tint_rows[0].ours &&
		  tint_st.refused > 0);
	main_tint_sel = 0;
	sim_run(TINT_PERIOD);
	CHECK(26, fenykl_rd32(tint_rows[0].row) == 0 && fenykl_rd32(tint_rows[1].row) == 0x00020003u);

	/* a failed firmware check (a default group word differs): inert */
	sim_stock();
	fenykl_wr32(TINT_GROUPS_STOCK + 4u, 0x605D8344u);
	main_tint_start();
	CHECK(27, !tint_st.ready);
	main_tint_sel = 2;
	sim_run(2 * TINT_PERIOD);
	CHECK(28, sim_rows_stock() && main_tint_groups == 0);

	/* a gamma curve that is not the stock one: inert */
	sim_stock();
	tint_fnv_gamma ^= 1u;
	main_tint_start();
	CHECK(29, !tint_st.ready);

	sim_exit_code = sim_fail;
}
