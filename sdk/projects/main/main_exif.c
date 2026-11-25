/*
 * main: option "Name in EXIF" (E-M10 II v1.4). Every photo taken while it is On carries the film
 * recipe or look in its EXIF Artist field, e.g. "fenykl: Portra 400 (ClassicChrome)": the recipe
 * the five Look options hold (act_recipe.c) and its "Muted look" in brackets, else the look alone.
 * No code byte changes, nothing is saved to flash: the camera's own Artist and Copyright settings
 * stay as the user set them; Off, power off or deleting FENYKL.BIN and the photos are stock again.
 *
 * Firmware facts (olympus-e120-lab e120_lab/EXIF-RECIPE.md, exif_recipe.py):
 *   per shot, the EXIF block fill 0x6051000e (from the take code through 0x6050e787) reads property
 *   0x5EF1 (u8, the Copyright Settings switch, setting 361); when it is non-zero it copies property
 *   0x5F01 (Artist name, 63 u8) to block +0x568 and 0x5F11 (Copyright name, 63 u8) to block +0x824
 *   with 0x60511e41 (64 bytes: spaces, the string up to its NUL, a NUL at byte 63); when it is 0
 *   both fields stay zero. Every read goes through the property registry (0x60076078), so a
 *   registry word repointed at a copy changes what the next shot gets. The objects themselves live
 *   in the Mode store's working buffer (0x61b3cac8..), which the save 0x60074ead compares and
 *   writes as a whole: a repointed registry word never reaches flash.
 *
 * What it does, from the plugin task, only while the option is On and the GUI is not in a menu:
 *   - Artist: its registry word -> a copy of the text (two buffers, the word switched once per new
 *     text, so a shot never sees half a text).
 *   - Copyright Settings Off (the user's switch reads 0): the switch's word -> a copy holding 1 and
 *     the Copyright word -> an empty copy (the user's copyright name stays out of the photo). The
 *     settings layer keeps one object pointer per setting in a cache filled at its first access
 *     (0xA1C187D4 + 4 * id, used while byte 0xA1C19EE0 != 0, cleared once at boot by 0x602cb509);
 *     the switch is repointed only while that cache word holds the store object (filled with that
 *     very value when empty, as the first access does), so the menu's setter keeps writing the
 *     store. A cache word found holding the copy is put back to the store object.
 *   - In a menu (the Copyright Settings and their keyboard included) and when Off, every word goes
 *     back to the store object: the menu shows and edits the user's own values.
 * Every word is changed only by a single aligned store under the interrupt mask, only from the
 * value checked (the entry's head names the property and its size), and given back only while it
 * still holds the copy. A value nobody but the plugin should write (a word changed, a copy written
 * through) makes the module give everything back and stay off until the next boot.
 */
#include "main.h"
#include "main_exif.h"
#include "main_look.h"
#include <body.h>
#include <fenykl.h>

FENYKL_LOG_MODULE(main_exif_log, "exif", FENYKL_LOG_INFO);

extern const struct fenykl_cfg_opt fenykl_cfg_main_look_sel;

#define EXIF_ARTIST 0x5F01u		/* u8 x 63 */
#define EXIF_GATE 0x5EF1u		/* u8 x 1 */
#define EXIF_COPYRIGHT 0x5F11u		/* u8 x 63 */
#define EXIF_NAME_LEN 63u
#define EXIF_HEAD(id, n) ((uint32_t)(n) << 16 | (id))	/* registry entry word before the object */
#define EXIF_GATE_SETTING 361u			/* setting id of property 0x5EF1 (map 0x603AA9E0) */
#define EXIF_SETTING_CACHE 0xA1C187D4u		/* u32 per setting id 0..1027 */
#define EXIF_CACHE_ON 0xA1C19EE0u		/* u8, non-zero: the settings layer uses the cache */
#define EXIF_PREFIX "fenykl: "

static const char *const exif_names[] = { "Off", "On" };	/* for the logs */

static void main_exif_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_BOOL(main_exif_sel, "main.look.exif", "Name in EXIF", &main_grp_look, 0,
		.on_change = main_exif_apply);

enum { EW_ARTIST, EW_GATE, EW_COPYRIGHT, EW_N };

