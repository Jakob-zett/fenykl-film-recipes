/*
 * Shutter release (sdk/docs/release.md), E-M10 II: one still through the UI_IN key ring, as the
 * shutter button takes it. A CPU0 task (REL_PRIO) runs the sequence:
 *   half press  ui_key_inject_level(0x100, 0)   kind 0, Trg1 = key_state0 bit 1
 *   wait        TAKE state RdyTrig2Wait (5), the snapshot holding the half press
 *   full press  ui_key_inject_level(0x101, 0)   kind 1, Trg2 = key_state1 bit 0
 *   wait        a take state (StlTake 14 .. PixShiftSrEnd 31) in TAKE's history: the full press
 *               is held as long as a quick press of the button, not just to StlRdy1
 *   release     full first, then half (ui_key_post holds a half release back while the full press
 *               is down, data.trg_half_rel_held)
 *   settle      every snapshot equal to its producer shadow, the ring empty
 * The stock Wi-Fi remote shutter posts app events instead (exec_shutter.cgi, firmware.toml
 * ui_key_inject_level); the key path is the one pre-capture already proved for the full press.
 *
 * Key rules, as pre-capture's (precap_em10ii.c precap_inject): a level is written only while the
 * key ring is empty (so the snapshot the firmware copies is current and the ring cannot be full),
 * the kind's snapshot agrees with its producer shadow on every other bit, and the key's bits fit:
 * a press with real and snapshot up, a release with real up and snapshot down, never while the
 * real button holds that stage. A real press during the sequence ends it: our presses are released
 * once the real button is up again (the real release itself already ends the take). Every path out
 * of a press goes through the releases; a release that stays impossible for REL_UP_MS, or keys that
 * do not settle, latch FENYKL_RELEASE_FAILED.
 */
#include <release.h>
#include <body.h>

#define REL_PRIO 60			/* as pre-capture: below UI_IN, HIGHLEVEL_MAIN and REC */
#define REL_STACK 0x800u
#define REL_POLL_MS 10
#define REL_IDLE_MS 1000		/* idle: woken by a request */

/* timing, ms */
#define REL_RING_MS 200u		/* a press not possible this long (ring busy, keys moving) */
#define REL_READY_MS 1000u		/* half press to RdyTrig2Wait */
#define REL_TAKE_MS 1500u		/* full press to a take state */
#define REL_UP_MS 2000u			/* a release not possible this long, real button up */
#define REL_SYNC_MS 300u		/* last release to snapshots == shadows */

/* keys: 0 bit = active */
#define REL_TRG1 0x02u			/* key_state0 / key_shadow0: half press */
#define REL_TRG2 0x01u			/* key_state1 / key_shadow1: full press */
#define REL_KEY_HALF 0x100u
#define REL_KEY_FULL 0x101u
#define REL_PRESS 0u
#define REL_RELEASE 1u

/* TAKE */
#define REL_ST_IDLE 0u
#define REL_ST_TRIG2WAIT 5u
#define REL_ST_TAKE_FIRST 14u		/* StlTake: the exposure has begun */
#define REL_ST_TAKE_LAST 31u		/* PixShiftSrEnd */
#define REL_HK_STATE 0x40u		/* take_hist kind: state entered */

enum rel_step {
	REL_C_IDLE, REL_C_HALF, REL_C_READY, REL_C_FULL, REL_C_TAKE, REL_C_UP_FULL, REL_C_UP_HALF,
	REL_C_SYNC, REL_STEPS
};

static const char *const rel_step_names[REL_STEPS] = {
	"idle", "half", "ready", "full", "take", "up full", "up half", "sync",
};

struct rel_keys {
	uint32_t s0, h0, s1, h1, wr, rd;
};

struct rel_state {
	/* any task -> task */
	volatile uint32_t req, clears;
	volatile enum fenykl_release_state shown;
	/* task */
	int task;
	enum rel_step st;
	uint32_t req_seen, clears_seen;
	bool failed, half_ours, full_ours, taken, aborted;
	const char *why;		/* the abort's reason, for the summary */
	uint32_t st_t, t0, ready_t, full_t, take_t, take_st, hrd;
	uint32_t ms, us, t_last;	/* own ms clock */
	struct rel_keys k;
	/* counts */
	uint32_t shots, aborts, refused, injections, waits, failures;
};

static struct rel_state rel;

FENYKL_LOG_MODULE(fenykl_release_log, "release", FENYKL_LOG_INFO);

/* --- reads --- */

