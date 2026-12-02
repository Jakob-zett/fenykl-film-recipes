/*
 * Trap focus's trigger (sdk/projects/main/main_trap.c) on level series at 50 ms per sample, in the
 * focus meter's log2 x 256 scale. Checks: noise and an already sharp scene never trigger; a rise
 * to a peak triggers on the first sample clearly below it (not before, not on a dip within the
 * noise); a rise that stops at its top triggers after MAIN_TRAP_SETTLE samples; a slow climb in
 * small steps does not count as a top; the floor; the sensitivities; the cool-down; a gap starts
 * over; no trigger before a baseline. Logging is compiled out.
 * plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#include "../../../sdk/projects/main/main_trap.c"

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

#define LV(x) ((int32_t)((x) * 256))
#define MID (&main_trap_cfgs[1])
#define HIGH (&main_trap_cfgs[2])

uint32_t sim_exit_code = 99;
static uint32_t sim_fail;
static struct main_trap sim_t;
static uint32_t sim_now;

/* n samples of level (in 1/100 log2); the index of the first trigger, or -1 */
static int sim_feed(const int16_t *lv, unsigned int n, const struct main_trap_cfg *cfg)
{
	int first = -1;

	for (unsigned int i = 0; i < n; i++) {
		sim_now += 50;
		if (main_trap_step(&sim_t, (int32_t)lv[i] * 256 / 100, sim_now, cfg) && first < 0)
			first = (int)i;
	}
	return first;
}

static void sim_fresh(void)
{
	sim_t = (struct main_trap){ 0 };
	sim_now += 5000;
}

/* n samples of a constant level with a +-noise zigzag */
static int sim_flat(int16_t lv, int16_t noise, unsigned int n, const struct main_trap_cfg *cfg)
{
	int16_t buf[64];
	int first = -1;

	while (n) {
		unsigned int k = n < 64 ? n : 64;

		for (unsigned int i = 0; i < k; i++)
			buf[i] = (int16_t)(lv + ((i & 1) ? noise : -noise));
		int r = sim_feed(buf, k, cfg);

		if (r >= 0 && first < 0)
			first = r;
		n -= k;
	}
	return first;
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base;
	(void)image_size;

	/* noise around a framing level, and a scene that is already sharp: nothing */
	sim_fresh();
	CHECK(1, sim_flat(1500, 10, 200, HIGH) < 0);
	sim_fresh();
	CHECK(2, sim_flat(1900, 15, 200, HIGH) < 0);

	/* a subject comes into focus and passes: the first sample 0.2 below the peak */
	static const int16_t pass[] = { 1400, 1405, 1398, 1402, 1400, 1401, 1403, 1399,
					1450, 1550, 1650, 1750, 1820, 1850, 1840, 1790, 1700, 1600 };
	sim_fresh();
	CHECK(3, sim_feed(pass, sizeof(pass) / sizeof(pass[0]), MID) == 15);
	CHECK(4, sim_t.triggers == 1 && !sim_t.settled && sim_t.peak == LV(18.5));

	/* a dip within the noise at the top, then higher: no trigger at the dip */
	static const int16_t dip[] = { 1400, 1400, 1400, 1400, 1400, 1400, 1400, 1400,
				       1600, 1750, 1800, 1790, 1830, 1860, 1800 };
	sim_fresh();
	CHECK(5, sim_feed(dip, sizeof(dip) / sizeof(dip[0]), MID) == 14);

	/* a subject that stops in focus: MAIN_TRAP_SETTLE samples at the top */
	static const int16_t rest[] = { 1400, 1400, 1400, 1400, 1400, 1400, 1400, 1400,
					1600, 1800, 1850, 1845, 1850, 1848, 1846, 1849 };
	sim_fresh();
	CHECK(6, sim_feed(rest, sizeof(rest) / sizeof(rest[0]), MID) == 10 + MAIN_TRAP_SETTLE);
	CHECK(7, sim_t.settled);

	/* a slow turn of the ring: +0.05 per sample from 14 to 17.5, then down */
	{
		int16_t slow[96];
		unsigned int n = 0;

		for (unsigned int i = 0; i < 8; i++)
			slow[n++] = 1400;
		for (int16_t v = 1405; v <= 1750; v += 5)
			slow[n++] = v;
		slow[n++] = 1740;
		slow[n++] = 1720;
		sim_fresh();
		CHECK(8, sim_feed(slow, n, MID) == (int)n - 1);
	}

	/* the floor: a big rise that stays low */
	static const int16_t low[] = { 1000, 1000, 1000, 1000, 1000, 1000, 1000, 1000,
				       1150, 1300, 1320, 1250, 1100 };
	sim_fresh();
	CHECK(9, sim_feed(low, sizeof(low) / sizeof(low[0]), MID) < 0);

	/* sensitivity: a rise of 1.0 is enough for High, not for Mid */
	static const int16_t small[] = { 1500, 1500, 1500, 1500, 1500, 1500, 1500, 1500,
					 1550, 1600, 1600, 1560, 1500 };
	sim_fresh();
	CHECK(10, sim_feed(small, sizeof(small) / sizeof(small[0]), MID) < 0);
	sim_fresh();
	CHECK(11, sim_feed(small, sizeof(small) / sizeof(small[0]), HIGH) == 11);

	/* cool-down: the same pass again at once does nothing, after 2 s it triggers */
	sim_fresh();
	CHECK(12, sim_feed(pass, sizeof(pass) / sizeof(pass[0]), MID) == 15);
	CHECK(13, sim_feed(pass, sizeof(pass) / sizeof(pass[0]), MID) < 0);
	CHECK(14, sim_flat(1400, 5, 40, MID) < 0);	/* 2 s at the baseline */
	CHECK(15, sim_feed(pass, sizeof(pass) / sizeof(pass[0]), MID) >= 0);
	CHECK(16, sim_t.triggers == 2);

	/* a gap of more than MAIN_TRAP_STALE_MS starts over: no baseline, no trigger */
	sim_fresh();
	CHECK(17, sim_flat(1400, 0, 20, MID) < 0);
	sim_now += MAIN_TRAP_STALE_MS + 50;
	{
		static const int16_t jump[] = { 1850, 1700 };
		uint32_t starts = sim_t.starts;

		CHECK(18, sim_feed(jump, 2, MID) < 0 && sim_t.starts == starts + 1 && sim_t.n == 2);
	}

	/* no trigger before MAIN_TRAP_MIN_SAMPLES */
	static const int16_t early[] = { 1400, 1900, 1700 };
	sim_fresh();
	CHECK(19, sim_feed(early, 3, HIGH) < 0);

	/* the thresholds are ordered */
	CHECK(20, main_trap_cfgs[0].rise > main_trap_cfgs[1].rise &&
		  main_trap_cfgs[1].rise > main_trap_cfgs[2].rise && main_trap_cfgs[2].drop > 0);

	sim_exit_code = sim_fail;
}
