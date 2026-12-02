/*
 * The E-M10 II shutter release (sdk/lib/release_em10ii.c) through its poll, against fw.S's
 * ui_key_inject_level mock and a small model of UI_IN and TAKE on the firmware words the library
 * reads (key snapshots and producer shadows, the key ring pointers, trg_half, take_state and TAKE's
 * history). UI_IN applies a queued level ui_lag polls later (the ring is busy until then); TAKE goes
 * Idle -> RdyStart -> RdyTrig2Wait after ready_polls polls with the half press, takes on a full
 * press (StlRdy1, StlRdy2, StlTake, then StlEnd1, StlEnd2 three polls later) and goes back to
 * RdyTrig2Wait or Idle. Checks:
 *  1  no task: refused; 2..4 a still: half press, full press after RdyTrig2Wait, full release once
 *     StlTake is in the history, half release, keys settled, one still, idle, busy meanwhile;
 *  5  refused without a key write: the real half press, the real full press, a busy ring, TAKE not
 *     idle, a half press seen (trg_half);
 *  6  no RdyTrig2Wait: the half press goes after REL_READY_MS, no full press, no failure;
 *  7  no take (the full press does nothing): both released after REL_TAKE_MS;
 *  8  the firmware refuses the full press: only the half press is released;
 *  9  the real half press during the wait: abort, our half press released once the real one is up;
 * 10  a real kind-0 line replaces the snapshot (half press lost): no half release written;
 * 11  UI_IN stops draining after the full press: no key write into the busy ring, FAILED latched,
 *     shoot refused; clear brings it back once UI_IN runs, and a new still works;
 * 12  a press is never written while the ring is busy (every case).
 * Logging is compiled out. plugin_main sets sim_exit_code to 0 or the number of the first failure.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
/* The library is linked into every simulator program too: this copy has no task and its own
   names. */
#define FENYKL_RELEASE_NO_TASK
#define fenykl_release_shoot sim_release_shoot
#define fenykl_release_state sim_release_state
#define fenykl_release_clear sim_release_clear
#define fenykl_release_status sim_release_status
#define fenykl_release_log sim_release_log
#include "../../../sdk/lib/release_em10ii.c"

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

#define SIM_RING 0xA1C17C28u
#define SIM_POLL_MS 10u

uint32_t sim_exit_code = 99;
uint32_t sim_inj[64];			/* fw.S: {code, level} per call */
uint32_t sim_inj_n, sim_inj_ret, sim_wakes;
static uint32_t sim_fail;

static struct {
	uint32_t t;
	uint32_t seen;			/* injections looked at */
	uint32_t queue[8], queued;	/* accepted, not yet applied by UI_IN */
	uint32_t lag, wait;		/* UI_IN applies a record lag polls after it was queued */
	bool stuck;			/* UI_IN does not drain */
	uint32_t ready_polls, rdy;	/* TAKE: polls from RdyStart to RdyTrig2Wait; 0 never */
	bool no_take;
	uint32_t take_polls;
	bool busy_write;		/* a key written while the ring was busy */
} sim;

static void sim_hist(uint32_t id)
{
	uint32_t w = fenykl_rd16(FW_TAKE_HIST_WR) & 0xFFu;

	fenykl_wr8(FW_TAKE_HIST + 2u * w, REL_HK_STATE);
	fenykl_wr8(FW_TAKE_HIST + 2u * w + 1u, id);
	fenykl_wr16(FW_TAKE_HIST_WR, (w + 1u) & 0xFFu);
}

static void sim_state(uint32_t s)
{
	fenykl_wr16(FW_TAKE_STATE, s);
	sim_hist(s);
}