static void rel_keys_read(struct rel_keys *k)
{
	*k = (struct rel_keys){
		.s0 = fenykl_rd8(FW_KEY_STATE0),
		.h0 = fenykl_rd8(FW_KEY_SHADOW0),
		.s1 = fenykl_rd16(FW_KEY_STATE1),
		.h1 = fenykl_rd16(FW_KEY_SHADOW1),
		.wr = fenykl_rd32(FW_KEY_RING_WR),
		.rd = fenykl_rd32(FW_KEY_RING_RD),
	};
}

static bool rel_ring_idle(void)
{
	return rel.k.wr == rel.k.rd;
}

static bool rel_real_half(void)
{
	return !(rel.k.h0 & REL_TRG1);
}

static bool rel_real_full(void)
{
	return !(rel.k.h1 & REL_TRG2);
}

static bool rel_snap_half(void)
{
	return !(rel.k.s0 & REL_TRG1);
}

static bool rel_snap_full(void)
{
	return !(rel.k.s1 & REL_TRG2);
}

static bool rel_real_any(void)
{
	return rel_real_half() || rel_real_full();
}

static bool rel_settled(void)
{
	return rel_ring_idle() && rel.k.s0 == rel.k.h0 && rel.k.s1 == rel.k.h1;
}

/* Why no still may start now, NULL if it may. */
static const char *rel_gate(void)
{
	if (rel_real_any())
		return "shutter button down";
	if (!rel_settled())
		return "keys not settled";
	if (fenykl_rd8(FW_TRG_HALF))
		return "half press seen";
	if (fenykl_rd16(FW_TAKE_STATE) != REL_ST_IDLE)
		return "TAKE not idle";
	return NULL;
}

/* A take state entered since the full press (TAKE's history ring, as pre-capture reads it). */
static bool rel_hist_take(void)
{
	struct rel_state *st = &rel;
	uint32_t w = fenykl_rd16(FW_TAKE_HIST_WR) & 0xFFu, o = fenykl_rd16(FW_TAKE_HIST_OLD) & 0xFFu;
	uint32_t n = (w - st->hrd) & 0xFFu, valid = (w - o) & 0xFFu;
	bool seen = false;

	if (n > valid) {
		st->hrd = o;
		n = valid;
	}
	for (; n; n--, st->hrd = (st->hrd + 1u) & 0xFFu) {
		uint32_t kind = fenykl_rd8(FW_TAKE_HIST + 2u * st->hrd);
		uint32_t id = fenykl_rd8(FW_TAKE_HIST + 2u * st->hrd + 1u);

		if (kind == REL_HK_STATE && id >= REL_ST_TAKE_FIRST && id <= REL_ST_TAKE_LAST &&
		    !seen) {
			seen = true;
			st->take_st = id;
		}
	}
	return seen;
}

/* --- the only key writes --- */

/* One level of the half (kind 0) or full (kind 1) press; 0 queued, < 0 not now (nothing
   written), > 0 the firmware refused. */
static int rel_inject(uint32_t code, uint32_t level)
{
	struct rel_state *st = &rel;
	uint32_t s, h, bit, fit;

	if (code == REL_KEY_HALF) {
		s = st->k.s0;
		h = st->k.h0;
		bit = REL_TRG1;
	} else {
		s = st->k.s1;
		h = st->k.h1;
		bit = REL_TRG2;
	}
	fit = level == REL_PRESS ? h & s : h & ~s;
	if (!rel_ring_idle() || ((h ^ s) & ~bit) || !(fit & bit))
		return -1;
	st->injections++;
	return fw_ui_key_inject_level(code, level) ? 1 : 0;
}

/* --- steps --- */

static void rel_enter(enum rel_step s, uint32_t t)
{
	struct rel_state *st = &rel;

	fenykl_log_dbg(&fenykl_release_log, "%s -> %s at %u ms", rel_step_names[st->st],
		       rel_step_names[s], t - st->t0);
	st->st = s;
	st->st_t = t;
}

static void rel_fail(const char *why, uint32_t v)
{
	struct rel_state *st = &rel;

	st->failures++;
	if (!st->failed)
		fenykl_log_err(&fenykl_release_log, "failed: %s (%x); no more stills until cleared",
			       why, v);
	st->failed = true;
	st->shown = FENYKL_RELEASE_FAILED;
}

/* Ends the sequence early: our presses go through the release steps. */
static void rel_abort(const char *why, uint32_t t)
{
	struct rel_state *st = &rel;

	if (!st->aborted) {
		st->aborted = true;
		st->why = why;
	}
	fenykl_log_dbg(&fenykl_release_log, "abort in %s: %s", rel_step_names[st->st], why);
	rel_enter(REL_C_UP_FULL, t);
}

