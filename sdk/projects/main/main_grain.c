/*
 * main: option "Grain" (E-M10 II v1.4): colour grain. The stock ART filter Grainy Film I/II becomes
 * the carrier: while the option is Weak or Strong, a Grainy Film still keeps its colours, takes the
 * colours and tone of the "Muted look" recipe and gets a lighter grain. Off puts every changed word
 * back. No firmware code byte is changed, nothing is saved to flash.
 *
 * Why Grainy Film and not grain on Muted: the grain itself (texture, the three-job capture path and
 * the mixer that adds it) exists only in the Grainy Film chain, chosen by the job classifier
 * 0x6048699F in code. Grainy Film's colour configuration, mixer and tone are reached through data
 * words, so the plugin can change them; routing Muted into the grain jobs would need code patches.
 * Grainy Film's colour configuration and grain mixer run on CPU0 for stills (camera run 2026-11-24:
 * the counting stubs of "Grain diag" counted 5 chroma and 1 mixer call per Grainy Film still on
 * CPU0; the CPU2 calls came from live view). olympus-e120-lab e120_lab/GRAIN-PLUGIN.md has the
 * evidence; e120_lab/grain_plugin.py runs this module's stubs and data changes in the emulator.
 *
 * Changes while on (each only from its exact stock value, put back when the option goes off):
 *  1. Fixed chroma: the Grainy Film I/II targets of the fixed-chroma selector 0x604BA4F3
 *     (0x60602554, 0x6060255C, stock 0x604BA53D) -> the counting chroma stub (main_grain_stub.S),
 *     which returns as the selector does for a mode without fixed chroma (0x604BA604): the
 *     configuration keeps Cb/Cr instead of the neutral YC word 0x00808001.
 *  2. Grain mixer: selector-1 row 0x605F9D28 (stock 0x604ACC95, only Grainy Film I/II at stage
 *     0x100) -> the mixer stub: the image keeps Cb/Cr (source-0 gains 1024, stock 0); the words
 *     +108/+112/+152 come from the selected level (grain_levels, stock 0x2A0000/1024/1024).
 *  3. Colour: two new rows in the free slots of the descriptor key table 0x60601EC4 (open
 *     addressing, 64 rows of {key, target}; the probe stops at key 0): 0x60602014 = {0x01010068,
 *     0x604B915A} and 0x6060204C = {0x01020068, 0x604B915A}. Grainy Film I/II then find Muted's
 *     descriptor (0x60600CF8 sRGB / 0x60600D2C AdobeRGB) instead of the shared default 0x60600BC0
 *     (Natural, i-Enhance, scenes), so main_look.c's recipe table applies. Every other key finds
 *     what it found before (an absent key's probe only runs on to the next empty row).
 *  4. Tone: Grainy Film's final-stage tone tables 0x605E1F4E (I) and 0x605E2F4E (II) (256 x u16,
 *     each referenced only by its immediate in the curve picker 0x604B9D29, no pointer to repoint)
 *     are rewritten in place with the current Muted contrast-0 curve 0x605DF74E (stock Muted or the
 *     recipe curve main_look.c writes there), after a checksum check of the stock bytes; restored
 *     when off. The earlier Grainy stages use the neutral curve 0x605D8144 (emulator), so the final
 *     stage carries the Muted tone instead of Grainy Film's hard contrast.
 *
 * Order on: tone, rows, fixed chroma, mixer; off: the reverse. Each half-done state is a valid photo
 * (stock Grainy Film, or colour without the lighter grain). Keep "Grain diag" off: it uses the same
 * three jump-table words, and whoever finds them stock first keeps them.
 */
#include "main.h"
#include "main_grain.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_grain_log, "grain", FENYKL_LOG_INFO);

#define GRAIN_PERIOD (500u / MAIN_TICK_MS)	/* ticks between checks */

