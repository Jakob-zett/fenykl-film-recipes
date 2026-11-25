/*
 * main: option "Grain size" (E-M10 II v1.4): coarser grain for the ART filter Grainy Film (stock
 * black and white, or the colour grain of the option "Grain"). Off is stock. No firmware code byte
 * is changed, nothing is saved to flash.
 *
 * The grain is a stored 1536 x 1536 texture (flash 0x43160800) that the texture builder 0x6049CE75
 * prepares 1:1 into a buffer the size of the image format (kind-3 request, stage 0xF002, source
 * format 0x0304, destination 0x03A2); the mixer then adds that buffer pixel for pixel, so stock
 * grain is one pixel fine. When the request's source rectangle is smaller than its destination, the
 * firmware's own configuration code switches on a resizer and scales the texture up (emulator:
 * step 4096 * (in - 1) / (out - 1) in 0x9E000CA0/CA4, olympus-e120-lab e120_lab/GRAIN-SIZE.md,
 * e120_lab/grain_size.py runs this module's stub there). So the option changes one data word: the
 * kind-3 entry 0x605D1108 of the request-kind table 0x605D10FC (stock 0x6046ED33) points at
 * main_grain_size_stub.S, which shrinks the source rectangle of exactly that request by the level's
 * factor and goes on to the stock entry. Destination, cache entry and mixer stay as they are.
 *
 * The prepared texture is cached per format (0x6049BAB7, 4 entries): a level takes effect when the
 * texture is prepared again. Switch the ART filter away and back after changing the level; the
 * stub's count in the log shows each preparation it changed.
 */
#include "main.h"
#include "main_grain_size.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_grain_size_log, "grainsize", FENYKL_LOG_INFO);

#define GSIZE_PERIOD (500u / MAIN_TICK_MS)	/* ticks between checks */

/* Source pixels per output pixel, x 4096: 4096 is 1:1 (the stub leaves the request alone). */
static const char *const gsize_names[] = { "Off", "x1.5", "x2", "x3" };
static const uint32_t gsize_q[] = { 4096u, 2731u, 2048u, 1365u };
_Static_assert(sizeof(gsize_names) / sizeof(gsize_names[0]) == sizeof(gsize_q) / sizeof(gsize_q[0]),
	       "one factor per name");
#define GSIZE_LEVELS (sizeof(gsize_q) / sizeof(gsize_q[0]))

static void main_grain_size_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_ENUM(main_grain_size_sel, "main.grain.size", "Grain size", &main_grp_look, 0, gsize_names,
		.on_change = main_grain_size_apply);

extern void main_grain_size_stub(void);

/* Read by the stub on any core: written before the entry points at the stub. */
uint32_t main_grain_size_q = 4096u;
uint32_t main_grain_size_base;
uint32_t main_grain_size_last;

struct gsize_counts {
	uint32_t n[4];
} __attribute__((aligned(64)));

static FENYKL_SHARED struct gsize_counts gsize_count;

#define GSIZE_WORD 0x605D1108u		/* request-kind table 0x605D10FC, kind 3 */
#define GSIZE_STOCK 0x6046ED33u

/* The table and the code the stub relies on. */
static const struct {
	uint32_t addr, value;
} gsize_checks[] = {
	{ 0x605D10FCu, 0x6046EAAAu },	/* kind 0 */
	{ 0x605D1134u, 0x6046EDC8u },	/* kind 14 */
};

static const struct {
	uint32_t addr;
	uint8_t n, bytes[19];
} gsize_code[] = {
	/* dispatcher: mov (4,a2),a1; mov 0x605D10FC,a0; movbu (16,a1),d0; asl2 d0; mov (d0,a0),a1;
	   mov d2,a0; calls (a1) */
	{ 0x6046E9C3u, 19, { 0xF8, 0x26, 0x04, 0xFC, 0xDC, 0xFC, 0x10, 0x5D, 0x60, 0xF8, 0x41, 0x10,
			     0x54, 0xF3, 0x90, 0xF1, 0xE8, 0xF0, 0xF1 } },
	/* the stock kind-3 entry: movm [d2,a2,a3],(sp); add -4,sp; mov (a0),d2; mov 28,a2; ... */
	{ 0x6046ED33u, 12, { 0xCF, 0xB0, 0xF8, 0xFE, 0xFC, 0x78, 0x9A, 0x1C, 0xF1, 0x6A, 0xF0, 0x06 } },
	/* the texture builder's stage: mov 0xF002,d0 */
	{ 0x6049D012u, 6, { 0xFC, 0xCC, 0x02, 0xF0, 0x00, 0x00 } },
};

struct gsize_state {
	uint32_t ticks, seen[3], q_set;
	uint32_t restores, refused;
	bool ready, ours, warned;
};

static struct gsize_state gsize_st;

/* Stores new into word if it still holds old, D-cache written back around it (as main_grain.c). */
static bool gsize_cas(uint32_t word, uint32_t old, uint32_t new)
{
	bool same;
	uint32_t psw;

	fenykl_dcache_flush();
	psw = fenykl_irq_save();
	same = fenykl_rd32(word) == old;
	if (same)
		fenykl_wr32(word, new);
	fenykl_irq_restore(psw);
	fenykl_dcache_flush();
	return same && fenykl_rd32(word) == new;
}