static void rel_idle(uint32_t t)
{
	struct rel_state *st = &rel;
	const char *why;

	if (st->req == st->req_seen)
		return;
	st->req_seen = st->req;
	if (st->failed)
		return;
	why = rel_gate();
	if (why) {
		st->refused++;
		fenykl_log_warn(&fenykl_release_log, "refused: %s (take %u)", why,
				fenykl_rd16(FW_TAKE_STATE));
		fenykl_log_dbg(&fenykl_release_log, "  keys %02x/%02x %04x/%04x", st->k.s0, st->k.h0,
			       st->k.s1, st->k.h1);
		st->shown = FENYKL_RELEASE_IDLE;
		return;
	}
	st->half_ours = st->full_ours = st->taken = st->aborted = false;
	st->why = NULL;
	st->t0 = t;
	st->ready_t = st->full_t = st->take_t = st->take_st = 0;
	rel_enter(REL_C_HALF, t);
}

/* A press: queued -> next, refused by the firmware or impossible for REL_RING_MS -> abort. */
static void rel_press(uint32_t code, enum rel_step next, uint32_t t)
{
	struct rel_state *st = &rel;
	int r;

	if (rel_real_any()) {
		rel_abort("shutter button pressed", t);
		return;
	}
	r = rel_inject(code, REL_PRESS);
	if (!r) {
		if (code == REL_KEY_HALF)
			st->half_ours = true;
		else
			st->full_ours = true;
		rel_enter(next, t);
		return;
	}
	if (r > 0)
		rel_abort("press not queued", t);
	else if (t - st->st_t > REL_RING_MS)
		rel_abort("keys busy", t);
	else
		st->waits++;
}

static void rel_ready(uint32_t t)
{
	struct rel_state *st = &rel;

	if (rel_real_any()) {
		rel_abort("shutter button pressed", t);
		return;
	}
	/* UI_IN (above this task) diffs a record as soon as it pops it: an empty ring means the
	   snapshot is current */
	if (rel_ring_idle() && !rel_snap_half()) {
		/* a real kind-0 line changed and replaced the whole snapshot */
		st->half_ours = false;
		rel_abort("half press lost", t);
		return;
	}
	if (rel_ring_idle() && fenykl_rd16(FW_TAKE_STATE) == REL_ST_TRIG2WAIT) {
		st->ready_t = t;
		rel_enter(REL_C_FULL, t);
		return;
	}
	if (t - st->st_t > REL_READY_MS)
		rel_abort("no RdyTrig2Wait", t);
}

static void rel_full(uint32_t t)
{
	struct rel_state *st = &rel;

	if (fenykl_rd16(FW_TAKE_STATE) != REL_ST_TRIG2WAIT) {
		rel_abort("RdyTrig2Wait left", t);
		return;
	}
	st->hrd = fenykl_rd16(FW_TAKE_HIST_WR) & 0xFFu;
	rel_press(REL_KEY_FULL, REL_C_TAKE, t);
	if (st->st == REL_C_TAKE)
		st->full_t = t;
}

static void rel_take(uint32_t t)
{
	struct rel_state *st = &rel;

	if (rel_hist_take()) {
		st->taken = true;
		st->take_t = t;
		rel_enter(REL_C_UP_FULL, t);
		return;
	}
	if (rel_real_any()) {
		rel_abort("shutter button pressed", t);
		return;
	}
	if (t - st->st_t > REL_TAKE_MS)
		rel_abort("no take", t);
}

/* Releases our press of one stage: done once the snapshot shows it up; waits while the real
   button holds a stage (its own release ends the take) or UI_IN is busy. */
static void rel_up(uint32_t code, enum rel_step next, uint32_t t)
{
	struct rel_state *st = &rel;
	bool *ours = code == REL_KEY_HALF ? &st->half_ours : &st->full_ours;
	bool down = code == REL_KEY_HALF ? rel_snap_half() : rel_snap_full();
	int r;

	if (*ours && rel_ring_idle() && !down)
		*ours = false;		/* already up: the real button took over */
	if (!*ours) {
		rel_enter(next, t);
		return;
	}
	if (rel_real_any()) {
		st->st_t = t;
		return;
	}
	r = rel_inject(code, REL_RELEASE);
	if (!r) {
		*ours = false;
		rel_enter(next, t);
		return;
	}
	st->waits++;
	if (t - st->st_t <= REL_UP_MS)
		return;
	fenykl_log_err(&fenykl_release_log, "%s release not possible: press the shutter fully once",
		       code == REL_KEY_HALF ? "half" : "full");
	*ours = false;
	rel_fail(code == REL_KEY_HALF ? "half release" : "full release", (uint32_t)r);
	rel_enter(next, t);
}