/* The three mixer words the stub takes from the plugin (stock Grainy Film values in GRAIN_STOCK):
   +108 the grain source's shift/mode word, +112 its Y gain, +152 the output-section word.
   Camera run 2026-11-24: +112 = 256 (Weak) and 512 (Strong) gave the same grain pixel for pixel
   (olympus-e120-lab e120_lab/CAMERA-RUN-3.md), so which word sets the visible grain strength is
   open. The T levels each change one word from stock for one camera run; Weak/Strong stay as they
   were until that run says which word to use. */
struct grain_level {
	uint32_t mode1, gain, coef;
};

#define GRAIN_MODE1_STOCK 0x002A0000u
#define GRAIN_STOCK { GRAIN_MODE1_STOCK, 1024u, 1024u }

static const char *const grain_names[] = {
	"Off", "Weak", "Strong", "T1-g0", "T2-g2048", "T3-c512", "T4-c0", "T5-c2048", "T6-m0",
};
static const struct grain_level grain_levels[] = {
	GRAIN_STOCK,					/* Off: not applied */
	{ GRAIN_MODE1_STOCK, 256u, 1024u },		/* Weak */
	{ GRAIN_MODE1_STOCK, 512u, 1024u },		/* Strong */
	{ GRAIN_MODE1_STOCK, 0u, 1024u },		/* T1: source-1 Y gain 0 */
	{ GRAIN_MODE1_STOCK, 2048u, 1024u },		/* T2: source-1 Y gain 2048 */
	{ GRAIN_MODE1_STOCK, 1024u, 512u },		/* T3: +152 = 512 */
	{ GRAIN_MODE1_STOCK, 1024u, 0u },		/* T4: +152 = 0 */
	{ GRAIN_MODE1_STOCK, 1024u, 2048u },		/* T5: +152 = 2048 */
	{ 0u, 256u, 1024u },				/* T6: +108 = 0 (no source-1 shifts), Y gain 256 */
};
_Static_assert(sizeof(grain_names) / sizeof(grain_names[0]) ==
	       sizeof(grain_levels) / sizeof(grain_levels[0]), "one level per name");
#define GRAIN_LEVELS (sizeof(grain_levels) / sizeof(grain_levels[0]))

static void main_grain_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_ENUM(main_grain_sel, "main.grain", "Grain", &main_grp_look, 0, grain_names,
		.on_change = main_grain_apply);

/* The firmware helper the mixer stub calls (the stock selector-1 target calls it first). An
   absolute symbol, so the stub's call is a link-time PC-relative call to the firmware. */
__asm__("\t.global _main_grain_fw_mixer_init\n"
	"\t.set _main_grain_fw_mixer_init, 0x604AC945\n");

extern void main_grain_chroma_stub(void);
extern void main_grain_mixer_stub(void);

/* Read by the stubs on any core: written before any entry points at a stub. */
uint32_t main_grain_mode1 = GRAIN_MODE1_STOCK;
uint32_t main_grain_gain = 1024u;
uint32_t main_grain_coef = 1024u;
uint32_t main_grain_chroma_base;
uint32_t main_grain_mixer_base;

struct grain_counts {
	uint32_t n[4];
} __attribute__((aligned(64)));

static FENYKL_SHARED struct grain_counts grain_chroma, grain_mixer;

/* --- exact-firmware checks ------------------------------------------------------------------- */

#define GRAIN_KEY_I 0x01010068u
#define GRAIN_KEY_II 0x01020068u
#define GRAIN_ROW_EMPTY 0x604B9186u	/* target word of an empty key row (never read) */
#define GRAIN_MUTED_CODE 0x604B915Au	/* Muted's descriptor code (sRGB/AdobeRGB by request +1063) */
#define GRAIN_TONE_MUTED 0x605DF74Eu	/* Muted Y tone curve at contrast 0 (main_look.c's tone) */

#ifndef GRAIN_FNV_I
#define GRAIN_FNV_I 0x7817E221u		/* FNV-1a of the stock 512 bytes at 0x605E1F4E */
#define GRAIN_FNV_II 0xE7C7F123u	/* ... at 0x605E2F4E */
#endif

/* Words that must hold these values for the stubs to be right: the selector rows' keys and the
   Muted row, and the stock code the mixer stub repeats (selector-1 target and the common tail). */