static const struct {
	uint16_t id, n;
} exif_props[EW_N] = {
	{ EXIF_ARTIST, EXIF_NAME_LEN }, { EXIF_GATE, 1 }, { EXIF_COPYRIGHT, EXIF_NAME_LEN },
};

/* Read by the firmware on any core through the registry: a .shared line of its own, used through
   the uncached alias only. */
static FENYKL_SHARED struct {
	char text[2][MAIN_EXIF_TEXT];
	char empty[MAIN_EXIF_TEXT];
	uint8_t gate[4];
} exif_buf;

struct exif_word {
	uint32_t slot;			/* registry word changed, 0 = none */
	uint32_t stock;			/* the store object it held */
	uint32_t copy;			/* what it holds now */
};

static struct {
	struct exif_word w[EW_N];
	char text[MAIN_EXIF_TEXT];	/* what text[cur] holds */
	unsigned int cur;
	bool refused, said_gate, said_wait;
	uint32_t ticks, installs, removals, texts, cache_fills, cache_repairs, foreign;
} exif;

static uint32_t exif_u(const void *p)
{
	return (uint32_t)FENYKL_UNCACHED(p);
}

static bool exif_ours(uint32_t a)
{
	uint32_t base = exif_u(&exif_buf);

	return (uint32_t)FENYKL_UNCACHED(a) - base < sizeof(exif_buf);
}

static bool exif_cas(uint32_t at, uint32_t old, uint32_t new)
{
	uint32_t psw = fenykl_irq_save();
	bool same = fenykl_rd32(at) == old;

	if (same)
		fenykl_wr32(at, new);
	fenykl_irq_restore(psw);
	return same;
}

static void exif_strcat(char *dst, unsigned int *n, const char *s)
{
	while (*s && *n < EXIF_NAME_LEN)
		dst[(*n)++] = *s++;
}

static bool exif_streq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

void main_exif_text(char *buf)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_look_sel;
	int32_t v = *o->value;
	const char *look = v >= o->min && v <= o->max ? o->names[v] : "?";
	unsigned int n = 0;
	int r = -1;

#if MAIN_FN
	r = act_recipe_find();
#endif
	memset(buf, 0, MAIN_EXIF_TEXT);
	exif_strcat(buf, &n, EXIF_PREFIX);
	if (r >= 0 && !exif_streq(act_recipes[r].name, look)) {
		exif_strcat(buf, &n, act_recipes[r].name);
		exif_strcat(buf, &n, " (");
		exif_strcat(buf, &n, look);
		exif_strcat(buf, &n, ")");
	} else {
		exif_strcat(buf, &n, look);
	}
}

/* Copies text into buffer i through the uncached alias, NUL-padded. */
static void exif_fill(unsigned int i, const char *text)
{
	volatile char *b = FENYKL_UNCACHED(exif_buf.text[i]);

	for (unsigned int k = 0; k < MAIN_EXIF_TEXT; k++)
		b[k] = text[k];
}

/* Whether buffer i still holds text (no one wrote through the copy). */
static bool exif_holds(unsigned int i, const char *text)
{
	const volatile char *b = FENYKL_UNCACHED(exif_buf.text[i]);

	for (unsigned int k = 0; k < MAIN_EXIF_TEXT; k++)
		if (b[k] != text[k])
			return false;
	return true;
}

static bool exif_empty_holds(void)
{
	const volatile char *b = FENYKL_UNCACHED(exif_buf.empty);

	for (unsigned int k = 0; k < MAIN_EXIF_TEXT; k++)
		if (b[k])
			return false;
	return true;
}

/* The registry word of property i and its store object; false if the entry is not that
   property's (head) or the object is no store object. */
static bool exif_lookup(unsigned int i, uint32_t *slot, uint32_t *obj)
{
	*slot = fbody_prop_slot(exif_props[i].id);
	*obj = fenykl_rd32(*slot);
	return fenykl_rd32(*slot - 4u) == EXIF_HEAD(exif_props[i].id, exif_props[i].n) &&
	       fenykl_dram_ptr(*obj, 1) && !exif_ours(*obj);
}

/* Points property i's registry word at copy. */
static bool exif_put(unsigned int i, uint32_t copy)
{
	struct exif_word *w = &exif.w[i];
	uint32_t slot, obj;

	if (!exif_lookup(i, &slot, &obj) || !exif_cas(slot, obj, copy))
		return false;
	w->slot = slot;
	w->stock = obj;
	w->copy = copy;
	return true;
}

