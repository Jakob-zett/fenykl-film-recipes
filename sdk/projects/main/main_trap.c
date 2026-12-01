/*
 * main: trap focus's trigger (main_trap.h). Firmware-free.
 *
 * The contrast of the metered area is low while the subject is out of focus, rises as it comes into
 * the plane of focus (the subject moves, the photographer rocks, the focus ring turns) and falls
 * again once it is past. A trigger needs a real rise over the recent baseline (so a scene that is
 * already sharp, or noise, does nothing), a peak above a floor (so a flat scene does nothing), and
 * the first sample clearly below that peak: focus was best one sample ago. A rise that stops at its
 * top (the subject came to rest in focus) triggers after a few samples there. The camera runs decide
 * whether a later trigger (the drop) or an earlier one (a predicted peak) suits the shutter lag;
 * every trigger logs its last levels (feat_trap.c).
 *
 * Levels: log2 of HPF3 in 1/256 units, as the focus meter (main_fmeter.h): framing ~13..16, a
 * blank wall 15.1, a sharp contrasty subject ~19 (camera runs 2026-10-16).
 */
#include "main_trap.h"

#define L(x) ((int32_t)((x) * 256))

const struct main_trap_cfg main_trap_cfgs[3] = {
	{ .rise = L(2.5), .drop = L(0.25), .floor = L(14) },	/* Low */
	{ .rise = L(1.5), .drop = L(0.2), .floor = L(14) },	/* Mid */
	{ .rise = L(0.8), .drop = L(0.15), .floor = L(13) },	/* High */
};

void main_trap_reset(struct main_trap *t)
{
	uint32_t triggers = t->triggers, starts = t->starts, cool = t->cool_until;

	*t = (struct main_trap){ 0 };
	t->triggers = triggers;
	t->starts = starts + 1;
	t->cool_until = cool;
}

int32_t main_trap_base(const struct main_trap *t)
{
	unsigned int k = t->n < MAIN_TRAP_RING ? t->n : MAIN_TRAP_RING;
	int32_t m;

	if (!k)
		return 0;
	m = t->ring[0];
	for (unsigned int i = 1; i < k; i++)
		if (t->ring[i] < m)
			m = t->ring[i];
	return m;
}

static void main_trap_push(struct main_trap *t, int32_t level)
{
	t->ring[t->n % MAIN_TRAP_RING] = level;
	for (unsigned int i = 0; i + 1 < MAIN_TRAP_TRACE; i++)
		t->trace[i] = t->trace[i + 1];
	t->trace[MAIN_TRAP_TRACE - 1] = level;
	t->n++;
}

bool main_trap_step(struct main_trap *t, int32_t level, uint32_t now,
		    const struct main_trap_cfg *cfg)
{
	int32_t base;

	if (t->n && now - t->last_t >= MAIN_TRAP_STALE_MS)
		main_trap_reset(t);
	t->last_t = now;
	if (t->cool_until && (int32_t)(now - t->cool_until) < 0) {
		/* cooling down: the samples still build the baseline, no rise counts */
		main_trap_push(t, level);
		t->rising = false;
		return false;
	}
	t->cool_until = 0;
	base = main_trap_base(t);
	if (t->n < MAIN_TRAP_MIN_SAMPLES) {
		main_trap_push(t, level);
		return false;
	}
	if (!t->rising) {
		if (level - base >= cfg->rise && level >= cfg->floor) {
			t->rising = true;
			t->base = base;
			t->peak = level;
			t->top = 0;
		}
		main_trap_push(t, level);
		return false;
	}
	main_trap_push(t, level);
	if (level > t->peak) {
		t->top = 0;	/* a new peak, however small: a slow turn of the ring still climbs */
		t->peak = level;
	} else if (t->peak - level < cfg->drop) {
		t->top++;	/* a dip within the noise: still at the top */
	} else {
		t->top = 0;	/* past the top: focus was best a sample ago */
	}
	t->settled = t->top >= MAIN_TRAP_SETTLE;
	if (t->top && !t->settled)
		return false;
	if (!t->top && level >= t->peak)
		return false;	/* still climbing */
	t->rising = false;
	t->triggers++;
	t->cool_until = now + MAIN_TRAP_COOL_MS;
	if (!t->cool_until)
		t->cool_until = 1;
	return true;
}