static const struct {
	uint32_t addr, value;
} grain_checks[] = {
	{ 0x60602550u, GRAIN_KEY_I - 4u },	/* chroma selector row: key - 4 */
	{ 0x60602558u, GRAIN_KEY_II - 4u },
	{ 0x605F9D24u, 1u },			/* mixer selector row: selector 1 */
	{ 0x60601FA4u, 3u },			/* descriptor key table: Muted row */
	{ 0x60601FA8u, GRAIN_MUTED_CODE },
};

/* 0x604ACC95..0x604ACCAC (selector-1 target) and 0x604AD1AD..0x604AD1CD (tail), stock bytes. */
static const uint8_t grain_code_head[] = {
	0xF8, 0x03, 0x08, 0x26, 0xA8, 0x17, 0xF1, 0x62, 0x98, 0xCD, 0xA7, 0xFC, 0xC0, 0x08,
	0xFC, 0xCC, 0x01, 0x20, 0xEE, 0x0E, 0xCC, 0x04, 0x05,
};
static const uint8_t grain_code_tail[] = {
	0xF8, 0x12, 0x04, 0xFC, 0xCC, 0x00, 0x00, 0x2A, 0x00, 0xF8, 0x12, 0x40, 0xF8, 0x1E, 0x44,
	0x04, 0xF8, 0x16, 0x48, 0xF8, 0x12, 0x6C, 0xF8, 0x1E, 0x70, 0x84, 0xF8, 0x12, 0x74,
	0xDF, 0xF0, 0x14,
};
#define GRAIN_CODE_HEAD 0x604ACC95u
#define GRAIN_CODE_TAIL 0x604AD1ADu

/* --- the changed words ----------------------------------------------------------------------- */

struct grain_word {
	const char *name;
	uint32_t word, stock;
	void (*stub)(void);
	bool ours;
};

static struct grain_word grain_words[] = {
	{ "chroma-I", 0x60602554u, 0x604BA53Du, main_grain_chroma_stub, false },
	{ "chroma-II", 0x6060255Cu, 0x604BA53Du, main_grain_chroma_stub, false },
	{ "mixer-1", 0x605F9D28u, 0x604ACC95u, main_grain_mixer_stub, false },
};

#define GRAIN_WORDS (sizeof(grain_words) / sizeof(grain_words[0]))

struct grain_row {
	uint32_t row, key;
	bool ours;
};

static struct grain_row grain_rows[] = {
	{ 0x60602014u, GRAIN_KEY_I, false },
	{ 0x6060204Cu, GRAIN_KEY_II, false },	/* its probe crosses 0x60602014: both or neither */
};

#define GRAIN_ROWS (sizeof(grain_rows) / sizeof(grain_rows[0]))

struct grain_tone {
	const char *name;
	uint32_t addr, fnv;
	uint16_t stock[256];
	bool ours;
};

static struct grain_tone grain_tones[] = {
	{ "tone-I", 0x605E1F4Eu, GRAIN_FNV_I, { 0 }, false },
	{ "tone-II", 0x605E2F4Eu, GRAIN_FNV_II, { 0 }, false },
};

#define GRAIN_TONES (sizeof(grain_tones) / sizeof(grain_tones[0]))

struct grain_state {
	uint32_t ticks;
	uint16_t tone_now[256];		/* what the plugin last wrote into its tone tables */
	uint32_t seen_chroma[3], seen_mixer[3];
	uint32_t restores, refused, tone_writes;
	bool ready, on, warned;
};

static struct grain_state grain_st;

static uint32_t grain_fnv(const volatile uint8_t *p, uint32_t n)
{
	uint32_t h = 0x811C9DC5u;

	for (uint32_t i = 0; i < n; i++)
		h = (h ^ p[i]) * 0x01000193u;
	return h;
}

/* Stores new into word if it still holds old, D-cache written back around it (as main_look.c). */
static bool grain_cas(uint32_t word, uint32_t old, uint32_t new)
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

