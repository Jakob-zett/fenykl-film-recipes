/*
 * main: option "Muted look" (E-M10 II v1.4). Replaces the H/S/L colour table the stock Picture Mode
 * Muted (processing key 3) reads, by repointing its descriptor word at an uncached copy that holds
 * recipe coefficients; "Stock" puts the stock word back. No firmware byte is changed, nothing is
 * saved to flash: power off, or delete FENYKL.BIN, and Muted is stock again.
 *
 * Firmware facts (olympus-e120-lab, exact E-M10 II 1.4 main, e120_lab/preset_pointer_probe.py):
 *   descriptor word 0x60600CF8 -> table 0x605EEFF0 (Muted, sRGB) and 0x60600D2C -> 0x605EFBC4
 *   (Muted, AdobeRGB) are the only references to these tables. The configuration builder reads
 *   twelve 28-byte records (H/S/L at +12/+14/+16) and ten LUT sources at table + 336..3088, so the
 *   copy holds all 3088 bytes. In the emulator a repointed word gives exactly the copy's H/S/L and
 *   relocated LUT pointers; the stock word gives the stock configuration back; other modes are
 *   untouched. Not yet shown on the camera: per-shot rebuild, pixel effect, live view.
 *
 * A copy is filled only from a stock table that matches its checksum, only while no descriptor
 * word points at it, and is stored with one aligned 32-bit compare-and-store (interrupts masked).
 * Two copies per table alternate, so a change of recipe never rewrites the copy a running job may
 * still read.
 */
#include "main.h"
#include "main_look.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_look_log, "look", FENYKL_LOG_INFO);

#define LOOK_TABLE_BYTES 3088u
#define LOOK_RECORDS 12u
#define LOOK_RECORD_BYTES 28u
#define LOOK_PERIOD (500u / MAIN_TICK_MS)	/* ticks between checks */
#define LOOK_QUIET (2000u / MAIN_TICK_MS)	/* ticks a released copy rests before a refill */

enum { LOOK_H, LOOK_S, LOOK_L };

struct look_table {
	const char *name;
	uint32_t word;		/* descriptor word the firmware reads the table pointer from */
	uint32_t stock;		/* stock table address held by the word */
	uint32_t fnv;		/* FNV-1a of the stock table's LOOK_TABLE_BYTES */
};

/* FNV-1a of the exact E-M10 II 1.4 stock tables; the simulator test supplies its own. */
#ifndef LOOK_FNV_SRGB
#define LOOK_FNV_SRGB 0xBADC2EE2u
#define LOOK_FNV_ADOBE 0x61D44E36u
#endif

static const struct look_table look_tables[] = {
	{ "muted-srgb", 0x60600CF8u, 0x605EEFF0u, LOOK_FNV_SRGB },
	{ "muted-adobe", 0x60600D2Cu, 0x605EFBC4u, LOOK_FNV_ADOBE },
};

#define LOOK_N (sizeof(look_tables) / sizeof(look_tables[0]))

/* One edit: add delta to one axis of one record. */
struct look_edit {
	uint8_t record;
	uint8_t axis;
	int16_t delta;
};

struct look_recipe {
	const char *name;
	const struct look_edit *edits;
	unsigned int n;
};

/*
 * Only records 0, 1, 2, 6, 7, 8 and 9 act: the stock source mask 0x03C7 of this table enables just
 * these in Olympus' own colour-correction code (olympus-e120-lab WORKSPACE-PIXELS.md, run on exactly
 * this Muted table). Records 0/1 also lie in a neighbouring table's overlong LUT transfer, but that
 * transfer reads the stock table, never our copy, so editing them in the copy is harmless.
 *
 * Chrome0 is a mechanism test, not a tuned Classic Chrome: every active record loses 64 raw
 * saturation. CalRn adds +384 raw saturation to record n alone, to see on the camera which hues it
 * moves (record 1 acts on blue sky in an OM Workspace render).
 */
#define LOOK_DESAT(r) { (r), LOOK_S, -64 }
static const struct look_edit look_chrome0[] = {
	LOOK_DESAT(0), LOOK_DESAT(1), LOOK_DESAT(2), LOOK_DESAT(6),
	LOOK_DESAT(7), LOOK_DESAT(8), LOOK_DESAT(9),
};
#define LOOK_CAL(r) static const struct look_edit look_cal##r[] = { { (r), LOOK_S, 384 } }
LOOK_CAL(0); LOOK_CAL(1); LOOK_CAL(2); LOOK_CAL(6); LOOK_CAL(7); LOOK_CAL(8); LOOK_CAL(9);

