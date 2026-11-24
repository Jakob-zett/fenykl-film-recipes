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
 *   untouched. On the camera (2026-11-22) the words, tables and checksums match and the stores
 *   run. Every still capture builds a new job whose colour configuration reads the word afresh,
 *   so a stored recipe reaches the next photo (olympus-e120-lab AUTO-UPDATE.md, main_refresh.c).
 *
 * A copy is filled only from a stock table that matches its checksum, only while no descriptor
 * word points at it, and is stored with one aligned 32-bit compare-and-store (interrupts masked).
 * Two copies per table alternate, so a change of recipe never rewrites the copy a running job may
 * still read.
 */
#include "main.h"
#include "main_look.h"
#include "main_refresh.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_look_log, "look", FENYKL_LOG_INFO);

#define LOOK_TABLE_BYTES 3088u
#define LOOK_RECORDS 12u
#define LOOK_RECORD_BYTES 28u
#define LOOK_PERIOD (500u / MAIN_TICK_MS)	/* ticks between checks */
#define LOOK_QUIET (2000u / MAIN_TICK_MS)	/* ticks a released copy rests before a refill */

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

/*
 * A recipe is a complete 12-colour table: the PEN-F build 3101 COLOR table (same 3028-byte format
 * and generic builder as the E-M10 II tables, all twelve records active by its trailer mask
 * 0x0FFF, which the E-M10 II configuration carries at +0x5D0) with the recipe's own H/S/L
 * coefficients in every record. The bytes after the 3028-byte table (the neighbour's start that the
 * overlong LUT transfer reads) stay those of the stock E-M10 II image. look_recipes.h is generated
 * by olympus-e120-lab export_look_header.py from the user's firmware and fitted recipes
 * (fit_recipes.py: Olympus ColorCorrect responses against the official Fuji F-Log2 LUTs).
 */
#include "look_recipes.h"

#define LOOK_TEMPLATE_BYTES 3028u

struct look_recipe {
	const char *name;
	const int16_t (*coef)[3];	/* [12][H,S,L]; NULL = stock table */
	int16_t wb_r, wb_b;		/* Q12 gains on rows R/B of the colour-matrix bases; 0 = none */
	const uint16_t *tone;		/* Muted Y tone curve, 256 x 0..1023; NULL = stock */
};

/* Mechanism test: every colour +300 raw saturation, unmistakable on the camera. */
static const int16_t look_c_test[12][3] = {
	{ 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 },
	{ 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 }, { 0, 300, 0 },
};

static const struct look_recipe look_recipes[] = {
	{ "Stock", NULL, 0, 0, NULL },
	{ "Test", look_c_test, 0, 0, NULL },
	LOOK_FUJI_RECIPES
};

#define LOOK_RECIPES (sizeof(look_recipes) / sizeof(look_recipes[0]))

/* One name per recipe and nothing else: FENYKL_CFG_ENUM counts the array (a NULL terminator
   would become an empty extra value that cfg rejects and the settings tab dereferences). */
static const char *const look_names[] = { "Stock", "Test", LOOK_FUJI_NAMES };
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