static void grain_refuse(const char *what, uint32_t addr, uint32_t now)
{
	if (!grain_st.warned)
		fenykl_log_err(&main_grain_log, "%s %08x holds %08x: left alone", what, addr, now);
	grain_st.warned = true;
	grain_st.refused++;
}

static const volatile uint32_t *grain_counts(const struct grain_counts *c)
{
	return FENYKL_UNCACHED(c->n);
}

static volatile uint16_t *grain_u16(uint32_t addr)
{
	return FENYKL_UNCACHED(addr);
}

/* --- tone ------------------------------------------------------------------------------------ */

static bool grain_tone_holds(const struct grain_tone *t, const uint16_t *v)
{
	const volatile uint16_t *p = grain_u16(t->addr);

	for (unsigned int i = 0; i < 256; i++)
		if (p[i] != v[i])
			return false;
	return true;
}

static void grain_tone_write(const struct grain_tone *t, const uint16_t *v)
{
	volatile uint16_t *p = grain_u16(t->addr);

	for (unsigned int i = 0; i < 256; i++)
		p[i] = v[i];
}

/* Writes the current Muted curve into both tables (from stock, or over the plugin's own last
   curve when the recipe's curve changed). A table changed by anyone else is left alone. */
static void grain_tone_on(void)
{
	const volatile uint16_t *m = grain_u16(GRAIN_TONE_MUTED);
	static uint16_t want[256];	/* plugin task only */
	bool changed = false;

	for (unsigned int i = 0; i < 256; i++)
		want[i] = (uint16_t)m[i];
	for (unsigned int k = 0; k < GRAIN_TONES; k++) {
		struct grain_tone *t = &grain_tones[k];
		const uint16_t *from = t->ours ? grain_st.tone_now : t->stock;

		if (t->ours && grain_tone_holds(t, want))
			continue;
		if (!grain_tone_holds(t, from)) {
			grain_refuse(t->name, t->addr, fenykl_rd16(t->addr));	/* 2-byte aligned */
			t->ours = false;
			continue;
		}
		grain_tone_write(t, want);
		t->ours = true;
		changed = true;
	}
	if (!changed)
		return;
	for (unsigned int i = 0; i < 256; i++)
		grain_st.tone_now[i] = want[i];
	grain_st.tone_writes++;
	fenykl_dcache_flush();
	fenykl_log_info(&main_grain_log, "tone: Muted curve in Grainy Film's final tables");
}

static void grain_tone_off(void)
{
	bool changed = false;

	for (unsigned int k = 0; k < GRAIN_TONES; k++) {
		struct grain_tone *t = &grain_tones[k];

		if (!t->ours)
			continue;
		if (grain_tone_holds(t, grain_st.tone_now)) {
			grain_tone_write(t, t->stock);
			changed = true;
		} else {
			fenykl_log_warn(&main_grain_log, "%s changed by someone else: left alone", t->name);
		}
		t->ours = false;
	}
	if (changed) {
		fenykl_dcache_flush();
		fenykl_log_info(&main_grain_log, "tone: stock back");
	}
}

/* --- descriptor key rows --------------------------------------------------------------------- */

/* A row is filled target first, then key, and emptied key first: a lookup never sees our key with
   the empty-row target. */
static void grain_rows_on(void)
{
	for (unsigned int i = 0; i < GRAIN_ROWS; i++) {
		struct grain_row *r = &grain_rows[i];
		uint32_t key = fenykl_rd32(r->row), target = fenykl_rd32(r->row + 4u);

		if (r->ours)
			continue;
		if (key != 0 || (target != GRAIN_ROW_EMPTY && target != GRAIN_MUTED_CODE)) {
			grain_refuse("key row", r->row, key);
			continue;
		}
		if (target != GRAIN_MUTED_CODE && !grain_cas(r->row + 4u, GRAIN_ROW_EMPTY, GRAIN_MUTED_CODE))
			continue;
		r->ours = grain_cas(r->row, 0u, r->key);
		if (r->ours)
			fenykl_log_info(&main_grain_log, "key %08x -> Muted descriptor (row %08x)", r->key,
					r->row);
	}
}