static void rel_sync(uint32_t t)
{
	struct rel_state *st = &rel;

	if (!rel_settled()) {
		if (t - st->st_t <= REL_SYNC_MS || rel_real_any())
			return;
		rel_fail("snapshot does not follow the shadow",
			 st->k.h0 << 24 | st->k.s0 << 16 | st->k.s1);
	}
	if (st->taken && !st->aborted) {
		st->shots++;
		fenykl_log_info(&fenykl_release_log, "still #%u: RdyTrig2Wait %u ms, keys up %u ms",
				st->shots, st->ready_t - st->t0, t - st->t0);
		fenykl_log_info(&fenykl_release_log, "  state %u %u ms after the full press",
				st->take_st, st->take_t - st->full_t);
	} else {
		st->aborts++;
		fenykl_log_warn(&fenykl_release_log, "no still: %s after %u ms (%s)",
				st->why ? st->why : "?", t - st->t0,
				st->taken ? "a take started" : "no take");
	}
	rel_enter(REL_C_IDLE, t);
	if (!st->failed)
		st->shown = FENYKL_RELEASE_IDLE;
}

static void rel_poll(uint32_t t)
{
	struct rel_state *st = &rel;

	if (st->clears != st->clears_seen) {
		st->clears_seen = st->clears;
		st->failed = false;
		if (st->st == REL_C_IDLE)
			st->shown = st->req != st->req_seen ? FENYKL_RELEASE_BUSY : FENYKL_RELEASE_IDLE;
	}
	rel_keys_read(&st->k);
	switch (st->st) {
	case REL_C_IDLE:
		rel_idle(t);
		break;
	case REL_C_HALF:
		rel_press(REL_KEY_HALF, REL_C_READY, t);
		break;
	case REL_C_READY:
		rel_ready(t);
		break;
	case REL_C_FULL:
		rel_full(t);
		break;
	case REL_C_TAKE:
		rel_take(t);
		break;
	case REL_C_UP_FULL:
		rel_up(REL_KEY_FULL, REL_C_UP_HALF, t);
		break;
	case REL_C_UP_HALF:
		rel_up(REL_KEY_HALF, REL_C_SYNC, t);
		break;
	case REL_C_SYNC:
		rel_sync(t);
		break;
	default:
		rel_abort("bad step", t);
		break;
	}
}

/* --- task (left out by the simulator test, tests/sim/release_em10ii, which polls itself) --- */

#ifndef FENYKL_RELEASE_NO_TASK
static uint32_t rel_clock(void)
{
	struct rel_state *st = &rel;
	uint32_t now = FENYKL_TIMER_NOW();

	st->us += FENYKL_TIMER_ELAPSED(st->t_last, now);
	st->t_last = now;
	st->ms += st->us / 1000u;
	st->us %= 1000u;
	return st->ms;
}

FENYKL_TASK(rel_main);
void rel_main(void)
{
	rel.t_last = FENYKL_TIMER_NOW();
	for (;;) {
		rel_poll(rel_clock());
		fenykl_task_wait(rel.st == REL_C_IDLE && rel.req == rel.req_seen ? REL_IDLE_MS
										  : REL_POLL_MS);
	}
}

int fenykl_release_start(void)
{
	struct rel_state *st = &rel;
	int id;

	if (st->task > 0)
		return 0;
	id = fenykl_task_create("FYKREL", rel_main_task, REL_PRIO, REL_STACK);
	if (id < 0) {
		fenykl_log_err(&fenykl_release_log, "task: %d", id);
		return id;
	}
	st->task = id;
	fenykl_log_info(&fenykl_release_log, "task %d pri %u", id, REL_PRIO);
	return 0;
}
#endif

int fenykl_release_shoot(void)
{
	struct rel_state *st = &rel;

	if (st->task <= 0)
		return FENYKL_RELEASE_ENOTASK;
	if (st->shown == FENYKL_RELEASE_FAILED)
		return FENYKL_RELEASE_EFAILED;
	if (st->shown == FENYKL_RELEASE_BUSY || st->req != st->req_seen)
		return FENYKL_RELEASE_EBUSY;
	st->shown = FENYKL_RELEASE_BUSY;
	st->req++;
	fenykl_task_wake(st->task);
	return 0;
}

enum fenykl_release_state fenykl_release_state(void)
{
	return rel.shown;
}

void fenykl_release_clear(void)
{
	rel.clears++;
	if (rel.task > 0)
		fenykl_task_wake(rel.task);
}

void fenykl_release_status(void)
{
	const struct rel_state *st = &rel;

	fenykl_log_info(&fenykl_release_log, "step %s failed %u", rel_step_names[st->st],
			st->failed);
	fenykl_log_info(&fenykl_release_log, "  stills %u no still %u refused %u", st->shots,
			st->aborts, st->refused);
	fenykl_log_info(&fenykl_release_log, "  injections %u waits %u failures %u", st->injections,
			st->waits, st->failures);
}
