/*
 * The E-M10 II "Vignette" option (sdk/projects/main/main_vignette.c) on fake curves at their real
 * addresses (a deterministic falloff with its own checksum), with look_fw.S for the interrupt mask
 * and the D-cache flush. Checks: the option declaration as cfg and the settings tab accept it;
 * nothing written while Stock; Off writes 1024 everywhere, Strong and Heavy the scaled darkening,
 * Stock the exact stock values back; the flat curve before and the bit table after the seven curves
 * are never touched; a curve the firmware changed is left alone for good; a stock checksum mismatch
 * makes the option inert. Logging is compiled out. plugin_main sets sim_exit_code to 0 or the
 * number of the first failed check.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define VIG_FNV 0xCC06DB43u		/* sim curves: 1024 - min(1024, 5 i (c + 2)) */
#include "../../../sdk/projects/main/main_vignette.c"

/* main_grp_look comes from main_look.c, not linked here */
FENYKL_CFG_GROUP(main_grp_look, "Look", 2);

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_psw, sim_flushes;	/* look_fw.S */
static uint32_t sim_fail;

#define SIM_FLAT 0x605D6464u
#define SIM_BITS 0x605D6864u

static uint16_t sim_curve(unsigned int c, unsigned int i)
{
	uint32_t d = 5u * i * (c + 2u);

	return (uint16_t)(1024u - (d > 1024u ? 1024u : d));
}

static void sim_stock(void)
{
	for (unsigned int i = 0; i < 64; i++)
		fenykl_wr16(SIM_FLAT + 2u * i, 1024u);
	for (unsigned int c = 0; c < VIG_CURVES; c++)
		for (unsigned int i = 0; i < 64; i++)
			fenykl_wr16(VIG_ADDR + 128u * c + 2u * i, sim_curve(c, i));
	fenykl_wr32(SIM_BITS, 0x600Cu);
	fenykl_wr32(SIM_BITS + 4u, 0x5A5A5A5Au);
}

static bool sim_neighbours(void)
{
	for (unsigned int i = 0; i < 64; i++)
		if (fenykl_rd16(SIM_FLAT + 2u * i) != 1024u)
			return false;
	return fenykl_rd32(SIM_BITS) == 0x600Cu && fenykl_rd32(SIM_BITS + 4u) == 0x5A5A5A5Au;
}

/* The curves hold stock darkening times k / 256 (k < 0: stock). */
static bool sim_holds(int32_t k)
{
	for (unsigned int c = 0; c < VIG_CURVES; c++)
		for (unsigned int i = 0; i < 64; i++) {
			int32_t v = sim_curve(c, i), want = v;

			if (k >= 0) {
				int32_t d = ((1024 - v) * k + 128) >> 8;

				want = d >= 1024 ? 0 : 1024 - d;
			}
			if (fenykl_rd16(VIG_ADDR + 128u * c + 2u * i) != (uint16_t)want)
				return false;
		}
	return true;
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_vignette_tick();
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
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_vignette_sel;

	CHECK(40, o->type == FENYKL_CFG_ENUM && o->min == 0 && o->def == 0);
	CHECK(41, o->max == (int32_t)VIG_LEVELS - 1 && o->max + 1 <= 26);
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
		CHECK(46, sim_len(n) == sim_len(vig_levels[i].name));
	}
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;
	sim_option();
	sim_stock();
	main_vignette_start();
	CHECK(1, vig.ready && vig.now == 0);

	/* Stock: nothing written */
	main_vignette_sel = 0;
	sim_run(4 * VIG_PERIOD);
	CHECK(2, vig.writes == 0 && sim_masked == 0 && sim_holds(-1));

	/* Off: no darkening anywhere, under the mask, flushed */
	main_vignette_sel = 1;
	sim_run(VIG_PERIOD);
	CHECK(3, sim_holds(0) && vig.writes == 1 && sim_masked == 1 && sim_flushes >= 1);
	CHECK(4, sim_neighbours());
	sim_run(4 * VIG_PERIOD);
	CHECK(5, vig.writes == 1);			/* kept, not rewritten */

	/* Soft, Strong and Heavy: the scaled stock darkening, clamped at 0 */
	main_vignette_sel = 2;
	sim_run(VIG_PERIOD);
	CHECK(6, sim_holds(128));
	main_vignette_sel = 3;
	sim_run(VIG_PERIOD);
	CHECK(7, sim_holds(384) && fenykl_rd16(VIG_ADDR + 2u * 63u) == 79u);
	main_vignette_sel = 4;
	sim_run(VIG_PERIOD);
	CHECK(8, sim_holds(512) && fenykl_rd16(VIG_ADDR + 2u * 63u) == 0u && sim_neighbours());

	/* Stock: the exact stock values back */
	main_vignette_sel = 0;
	sim_run(VIG_PERIOD);
	CHECK(9, sim_holds(-1) && vig.now == 0 && sim_neighbours());

	/* a curve the firmware changed is left alone, for good */
	main_vignette_sel = 1;
	sim_run(VIG_PERIOD);
	fenykl_wr16(VIG_ADDR + 128u * 3u + 2u * 5u, 777u);
	main_vignette_sel = 3;
	sim_run(2 * VIG_PERIOD);
	CHECK(10, vig.refused && fenykl_rd16(VIG_ADDR + 128u * 3u + 2u * 5u) == 777u);
	CHECK(11, fenykl_rd16(VIG_ADDR) == 1024u && vig.now == 1);
	main_vignette_sel = 0;
	sim_run(2 * VIG_PERIOD);
	CHECK(12, fenykl_rd16(VIG_ADDR + 128u * 3u + 2u * 5u) == 777u);

	/* a stock checksum mismatch: inert */
	sim_stock();
	fenykl_wr16(VIG_ADDR + 128u * 6u + 2u * 1u, 1000u);
	vig.ready = vig.refused = false;
	vig.now = 0;
	vig.writes = 0;
	main_vignette_start();
	main_vignette_sel = 1;
	sim_run(4 * VIG_PERIOD);
	CHECK(13, !vig.ready && vig.writes == 0 && fenykl_rd16(VIG_ADDR + 2u * 10u) == sim_curve(0, 10));

	sim_exit_code = sim_fail;
}