static void grain_rows_off(void)
{
	for (unsigned int i = GRAIN_ROWS; i-- > 0;) {
		struct grain_row *r = &grain_rows[i];

		if (!r->ours)
			continue;
		if (grain_cas(r->row, r->key, 0u))
			grain_cas(r->row + 4u, GRAIN_MUTED_CODE, GRAIN_ROW_EMPTY);
		else
			fenykl_log_warn(&main_grain_log, "row %08x changed by someone else", r->row);
		r->ours = false;
		fenykl_log_info(&main_grain_log, "key %08x: row emptied", r->key);
	}
}

/* --- jump-table words ------------------------------------------------------------------------ */

static void grain_words_on(void)
{
	for (unsigned int i = 0; i < GRAIN_WORDS; i++) {
		struct grain_word *w = &grain_words[i];
		uint32_t stub = (uint32_t)w->stub, now = fenykl_rd32(w->word);

		if (w->ours)
			continue;
		if (now != w->stock) {
			grain_refuse(w->name, w->word, now);
			continue;
		}
		w->ours = grain_cas(w->word, w->stock, stub);
		fenykl_log_info(&main_grain_log, "%s: %08x -> stub %08x: %d", w->name, w->word, stub,
				w->ours);
	}
}

static void grain_words_off(void)
{
	for (unsigned int i = GRAIN_WORDS; i-- > 0;) {
		struct grain_word *w = &grain_words[i];
		uint32_t stub = (uint32_t)w->stub;

		if (!w->ours)
			continue;
		if (!grain_cas(w->word, stub, w->stock) && fenykl_rd32(w->word) != w->stock)
			fenykl_log_warn(&main_grain_log, "%s: word %08x holds %08x", w->name, w->word,
					fenykl_rd32(w->word));
		w->ours = false;
		fenykl_log_info(&main_grain_log, "%s: stock target back", w->name);
	}
}

/* --- option ---------------------------------------------------------------------------------- */

/* The mixer stub runs on CPU0 like this task (stills), so with interrupts masked it sees all three
   words of one level. */
static void grain_set_level(const struct grain_level *l)
{
	uint32_t psw;

	if (main_grain_mode1 == l->mode1 && main_grain_gain == l->gain && main_grain_coef == l->coef)
		return;
	psw = fenykl_irq_save();
	main_grain_mode1 = l->mode1;
	main_grain_gain = l->gain;
	main_grain_coef = l->coef;
	fenykl_irq_restore(psw);
	fenykl_dcache_flush();
	fenykl_log_info(&main_grain_log, "mixer: +108 %08x +112 %u +152 %u", l->mode1, l->gain, l->coef);
}

static void grain_assert(int sel)
{
	if (sel > 0) {
		grain_set_level(&grain_levels[sel]);
		grain_tone_on();
		grain_rows_on();
		grain_words_on();
		grain_st.on = true;
	} else if (grain_st.on) {
		grain_words_off();
		grain_rows_off();
		grain_tone_off();
		grain_st.on = false;
		grain_st.warned = false;
		grain_st.restores++;
	}
}

static void main_grain_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_grain_log, "Grain %s (was %s)", grain_names[main_grain_sel],
			grain_names[old]);
}