static void sim_reset(void)
{
	rel = (struct rel_state){ .task = 1 };
	sim = (__typeof__(sim)){ .lag = 2, .ready_polls = 3 };
	sim_inj_n = sim_inj_ret = sim_wakes = 0;
	fenykl_wr8(FW_KEY_STATE0, 0xFF);
	fenykl_wr8(FW_KEY_SHADOW0, 0xFF);
	fenykl_wr16(FW_KEY_STATE1, 0xFF7F);	/* bit 7, 0x2402, is active high */
	fenykl_wr16(FW_KEY_SHADOW1, 0xFF7F);
	fenykl_wr32(FW_KEY_RING_WR, SIM_RING);
	fenykl_wr32(FW_KEY_RING_RD, SIM_RING);
	fenykl_wr8(FW_TRG_HALF, 0);
	fenykl_wr16(FW_TAKE_STATE, REL_ST_IDLE);
	fenykl_wr16(FW_TAKE_HIST_WR, 0);
	fenykl_wr16(FW_TAKE_HIST_OLD, 0);
}

/* UI_IN: one queued level into its kind's snapshot (ui_key_post's trg_half included). */
static void sim_ui_in(void)
{
	uint32_t r = sim.queue[0];

	for (uint32_t i = 1; i < sim.queued; i++)
		sim.queue[i - 1] = sim.queue[i];
	sim.queued--;
	if ((r >> 16) == REL_KEY_HALF) {
		uint32_t s0 = fenykl_rd8(FW_KEY_STATE0);

		s0 = r & 1u ? s0 | REL_TRG1 : s0 & ~REL_TRG1;
		fenykl_wr8(FW_KEY_STATE0, s0);
		fenykl_wr8(FW_TRG_HALF, !(r & 1u));
	} else {
		uint32_t s1 = fenykl_rd16(FW_KEY_STATE1);

		s1 = r & 1u ? s1 | REL_TRG2 : s1 & ~REL_TRG2;
		fenykl_wr16(FW_KEY_STATE1, s1);
	}
	if (!sim.queued)
		fenykl_wr32(FW_KEY_RING_RD, fenykl_rd32(FW_KEY_RING_WR));
}

static void sim_take(void)
{
	uint32_t s = fenykl_rd16(FW_TAKE_STATE);
	bool half = fenykl_rd8(FW_TRG_HALF), full = !(fenykl_rd16(FW_KEY_STATE1) & REL_TRG2);

	if (s == REL_ST_IDLE && half) {
		sim_state(1);
		sim.rdy = 0;
	} else if (s == 1 && sim.ready_polls && ++sim.rdy >= sim.ready_polls) {
		sim_state(REL_ST_TRIG2WAIT);
	} else if (s == REL_ST_TRIG2WAIT && full && !sim.no_take) {
		sim_state(12);
		sim_state(13);
		sim_state(14);
		sim.take_polls = 0;
	} else if (s == 14 && ++sim.take_polls >= 3) {
		sim_state(18);
		sim_state(19);
		sim_state(half ? REL_ST_TRIG2WAIT : REL_ST_IDLE);
	} else if ((s == 1 || s == REL_ST_TRIG2WAIT) && !half) {
		sim_state(REL_ST_IDLE);
	}
}

/* After a poll: the new key writes, UI_IN, TAKE. */
static void sim_after(void)
{
	for (; sim.seen < sim_inj_n; sim.seen++) {
		uint32_t wr = fenykl_rd32(FW_KEY_RING_WR);

		if (wr != fenykl_rd32(FW_KEY_RING_RD))
			sim.busy_write = true;
		if (sim_inj_ret)
			continue;
		sim.queue[sim.queued++] = sim_inj[2 * sim.seen] << 16 | sim_inj[2 * sim.seen + 1];
		fenykl_wr32(FW_KEY_RING_WR, wr + 6u);
		sim.wait = 0;
	}
	if (sim.queued && !sim.stuck && ++sim.wait >= sim.lag)
		sim_ui_in();
	sim_take();
}

static void sim_run(uint32_t polls)
{
	for (uint32_t i = 0; i < polls; i++) {
		rel_poll(sim.t);
		sim_after();
		sim.t += SIM_POLL_MS;
	}
}

static bool sim_inj_is(uint32_t i, uint32_t code, uint32_t level)
{
	return i < sim_inj_n && sim_inj[2 * i] == code && sim_inj[2 * i + 1] == level;
}