static const volatile uint32_t *gsize_counts(void)
{
	return FENYKL_UNCACHED(gsize_count.n);
}

/* The factor first, then the word; off: the word first. The stub reads the factor on any core,
   a stale factor only gives one texture the previous level. */
static void gsize_assert(unsigned int sel)
{
	uint32_t stub = (uint32_t)main_grain_size_stub;

	if (sel > 0) {
		if (main_grain_size_q != gsize_q[sel]) {
			main_grain_size_q = gsize_q[sel];
			fenykl_dcache_flush();
			gsize_st.q_set++;
			fenykl_log_info(&main_grain_size_log, "factor %u/4096", main_grain_size_q);
		}
		if (gsize_st.ours)
			return;
		if (fenykl_rd32(GSIZE_WORD) != GSIZE_STOCK) {
			if (!gsize_st.warned)
				fenykl_log_err(&main_grain_size_log, "%08x holds %08x: left alone", GSIZE_WORD,
					       fenykl_rd32(GSIZE_WORD));
			gsize_st.warned = true;
			gsize_st.refused++;
			return;
		}
		gsize_st.ours = gsize_cas(GSIZE_WORD, GSIZE_STOCK, stub);
		fenykl_log_info(&main_grain_size_log, "kind-3 entry %08x -> stub %08x: %d", GSIZE_WORD, stub,
				gsize_st.ours);
	} else if (gsize_st.ours) {
		if (!gsize_cas(GSIZE_WORD, stub, GSIZE_STOCK) && fenykl_rd32(GSIZE_WORD) != GSIZE_STOCK)
			fenykl_log_warn(&main_grain_size_log, "word %08x holds %08x", GSIZE_WORD,
					fenykl_rd32(GSIZE_WORD));
		gsize_st.ours = false;
		gsize_st.warned = false;
		gsize_st.restores++;
		main_grain_size_q = 4096u;
		fenykl_dcache_flush();
		fenykl_log_info(&main_grain_size_log, "kind-3 entry: stock target back");
	}
}

static void main_grain_size_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_grain_size_log, "Grain size %s (was %s)", gsize_names[main_grain_size_sel],
			gsize_names[old]);
}

/* Checks the exact firmware; the option does nothing otherwise. */
void main_grain_size_start(void)
{
	volatile uint32_t *n = (volatile uint32_t *)gsize_counts();
	bool ok = true;

	for (unsigned int i = 0; i < 4; i++)
		n[i] = 0;
	main_grain_size_base = (uint32_t)n;
	fenykl_dcache_flush();

	for (unsigned int i = 0; i < sizeof(gsize_checks) / sizeof(gsize_checks[0]); i++)
		if (fenykl_rd32(gsize_checks[i].addr) != gsize_checks[i].value) {
			fenykl_log_err(&main_grain_size_log, "%08x = %08x, not %08x", gsize_checks[i].addr,
				       fenykl_rd32(gsize_checks[i].addr), gsize_checks[i].value);
			ok = false;
		}
	for (unsigned int k = 0; k < sizeof(gsize_code) / sizeof(gsize_code[0]); k++)
		for (unsigned int i = 0; i < gsize_code[k].n; i++)
			if (fenykl_rd8(gsize_code[k].addr + i) != gsize_code[k].bytes[i]) {
				fenykl_log_err(&main_grain_size_log, "code %08x differs", gsize_code[k].addr);
				ok = false;
				break;
			}
	ok &= fenykl_rd32(GSIZE_WORD) == GSIZE_STOCK;
	gsize_st.ready = ok;
	fenykl_log_info(&main_grain_size_log, "grain size: firmware checks %s",
			ok ? "ok" : "FAILED, option inert");
}

static void gsize_log_counts(bool force)
{
	const volatile uint32_t *n = gsize_counts();
	uint32_t a = n[0], b = n[1], d = n[2];

	if (!force && a == gsize_st.seen[0] && b == gsize_st.seen[1] && d == gsize_st.seen[2])
		return;
	gsize_st.seen[0] = a;
	gsize_st.seen[1] = b;
	gsize_st.seen[2] = d;
	fenykl_log_info(&main_grain_size_log, "textures scaled: cpu0 %u cpu1 %u cpu2 %u", a, b, d);
	fenykl_log_info(&main_grain_size_log, "  last destination %u x %u", main_grain_size_last & 0xFFFFu,
			main_grain_size_last >> 16);
}

void main_grain_size_tick(void)
{
	if (!gsize_st.ready)
		return;
	gsize_st.ticks++;
	if (gsize_st.ticks % GSIZE_PERIOD)
		return;
	int sel = main_grain_size_sel;

	if (sel < 0 || (unsigned int)sel >= GSIZE_LEVELS)
		sel = 0;
	gsize_assert((unsigned int)sel);
	gsize_log_counts(false);
}

void main_grain_size_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_grain_size_log, level);
}

void main_grain_size_status(void)
{
	fenykl_log_info(&main_grain_size_log, "grain size %s: ready %d on %d q %u",
			gsize_names[main_grain_size_sel], gsize_st.ready, gsize_st.ours, main_grain_size_q);
	fenykl_log_info(&main_grain_size_log, "  restores %u refused %u", gsize_st.restores,
			gsize_st.refused);
	gsize_log_counts(true);
}
