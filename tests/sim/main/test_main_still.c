/*
 * The E-M10 II "photo in flight" gate (sdk/projects/main/main_still.c) through main_still_step,
 * the PRIM in-use mask given directly. Checks: idle is not busy; a frame in use is busy from its
 * first tick and counts one flight however the mask changes; after the last frame is free the gate
 * stays busy for STILL_MARGIN ticks, then opens; a frame in use during the margin is a new flight
 * and closes the margin; the longest flight is kept. Logging is compiled out. plugin_main sets
 * sim_exit_code to 0 or the number of the first failed check.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#include "../../../sdk/projects/main/main_still.c"

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
static uint32_t sim_fail;

/* n ticks with mask used; true if every one was busy (all = true) or none was (all = false) */
static bool sim_run(uint32_t used, unsigned int n, bool all)
{
	bool ok = true;

	for (unsigned int i = 0; i < n; i++)
		if (main_still_step(used) != all)
			ok = false;
	return ok;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base;
	(void)image_size;
	CHECK(1, sim_run(0, 10, false) && still_st.flights == 0);

	/* a photo: 20 ticks in flight, the mask growing as a second frame comes in */
	CHECK(2, sim_run(0x2, 10, true) && sim_run(0x6, 10, true) && still_st.flights == 1);

	/* free: STILL_MARGIN ticks still busy, then open */
	CHECK(3, sim_run(0, STILL_MARGIN, true) && still_st.longest_ms == 20 * MAIN_TICK_MS);
	CHECK(4, sim_run(0, 5, false) && still_st.free_at == 0);

	/* a new frame during the margin: a second flight, the margin starts again when it is free */
	CHECK(5, sim_run(0x2, 4, true) && sim_run(0, 1, true) && sim_run(0x2, 2, true));
	CHECK(6, still_st.flights == 3);
	CHECK(7, sim_run(0, STILL_MARGIN, true) && sim_run(0, 1, false));
	CHECK(8, still_st.longest_ms == 20 * MAIN_TICK_MS);

	sim_exit_code = sim_fail;
}