#define LOOK_R(nm, e) { nm, e, sizeof(e) / sizeof(e[0]) }
static const struct look_recipe look_recipes[] = {
	{ "Stock", NULL, 0 },
	LOOK_R("Chrome0", look_chrome0),
	LOOK_R("CalR0", look_cal0), LOOK_R("CalR1", look_cal1), LOOK_R("CalR2", look_cal2),
	LOOK_R("CalR6", look_cal6), LOOK_R("CalR7", look_cal7), LOOK_R("CalR8", look_cal8),
	LOOK_R("CalR9", look_cal9),
};

#define LOOK_RECIPES (sizeof(look_recipes) / sizeof(look_recipes[0]))

/* One name per recipe and nothing else: FENYKL_CFG_ENUM counts the array (a NULL terminator
   would become an empty 12th value that cfg rejects and the settings tab dereferences). */
static const char *const look_names[] = {
	"Stock", "Chrome0", "CalR0", "CalR1", "CalR2", "CalR6", "CalR7", "CalR8", "CalR9",
};
_Static_assert(sizeof(look_names) / sizeof(look_names[0]) == LOOK_RECIPES,
	       "one look name per recipe");

static void main_look_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_GROUP(main_grp_look, "Look", 2);
FENYKL_CFG_ENUM(main_look_sel, "main.look.muted", "Muted look", &main_grp_look, 0, look_names,
		.on_change = main_look_apply);

/* The copies: read by the firmware on every core, so used through the uncached alias only. */
struct look_copy {
	uint8_t b[LOOK_TABLE_BYTES];
} __attribute__((aligned(64)));

static FENYKL_SHARED struct look_copy look_copies[LOOK_N][2];

struct look_state {
	int recipe[LOOK_N][2];		/* recipe in copy k, -1 = none */
	uint32_t released[LOOK_N][2];	/* tick the copy was last unpointed */
	int active[LOOK_N];		/* copy the word points at, -1 = stock */
	bool warned[LOOK_N];
	uint32_t ticks, stores, restores, refused;
};

static struct look_state look_st = {
	.recipe = { { -1, -1 }, { -1, -1 } },
	.active = { -1, -1 },
};

static volatile uint8_t *look_copy(unsigned int t, unsigned int k)
{
	return FENYKL_UNCACHED(look_copies[t][k].b);
}

static uint32_t look_fnv(const volatile uint8_t *p, uint32_t n)
{
	uint32_t h = 0x811C9DC5u;

	for (uint32_t i = 0; i < n; i++)
		h = (h ^ p[i]) * 0x01000193u;
	return h;
}

static int16_t look_rd16(const volatile uint8_t *p)
{
	return (int16_t)(p[0] | p[1] << 8);
}

static void look_wr16(volatile uint8_t *p, int16_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)((uint16_t)v >> 8);
}

/* Stores new into word if it still holds old, D-cache written back around it. */
static bool look_cas(uint32_t word, uint32_t old, uint32_t new)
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

/* Fills copy k of table t with the stock table plus recipe r; false if the stock does not match. */
static bool look_fill(unsigned int t, unsigned int k, int r)
{
	const struct look_table *tb = &look_tables[t];
	const volatile uint8_t *stock = FENYKL_UNCACHED(tb->stock);
	volatile uint8_t *c = look_copy(t, k);
	const struct look_recipe *rc = &look_recipes[r];

	if (look_fnv(stock, LOOK_TABLE_BYTES) != tb->fnv)
		return false;
	for (uint32_t i = 0; i < LOOK_TABLE_BYTES; i++)
		c[i] = stock[i];
	for (unsigned int i = 0; i < rc->n; i++) {
		const struct look_edit *e = &rc->edits[i];
		volatile uint8_t *f = c + e->record * LOOK_RECORD_BYTES + 12u + 2u * e->axis;
		int32_t v = look_rd16(f) + e->delta;

		if (v > 32767)
			v = 32767;
		if (v < -32768)
			v = -32768;
		look_wr16(f, (int16_t)v);
	}
	look_st.recipe[t][k] = r;
	return true;
}

static uint32_t look_ptr(unsigned int t, unsigned int k)
{
	return (uint32_t)look_copy(t, k);
}