/* Checks the exact firmware and saves the stock tone tables; the option does nothing otherwise. */
void main_grain_start(void)
{
	volatile uint32_t *a = (volatile uint32_t *)grain_counts(&grain_chroma);
	volatile uint32_t *b = (volatile uint32_t *)grain_counts(&grain_mixer);
	bool ok = true;

	for (unsigned int i = 0; i < 4; i++)
		a[i] = b[i] = 0;
	main_grain_chroma_base = (uint32_t)a;
	main_grain_mixer_base = (uint32_t)b;
	fenykl_dcache_flush();

	for (unsigned int i = 0; i < sizeof(grain_checks) / sizeof(grain_checks[0]); i++)
		if (fenykl_rd32(grain_checks[i].addr) != grain_checks[i].value) {
			fenykl_log_err(&main_grain_log, "%08x = %08x, not %08x", grain_checks[i].addr,
				       fenykl_rd32(grain_checks[i].addr), grain_checks[i].value);
			ok = false;
		}
	for (unsigned int i = 0; i < sizeof(grain_code_head); i++)
		ok &= fenykl_rd8(GRAIN_CODE_HEAD + i) == grain_code_head[i];
	for (unsigned int i = 0; i < sizeof(grain_code_tail); i++)
		ok &= fenykl_rd8(GRAIN_CODE_TAIL + i) == grain_code_tail[i];
	for (unsigned int i = 0; i < GRAIN_WORDS; i++)
		ok &= fenykl_rd32(grain_words[i].word) == grain_words[i].stock;
	for (unsigned int i = 0; i < GRAIN_ROWS; i++)
		ok &= fenykl_rd32(grain_rows[i].row) == 0 &&
		      fenykl_rd32(grain_rows[i].row + 4u) == GRAIN_ROW_EMPTY;
	for (unsigned int k = 0; k < GRAIN_TONES; k++) {
		struct grain_tone *t = &grain_tones[k];
		const volatile uint16_t *p = grain_u16(t->addr);
		uint32_t fnv;

		for (unsigned int i = 0; i < 256; i++)
			t->stock[i] = (uint16_t)p[i];
		fnv = grain_fnv((const volatile uint8_t *)t->stock, 512);
		if (fnv != t->fnv) {
			fenykl_log_err(&main_grain_log, "%s %08x: fnv %08x, not %08x", t->name, t->addr,
				       fnv, t->fnv);
			ok = false;
		}
	}
	grain_st.ready = ok;
	fenykl_log_info(&main_grain_log, "grain: firmware checks %s", ok ? "ok" : "FAILED, option inert");
}

static void grain_log_counts(const char *what, const struct grain_counts *c, uint32_t *seen,
			     bool force)
{
	const volatile uint32_t *n = grain_counts(c);
	uint32_t a = n[0], b = n[1], d = n[2];

	if (!force && a == seen[0] && b == seen[1] && d == seen[2])
		return;
	seen[0] = a;
	seen[1] = b;
	seen[2] = d;
	fenykl_log_info(&main_grain_log, "%s calls: cpu0 %u cpu1 %u cpu2 %u", what, a, b, d);
}

void main_grain_tick(void)
{
	if (!grain_st.ready)
		return;
	grain_st.ticks++;
	if (grain_st.ticks % GRAIN_PERIOD)
		return;
	int sel = main_grain_sel;

	if (sel < 0 || (unsigned int)sel >= GRAIN_LEVELS)
		sel = 0;
	grain_assert(sel);
	/* counts as they change, so a still's calls show up next to its time in the log */
	grain_log_counts("chroma", &grain_chroma, grain_st.seen_chroma, false);
	grain_log_counts("mixer", &grain_mixer, grain_st.seen_mixer, false);
}

void main_grain_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_grain_log, level);
}

void main_grain_status(void)
{
	/* at most 4 arguments per log call */
	fenykl_log_info(&main_grain_log, "grain %s: ready %d on %d", grain_names[main_grain_sel],
			grain_st.ready, grain_st.on);
	fenykl_log_info(&main_grain_log, "  mixer +108 %08x +112 %u +152 %u", main_grain_mode1,
			main_grain_gain, main_grain_coef);
	fenykl_log_info(&main_grain_log, "  words %d%d%d", grain_words[0].ours, grain_words[1].ours,
			grain_words[2].ours);
	fenykl_log_info(&main_grain_log, "  rows %d%d tones %d%d",
			grain_rows[0].ours, grain_rows[1].ours, grain_tones[0].ours, grain_tones[1].ours);
	fenykl_log_info(&main_grain_log, "  tone writes %u restores %u refused %u", grain_st.tone_writes,
			grain_st.restores, grain_st.refused);
	grain_log_counts("chroma", &grain_chroma, grain_st.seen_chroma, true);
	grain_log_counts("mixer", &grain_mixer, grain_st.seen_mixer, true);
}