/* Gives property i's word back; false if it no longer held the copy (left as it is). */
static bool exif_take(unsigned int i)
{
	struct exif_word *w = &exif.w[i];
	bool ok = true;

	if (!w->slot)
		return true;
	if (!exif_cas(w->slot, w->copy, w->stock)) {
		exif.foreign++;
		ok = false;
		fenykl_log_err(&main_exif_log, "prop %04x word %08x: %08x, left alone",
			       exif_props[i].id, w->slot, fenykl_rd32(w->slot));
	}
	w->slot = 0;
	return ok;
}

static void exif_remove(void)
{
	if (!exif.w[EW_ARTIST].slot && !exif.w[EW_GATE].slot && !exif.w[EW_COPYRIGHT].slot)
		return;
	for (unsigned int i = 0; i < EW_N; i++)
		exif_take(i);
	exif.removals++;
	fenykl_log_info(&main_exif_log, "words back to the store");
}

static void exif_refuse(const char *why)
{
	fenykl_log_err(&main_exif_log, "%s: off until the next boot", why);
	exif_remove();
	exif.refused = true;
}

/* The settings layer's cache word of the switch holds the store object (or is filled with it). */
static bool exif_cache_ready(uint32_t gate_obj)
{
	uint32_t at = EXIF_SETTING_CACHE + 4u * EXIF_GATE_SETTING;
	uint32_t c;

	if (!fenykl_rd8(EXIF_CACHE_ON))
		return false;
	c = fenykl_rd32(at);
	if (c == 0 && exif_cas(at, 0, gate_obj)) {
		exif.cache_fills++;
		c = gate_obj;
	}
	return c == gate_obj;
}

/* Gate and Copyright copies when the user's switch is Off. */
static void exif_put_gate(void)
{
	uint32_t slot, obj;

	if (!exif_lookup(EW_GATE, &slot, &obj) || fenykl_rd8(obj))
		return;			/* switch On: the firmware writes Artist anyway */
	if (!exif_cache_ready(obj)) {
		if (!exif.said_gate)
			fenykl_log_warn(&main_exif_log, "Copyright Off, cache %08x: no name in EXIF",
					fenykl_rd32(EXIF_SETTING_CACHE + 4u * EXIF_GATE_SETTING));
		exif.said_gate = true;
		return;
	}
	if (!exif_put(EW_GATE, exif_u(exif_buf.gate)))
		return;
	if (!exif_put(EW_COPYRIGHT, exif_u(exif_buf.empty)))
		exif_take(EW_GATE);	/* both or neither: the user's copyright name stays out */
}

static void exif_install(void)
{
	char t[MAIN_EXIF_TEXT];

	main_exif_text(t);
	exif_fill(exif.cur, t);
	memcpy(exif.text, t, sizeof(t));
	if (!exif_put(EW_ARTIST, exif_u(exif_buf.text[exif.cur]))) {
		uint32_t slot = fbody_prop_slot(EXIF_ARTIST);

		if (!exif.said_wait)
			fenykl_log_warn(&main_exif_log, "Artist entry %08x: %08x %08x, waiting", slot,
					fenykl_rd32(slot - 4u), fenykl_rd32(slot));
		exif.said_wait = true;
		return;
	}
	fenykl_wr8((uint32_t)FENYKL_UNCACHED(exif_buf.gate), 1);
	exif_put_gate();
	exif.installs++;
	fenykl_log_info(&main_exif_log, "Artist \"%s\"%s", exif.text,
			exif.w[EW_GATE].slot ? " (Copyright switch copy On)" : "");
}