static bool sim_settled(void)
{
	return fenykl_rd8(FW_KEY_STATE0) == fenykl_rd8(FW_KEY_SHADOW0) &&
	       fenykl_rd16(FW_KEY_STATE1) == fenykl_rd16(FW_KEY_SHADOW1) &&
	       fenykl_rd32(FW_KEY_RING_WR) == fenykl_rd32(FW_KEY_RING_RD);
}

static bool sim_idle(void)
{
	return rel.st == REL_C_IDLE && fenykl_release_state() == FENYKL_RELEASE_IDLE;
}

/* A request refused by the task's gate: no key written, refused counted, idle again. */
static bool sim_refused(void)
{
	uint32_t refused = rel.refused;

	if (fenykl_release_shoot())
		return false;
	sim_run(5);
	return sim_inj_n == 0 && rel.refused == refused + 1 && sim_idle();
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	(void)load_base;
	(void)image_size;

	/* 1: no task */
	sim_reset();
	rel.task = 0;
	CHECK(1, fenykl_release_shoot() == FENYKL_RELEASE_ENOTASK && rel.req == 0);

	/* 2..4: a still */
	sim_reset();
	CHECK(2, fenykl_release_shoot() == 0 && sim_wakes == 1 &&
		 fenykl_release_state() == FENYKL_RELEASE_BUSY &&
		 fenykl_release_shoot() == FENYKL_RELEASE_EBUSY);
	sim_run(4);
	CHECK(3, sim_inj_n == 1 && sim_inj_is(0, REL_KEY_HALF, REL_PRESS) &&
		 rel.st == REL_C_READY && fenykl_release_state() == FENYKL_RELEASE_BUSY);
	sim_run(30);
	CHECK(4, sim_inj_n == 4 && sim_inj_is(1, REL_KEY_FULL, REL_PRESS) &&
		 sim_inj_is(2, REL_KEY_FULL, REL_RELEASE) && sim_inj_is(3, REL_KEY_HALF, REL_RELEASE) &&
		 rel.shots == 1 && rel.aborts == 0 && rel.take_st == 14 && sim_settled() &&
		 sim_idle() && !rel.failed && fenykl_rd8(FW_TRG_HALF) == 0 &&
		 fenykl_rd16(FW_TAKE_STATE) == REL_ST_IDLE);
	CHECK(12, !sim.busy_write);

	/* 5: refusals */
	sim_reset();
	fenykl_wr8(FW_KEY_SHADOW0, 0xFF & ~REL_TRG1);
	fenykl_wr8(FW_KEY_STATE0, 0xFF & ~REL_TRG1);
	CHECK(5, sim_refused());
	sim_reset();
	fenykl_wr16(FW_KEY_SHADOW1, 0xFF7F & ~REL_TRG2);
	CHECK(5, sim_refused());
	sim_reset();
	fenykl_wr32(FW_KEY_RING_WR, SIM_RING + 6u);
	sim.stuck = true;
	CHECK(5, sim_refused());
	sim_reset();
	fenykl_wr16(FW_TAKE_STATE, 19);
	CHECK(5, sim_refused());
	sim_reset();
	fenykl_wr8(FW_TRG_HALF, 1);
	CHECK(5, sim_refused());

	/* 6: no RdyTrig2Wait */
	sim_reset();
	sim.ready_polls = 0;
	fenykl_release_shoot();
	sim_run(REL_READY_MS / SIM_POLL_MS + 10);
	CHECK(6, sim_inj_n == 2 && sim_inj_is(0, REL_KEY_HALF, REL_PRESS) &&
		 sim_inj_is(1, REL_KEY_HALF, REL_RELEASE) && rel.aborts == 1 && rel.shots == 0 &&
		 !rel.failed && sim_settled() && sim_idle());

	/* 7: no take */
	sim_reset();
	sim.no_take = true;
	fenykl_release_shoot();
	sim_run(REL_TAKE_MS / SIM_POLL_MS + 20);
	CHECK(7, sim_inj_n == 4 && sim_inj_is(2, REL_KEY_FULL, REL_RELEASE) &&
		 sim_inj_is(3, REL_KEY_HALF, REL_RELEASE) && rel.aborts == 1 && rel.shots == 0 &&
		 !rel.taken && !rel.failed && sim_settled() && sim_idle());

	/* 8: the firmware refuses the full press */
	sim_reset();
	fenykl_release_shoot();
	while (rel.st != REL_C_FULL && sim.t < 1000u)
		sim_run(1);
	CHECK(8, rel.st == REL_C_FULL && sim_inj_n == 1);
	sim_inj_ret = 1;
	sim_run(1);
	sim_inj_ret = 0;
	sim_run(10);
	CHECK(8, sim_inj_n == 3 && sim_inj_is(1, REL_KEY_FULL, REL_PRESS) &&
		 sim_inj_is(2, REL_KEY_HALF, REL_RELEASE) && rel.aborts == 1 && !rel.failed &&
		 sim_settled() && sim_idle());

	/* 9: the real half press during the wait */
	sim_reset();
	sim.ready_polls = 0;
	fenykl_release_shoot();
	sim_run(5);
	fenykl_wr8(FW_KEY_SHADOW0, 0xFF & ~REL_TRG1);	/* real down: the snapshot already is */
	sim_run(50);
	CHECK(9, sim_inj_n == 1 && rel.st == REL_C_UP_FULL + 1 && fenykl_rd8(FW_TRG_HALF) == 1);
	fenykl_wr8(FW_KEY_SHADOW0, 0xFF);		/* real up, no push: ours still held */
	sim_run(10);
	CHECK(9, sim_inj_n == 2 && sim_inj_is(1, REL_KEY_HALF, REL_RELEASE) && rel.aborts == 1 &&
		 !rel.failed && sim_settled() && sim_idle());

	/* 10: a real kind-0 line replaces the snapshot */
	sim_reset();
	sim.ready_polls = 0;
	fenykl_release_shoot();
	sim_run(5);
	fenykl_wr8(FW_KEY_SHADOW0, 0xFF & ~0x10u);	/* the USB cable: the real byte pushed */
	fenykl_wr8(FW_KEY_STATE0, 0xFF & ~0x10u);
	fenykl_wr8(FW_TRG_HALF, 0);
	sim_run(10);
	CHECK(10, sim_inj_n == 1 && rel.aborts == 1 && !rel.failed && sim_settled() &&
		  sim_idle());

	/* 11: UI_IN stops after the full press */
	sim_reset();
	fenykl_release_shoot();
	while (rel.st != REL_C_TAKE && sim.t < 1000u)
		sim_run(1);
	sim.stuck = true;
	sim_run((REL_TAKE_MS + 2 * REL_UP_MS + REL_SYNC_MS) / SIM_POLL_MS + 20);
	CHECK(11, sim_inj_n == 2 && rel.failed && rel.failures == 3 && sim_idle() == false &&
		  fenykl_release_state() == FENYKL_RELEASE_FAILED && rel.st == REL_C_IDLE &&
		  fenykl_release_shoot() == FENYKL_RELEASE_EFAILED);
	sim.stuck = false;
	sim_run(5);			/* UI_IN catches up: the full press arrives, a take starts */
	fenykl_wr16(FW_KEY_STATE1, 0xFF7F);	/* the user's full press and release resync it */
	fenykl_wr16(FW_KEY_SHADOW1, 0xFF7F);
	fenykl_wr8(FW_KEY_STATE0, 0xFF);
	fenykl_wr8(FW_TRG_HALF, 0);
	sim_run(10);
	fenykl_wr16(FW_TAKE_STATE, REL_ST_IDLE);
	fenykl_release_clear();
	sim_run(2);
	CHECK(11, sim_idle() && !rel.failed && fenykl_release_shoot() == 0);
	sim_run(40);
	CHECK(11, sim_inj_n == 6 && rel.shots == 1 && sim_settled() && sim_idle());
	CHECK(12, !sim.busy_write);

	sim_exit_code = sim_fail;
}
