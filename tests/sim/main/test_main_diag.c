/*
 * The E-M10 II grain diagnosis (sdk/projects/main/main_diag.c, main_diag_stub.S) on fake jump-table
 * words at their real addresses. Checks: the stubs reach the stock targets (placed by the test at
 * 0x604BA53D / 0x604ACC95) with d2, d3, a2, a3 and the stack pointer exactly as the caller had
 * them and the jump register (a1 / a0) holding the stock target as after the firmware's own jump, and count per core; the entries are repointed only from their stock targets and put back
 * when the option goes off; an entry holding something else is left alone. Logging is compiled out.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#include "../../../sdk/projects/main/main_diag.c"

/* main_grp_look comes from main_look.c, not linked here */
FENYKL_CFG_GROUP(main_grp_look, "Look", 2);

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_sp_in, sim_sp_out, sim_d2, sim_d3, sim_a2, sim_a3, sim_a0, sim_a1, sim_hits;
static uint32_t sim_fail;

void sim_enter_chroma(void);
void sim_enter_mixer(void);

static bool sim_regs_ok(void)
{
	return sim_sp_in == sim_sp_out && sim_d2 == 0x11111111u && sim_d3 == 0x33333333u &&
	       sim_a2 == 0x22222222u && sim_a3 == 0x44444444u;
}

static void sim_run(unsigned int ticks)
{
	while (ticks--)
		main_diag_tick();
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base, (void)image_size;
	for (unsigned int i = 0; i < DIAG_N; i++)
		fenykl_wr32(diag_entries[i].word, diag_entries[i].stock);
	main_diag_start();
	const volatile uint32_t *cc = diag_counts(&diag_chroma), *cm = diag_counts(&diag_mixer);

	/* the stubs, called directly: transparent, counted on core 0 */
	sim_enter_chroma();
	CHECK(1, sim_hits == 1 && sim_regs_ok() && sim_a1 == 0x604BA53Du);
	sim_enter_chroma();
	CHECK(2, sim_hits == 2 && sim_regs_ok() && cc[0] == 2 && cc[1] == 0 && cc[2] == 0);
	sim_enter_mixer();
	CHECK(3, sim_hits == 3 && sim_regs_ok() && sim_a0 == 0x604ACC95u && cm[0] == 1 && cc[0] == 2);

	/* option on (default): every word points at its stub */
	main_diag_on = 1;
	sim_run(DIAG_PERIOD);
	CHECK(4, fenykl_rd32(0x60602554u) == (uint32_t)main_diag_chroma_stub &&
		  fenykl_rd32(0x6060255Cu) == (uint32_t)main_diag_chroma_stub &&
		  fenykl_rd32(0x605F9D28u) == (uint32_t)main_diag_mixer_stub);
	CHECK(5, diag_entries[0].swapped && diag_entries[1].swapped && diag_entries[2].swapped);

	/* off: stock targets back */
	main_diag_on = 0;
	sim_run(DIAG_PERIOD);
	CHECK(6, fenykl_rd32(0x60602554u) == 0x604BA53Du && fenykl_rd32(0x6060255Cu) == 0x604BA53Du &&
		  fenykl_rd32(0x605F9D28u) == 0x604ACC95u);
	CHECK(7, !diag_entries[0].swapped && !diag_entries[2].swapped);

	/* a word holding something else is never written */
	fenykl_wr32(0x605F9D28u, 0x60123456u);
	main_diag_on = 1;
	sim_run(DIAG_PERIOD);
	CHECK(8, fenykl_rd32(0x605F9D28u) == 0x60123456u && !diag_entries[2].swapped);
	CHECK(9, fenykl_rd32(0x60602554u) == (uint32_t)main_diag_chroma_stub);

	sim_exit_code = sim_fail;
}