/* Checks the words still hold the copies and the copies what was written. */
static bool exif_check(void)
{
	for (unsigned int i = 0; i < EW_N; i++) {
		const struct exif_word *w = &exif.w[i];

		if (!w->slot)
			continue;
		if (w->slot != fbody_prop_slot(exif_props[i].id)) {
			exif_remove();		/* registry moved to the override table: again next tick */
			return false;
		}
		if (fenykl_rd32(w->slot) != w->copy) {
			exif_refuse("a registry word changed");
			return false;
		}
	}
	if (!exif_holds(exif.cur, exif.text) ||
	    (exif.w[EW_GATE].slot && (fenykl_rd8(exif.w[EW_GATE].copy) != 1 || !exif_empty_holds()))) {
		exif_refuse("a write went into a copy");
		return false;
	}
	if (exif.w[EW_GATE].slot) {
		uint32_t at = EXIF_SETTING_CACHE + 4u * EXIF_GATE_SETTING;

		if (exif_ours(fenykl_rd32(at)) && exif_cas(at, fenykl_rd32(at), exif.w[EW_GATE].stock)) {
			exif.cache_repairs++;
			fenykl_log_warn(&main_exif_log, "setting cache held the copy: repaired");
		}
	}
	return true;
}

/* A new text into the other buffer, then one switch of the Artist word. */
static void exif_update(void)
{
	char t[MAIN_EXIF_TEXT];
	unsigned int next = exif.cur ^ 1u;
	uint32_t copy = exif_u(exif_buf.text[next]);

	main_exif_text(t);
	if (!memcmp(t, exif.text, sizeof(t)))
		return;
	exif_fill(next, t);
	if (!exif_cas(exif.w[EW_ARTIST].slot, exif.w[EW_ARTIST].copy, copy)) {
		exif_refuse("the Artist word changed");
		return;
	}
	exif.w[EW_ARTIST].copy = copy;
	exif.cur = next;
	memcpy(exif.text, t, sizeof(t));
	exif.texts++;
	fenykl_log_info(&main_exif_log, "Artist \"%s\"", exif.text);
}

static void main_exif_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_exif_log, "Name in EXIF %s (was %s)", exif_names[main_exif_sel],
			exif_names[old]);
}

void main_exif_start(void)
{
	uint32_t slot = fbody_prop_slot(EXIF_ARTIST), gslot = fbody_prop_slot(EXIF_GATE);

	fenykl_log_info(&main_exif_log, "Artist %08x: %08x %08x", slot, fenykl_rd32(slot - 4u),
			fenykl_rd32(slot));
	fenykl_log_info(&main_exif_log, "switch %08x: %08x %08x", gslot, fenykl_rd32(gslot - 4u),
			fenykl_rd32(gslot));
	fenykl_log_info(&main_exif_log, "setting cache %u: %08x", fenykl_rd8(EXIF_CACHE_ON),
			fenykl_rd32(EXIF_SETTING_CACHE + 4u * EXIF_GATE_SETTING));
}

void main_exif_tick(void)
{
	exif.ticks++;
	if (exif.refused)
		return;
	if (!main_exif_sel || fenykl_gui_menu()) {
		exif_remove();
		return;
	}
	if (exif.w[EW_ARTIST].slot) {
		if (!exif_check() || !exif.w[EW_ARTIST].slot)
			return;
		exif_update();
		if (!exif.refused && !exif.w[EW_GATE].slot) {
			exif_put_gate();	/* the cache may have been filled since */
			if (exif.w[EW_GATE].slot)
				fenykl_log_info(&main_exif_log, "Copyright switch copy On");
		}
		return;
	}
	exif_install();
}

void main_exif_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_exif_log, level);
}

void main_exif_get_stats(struct main_exif_stats *st)
{
	st->installed = exif.w[EW_ARTIST].slot != 0;
	st->gate = exif.w[EW_GATE].slot != 0;
	st->refused = exif.refused;
	st->installs = exif.installs;
	st->removals = exif.removals;
	st->texts = exif.texts;
	st->cache_fills = exif.cache_fills;
	st->cache_repairs = exif.cache_repairs;
	st->foreign = exif.foreign;
}

void main_exif_status(void)
{
	fenykl_log_info(&main_exif_log, "Name in EXIF %s: installed %d switch %d refused %d",
			exif_names[main_exif_sel], exif.w[EW_ARTIST].slot != 0,
			exif.w[EW_GATE].slot != 0, exif.refused);
	fenykl_log_info(&main_exif_log, "  installs %u removals %u texts %u foreign %u",
			exif.installs, exif.removals, exif.texts, exif.foreign);
	fenykl_log_info(&main_exif_log, "  cache fills %u repairs %u", exif.cache_fills,
			exif.cache_repairs);
}