/* Puts the stock pointer back if the word holds our copy. */
static void look_restore(unsigned int t)
{
	const struct look_table *tb = &look_tables[t];
	int k = look_st.active[t];

	if (k < 0)
		return;
	if (look_cas(tb->word, look_ptr(t, (unsigned int)k), tb->stock)) {
		look_st.restores++;
		fenykl_log_info(&main_look_log, "%s: stock pointer back", tb->name);
	} else {
		fenykl_log_warn(&main_look_log, "%s: word %08x held %08x, not our copy", tb->name,
				tb->word, fenykl_rd32(tb->word));
	}
	look_st.released[t][k] = look_st.ticks;
	look_st.active[t] = -1;
}

static void look_assert(unsigned int t, int r)
{
	const struct look_table *tb = &look_tables[t];
	int k = look_st.active[t];
	uint32_t now = fenykl_rd32(tb->word);

	if (r == 0) {
		look_restore(t);
		return;
	}
	if (k >= 0 && look_st.recipe[t][k] == r && now == look_ptr(t, (unsigned int)k))
		return;		/* kept */
	if (k >= 0 && now != look_ptr(t, (unsigned int)k)) {
		/* the firmware rewrote the word (section reload?): our copy is no longer in use */
		fenykl_log_warn(&main_look_log, "%s: word now %08x, copy dropped", tb->name, now);
		look_st.released[t][k] = look_st.ticks;
		look_st.active[t] = k = -1;
	}
	if (now != tb->stock && k < 0) {
		if (!look_st.warned[t])
			fenykl_log_err(&main_look_log, "%s: word %08x holds %08x, not stock: waiting",
				       tb->name, tb->word, now);
		look_st.warned[t] = true;
		look_st.refused++;
		return;
	}
	/* the other copy: never the one the word points at, and only after it rested */
	unsigned int n = k < 0 ? 0u : (unsigned int)(1 - k);

	if (k < 0 && look_st.recipe[t][0] != -1 &&
	    look_st.ticks - look_st.released[t][0] < LOOK_QUIET)
		n = 1;
	if (look_st.recipe[t][n] != -1 && look_st.ticks - look_st.released[t][n] < LOOK_QUIET)
		return;		/* both busy or resting: next check */
	if (look_st.recipe[t][n] != r && !look_fill(t, n, r)) {
		if (!look_st.warned[t])
			fenykl_log_err(&main_look_log, "%s: stock table %08x checksum mismatch",
				       tb->name, tb->stock);
		look_st.warned[t] = true;
		look_st.refused++;
		return;
	}
	uint32_t from = k < 0 ? tb->stock : look_ptr(t, (unsigned int)k);

	if (!look_cas(tb->word, from, look_ptr(t, n))) {
		fenykl_log_warn(&main_look_log, "%s: word changed during the store", tb->name);
		return;
	}
	if (k >= 0)
		look_st.released[t][k] = look_st.ticks;
	look_st.active[t] = (int)n;
	look_st.stores++;
	look_st.warned[t] = false;
	fenykl_log_info(&main_look_log, "%s: %s in copy %u at %08x", tb->name, look_recipes[r].name,
			n, look_ptr(t, n));
}

static void main_look_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_look_log, "Muted look %s (was %s)", look_names[main_look_sel],
			look_names[old]);
}

void main_look_start(void)
{
	for (unsigned int t = 0; t < LOOK_N; t++) {
		const struct look_table *tb = &look_tables[t];

		fenykl_log_info(&main_look_log, "%s: word %08x = %08x (stock %08x)", tb->name,
				tb->word, fenykl_rd32(tb->word), tb->stock);
		fenykl_log_info(&main_look_log, "%s: table fnv %08x (stock %08x)", tb->name,
				look_fnv(FENYKL_UNCACHED(tb->stock), LOOK_TABLE_BYTES), tb->fnv);
	}
}

void main_look_tick(void)
{
	look_st.ticks++;
	if (look_st.ticks % LOOK_PERIOD)
		return;
	int r = main_look_sel;

	if (r < 0 || (unsigned int)r >= LOOK_RECIPES)
		r = 0;
	for (unsigned int t = 0; t < LOOK_N; t++)
		look_assert(t, r);
}

void main_look_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_look_log, level);
}

void main_look_status(void)
{
	fenykl_log_info(&main_look_log, "look %s: active %d/%d", look_names[main_look_sel],
			look_st.active[0], look_st.active[1]);
	fenykl_log_info(&main_look_log, "  stores %u restores %u refused %u", look_st.stores,
			look_st.restores, look_st.refused);
}