/* Fills copy k of table t: the stock table (checked), then recipe r's template and coefficients;
   false if the stock does not match. */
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
	if (rc->coef) {
		for (uint32_t i = 0; i < LOOK_TEMPLATE_BYTES; i++)
			c[i] = look_penf_template[i];
		for (unsigned int rec = 0; rec < LOOK_RECORDS; rec++)
			for (unsigned int ax = 0; ax < 3; ax++)
				look_wr16(c + rec * LOOK_RECORD_BYTES + 12u + 2u * ax, rc->coef[rec][ax]);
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

/*
 * Tone: the Muted Y tone curve at contrast 0 (0x605DF74E, 256 x u16, referenced only by the Muted
 * branch of the tone picker) is rewritten in place with the recipe's curve; Stock writes the stock
 * values back. The table has no pointer to repoint (the picker loads it as an immediate), so the
 * contents change; written through the uncached alias, only from the checked stock or from a curve
 * this module wrote. Like the H/S/L table it reaches photos when the parameter block is rebuilt.
 */
static struct {
	uint16_t stock[256];
	const uint16_t *now;		/* curve in the table: stock (NULL) or a recipe's */
	bool ready, refused;
} look_tone;

static volatile uint16_t *look_tone_table(void)
{
	return FENYKL_UNCACHED(LOOK_TONE_ADDR);
}

static void look_tone_start(void)
{
	volatile uint16_t *t = look_tone_table();
	uint32_t fnv;

	for (unsigned int i = 0; i < 256; i++)
		look_tone.stock[i] = t[i];
	fnv = look_fnv((const volatile uint8_t *)look_tone.stock, 512);
	look_tone.ready = fnv == LOOK_TONE_FNV;
	fenykl_log_info(&main_look_log, "tone %08x: fnv %08x, ready %d", LOOK_TONE_ADDR, fnv,
			look_tone.ready);
}

static bool look_tone_is(const uint16_t *want)
{
	volatile uint16_t *t = look_tone_table();
	const uint16_t *w = want ? want : look_tone.stock;

	for (unsigned int i = 0; i < 256; i++)
		if (t[i] != w[i])
			return false;
	return true;
}

static void look_tone_assert(const uint16_t *want)
{
	volatile uint16_t *t = look_tone_table();
	const uint16_t *w = want ? want : look_tone.stock;

	if (!look_tone.ready || want == look_tone.now)
		return;
	if (!look_tone_is(look_tone.now)) {		/* someone else changed it: hands off */
		if (!look_tone.refused)
			fenykl_log_err(&main_look_log, "tone table changed by the firmware: left alone");
		look_tone.refused = true;
		return;
	}
	for (unsigned int i = 0; i < 256; i++)
		t[i] = w[i];
	fenykl_dcache_flush();
	look_tone.now = want;
	fenykl_log_info(&main_look_log, "tone %s", want ? "recipe curve" : "stock back");
}

int32_t main_look_wb_gain_r(void)
{
	int r = main_look_sel;

	return r > 0 && (unsigned int)r < LOOK_RECIPES && look_recipes[r].wb_r ? look_recipes[r].wb_r : 4096;
}

int32_t main_look_wb_gain_b(void)
{
	int r = main_look_sel;

	return r > 0 && (unsigned int)r < LOOK_RECIPES && look_recipes[r].wb_b ? look_recipes[r].wb_b : 4096;
}

static void main_look_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_look_log, "Muted look %s (was %s)", look_names[main_look_sel],
			look_names[old]);
	main_look_refresh();
}

void main_look_start(void)
{
	look_tone_start();
	for (unsigned int t = 0; t < LOOK_N; t++) {
		const struct look_table *tb = &look_tables[t];

		fenykl_log_info(&main_look_log, "%s: word %08x = %08x (stock %08x)", tb->name,
				tb->word, fenykl_rd32(tb->word), tb->stock);
		fenykl_log_info(&main_look_log, "%s: table fnv %08x (stock %08x)", tb->name,
				look_fnv(FENYKL_UNCACHED(tb->stock), LOOK_TABLE_BYTES), tb->fnv);
	}
}

/* Words and tone curve hold recipe r (main_refresh.c asks after a refresh pass). */
static bool look_in_place(int r)
{
	for (unsigned int t = 0; t < LOOK_N; t++) {
		int k = look_st.active[t];
		uint32_t now = fenykl_rd32(look_tables[t].word);

		if (r == 0 ? now != look_tables[t].stock :
		    k < 0 || look_st.recipe[t][k] != r || now != look_ptr(t, (unsigned int)k))
			return false;
	}
	return !look_tone.ready || look_tone.refused || look_tone.now == look_recipes[r].tone;
}

void main_look_tick(void)
{
	bool due = main_refresh_due();

	look_st.ticks++;
	if (look_st.ticks % LOOK_PERIOD && !due)
		return;
	int r = main_look_sel;

	if (r < 0 || (unsigned int)r >= LOOK_RECIPES)
		r = 0;
	for (unsigned int t = 0; t < LOOK_N; t++)
		look_assert(t, r);
	look_tone_assert(look_recipes[r].tone);
	if (due)
		main_refresh_done(look_in_place(r));
}

void main_look_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_look_log, level);
	main_refresh_set_level(level);
}

void main_look_status(void)
{
	fenykl_log_info(&main_look_log, "look %s: active %d/%d", look_names[main_look_sel],
			look_st.active[0], look_st.active[1]);
	fenykl_log_info(&main_look_log, "  stores %u restores %u refused %u", look_st.stores,
			look_st.restores, look_st.refused);
	main_refresh_status();
}
