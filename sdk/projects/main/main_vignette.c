/*
 * main: option "Vignette" (E-M10 II v1.4). Sets the strength of the firmware's vignette (shading)
 * masks by rewriting the falloff curves they are built from; "Stock" writes the stock curves back.
 * No code byte changes, nothing is saved to flash: power off, or delete FENYKL.BIN, and the camera
 * is stock again. Prototype: which pictures use which curve is not proven yet (camera test).
 *
 * Firmware facts (olympus-e120-lab e120_lab/MONO-VIGNETTE.md, vignette_probe.py):
 *   eight 64-point curves (u16, 1024 = no darkening, falling with the radius) at 0x605D6464 +
 *   128 * i; 0x605D6464 is flat (no vignette) and stays untouched. The mask generator 0x6046E42C is
 *   reached through 0x6046E599 (curve in a1: 0x605D66E4 / 0x605D6664 callbacks), the selector
 *   0x6046E5F4 (0x605D64E4 / 6564 / 65E4, the 96 x 96 bank) and the ART radial mask 0x6046E622
 *   (0x605D6764, or 0x605D67E4 for the IDs whose bit is set in 0x605D6864). The curves are referenced
 *   only as immediates; in the emulator every generator follows the curve data exactly (scaled
 *   curves -> scaled masks, k 0 -> flat). They lie in the same RAM section as the Muted tone curve
 *   0x605DF74E that main_look.c rewrites on the camera. Masks are cached per key in four slots
 *   that are freed when their last user releases them, so a new strength reaches the next mask the
 *   firmware builds, not one in use.
 *
 * A level is k in Q8: the darkening (1024 - v) of every stock value times k / 256 (Off = 0: no
 * vignette, 256 = stock). The seven curves (896 bytes) are written only from the checked stock (FNV-1a)
 * or from what this module wrote, under the interrupt mask, through the uncached alias.
 */
#include "main.h"
#include "main_vignette.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_vignette_log, "vignette", FENYKL_LOG_INFO);

#define VIG_ADDR 0x605D64E4u		/* first non-flat curve; seven follow without a gap */
#define VIG_CURVES 7u
#define VIG_POINTS 64u
#define VIG_N (VIG_CURVES * VIG_POINTS)
#define VIG_PERIOD (500u / MAIN_TICK_MS)

#ifndef VIG_FNV
#define VIG_FNV 0x67133D87u		/* exact E-M10 II 1.4 stock, 0x605D64E4..0x605D6864 */
#endif

struct vig_level {
	const char *name;
	int32_t k;			/* Q8; < 0 = stock curves */
};

static const struct vig_level vig_levels[] = {
	{ "Stock", -1 }, { "Off", 0 }, { "Soft", 128 }, { "Strong", 384 }, { "Heavy", 512 },
};

#define VIG_LEVELS (sizeof(vig_levels) / sizeof(vig_levels[0]))

static const char *const vig_names[] = { "Stock", "Off", "Soft", "Strong", "Heavy" };
_Static_assert(sizeof(vig_names) / sizeof(vig_names[0]) == VIG_LEVELS, "one name per level");

static void main_vignette_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_ENUM(main_vignette_sel, "main.look.vignette", "Vignette", &main_grp_look, 0, vig_names,
		.on_change = main_vignette_apply);

static struct {
	uint16_t stock[VIG_N];
	int now;			/* level the curves hold (0 = stock) */
	bool ready, refused;
	uint32_t ticks, writes, foreign;
} vig;

static volatile uint16_t *vig_table(void)
{
	return FENYKL_UNCACHED(VIG_ADDR);
}

static uint16_t vig_value(int level, unsigned int i)
{
	int32_t k = vig_levels[level].k;
	int32_t dark = 1024 - (int32_t)vig.stock[i];

	if (k < 0)
		return vig.stock[i];
	if (dark < 0)
		dark = 0;
	dark = (dark * k + 128) >> 8;
	return (uint16_t)(dark >= 1024 ? 0 : 1024 - dark);
}

static bool vig_holds(int level)
{
	volatile uint16_t *t = vig_table();

	for (unsigned int i = 0; i < VIG_N; i++)
		if (t[i] != vig_value(level, i))
			return false;
	return true;
}

static void vig_write(int level)
{
	volatile uint16_t *t = vig_table();
	uint32_t psw;

	psw = fenykl_irq_save();
	for (unsigned int i = 0; i < VIG_N; i++)
		t[i] = vig_value(level, i);
	fenykl_irq_restore(psw);
	fenykl_dcache_flush();
	vig.now = level;
	vig.writes++;
	fenykl_log_info(&main_vignette_log, "curves %s", vig_levels[level].name);
}

static void main_vignette_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_vignette_log, "Vignette %s (was %s)", vig_names[main_vignette_sel],
			vig_names[old]);
}

void main_vignette_start(void)
{
	volatile uint16_t *t = vig_table();
	uint32_t h = 0x811C9DC5u;

	for (unsigned int i = 0; i < VIG_N; i++) {
		vig.stock[i] = t[i];
		h = (h ^ (vig.stock[i] & 0xFFu)) * 0x01000193u;
		h = (h ^ (vig.stock[i] >> 8)) * 0x01000193u;
	}
	vig.ready = h == VIG_FNV;
	fenykl_log_info(&main_vignette_log, "curves %08x: fnv %08x, ready %d", VIG_ADDR, h, vig.ready);
}

void main_vignette_tick(void)
{
	int want = main_vignette_sel;

	vig.ticks++;
	if (vig.ticks % VIG_PERIOD || !vig.ready || vig.refused)
		return;
	if (want < 0 || (unsigned int)want >= VIG_LEVELS)
		want = 0;
	if (!vig_holds(vig.now)) {		/* someone else changed them: hands off for good */
		fenykl_log_err(&main_vignette_log, "curves changed by the firmware: left alone");
		vig.refused = true;
		vig.foreign++;
		return;
	}
	if (want != vig.now)
		vig_write(want);
}

void main_vignette_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_vignette_log, level);
}

void main_vignette_status(void)
{
	fenykl_log_info(&main_vignette_log, "vignette %s: curves %s, ready %d refused %d",
			vig_names[main_vignette_sel], vig_levels[vig.now].name, vig.ready, vig.refused);
	fenykl_log_info(&main_vignette_log, "  writes %u", vig.writes);
}
