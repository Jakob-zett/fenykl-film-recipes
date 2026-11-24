/*
 * main: option "Grain diag" (E-M10 II v1.4). Before grain can be built as code hooks in the image
 * pipeline, it must be known which core runs the colour-configuration chain of a Grainy Film
 * capture: fenykl's code hooks are proven on CPU0 only. While the option is on, three jump-table
 * entries are repointed at counting stubs (main_diag_stub.S) that are transparent to the firmware:
 *   0x60602554, 0x6060255C  Grainy Film I/II fixed-chroma selector targets -> chroma stub
 *   0x605F9D28              grain mixer selector-1 target                  -> mixer stub
 * Each entry is changed with one aligned compare-and-store under masked interrupts, only while it
 * holds the stock target, and put back when the option goes off. The counts per core are logged
 * when they change and in the status. Nothing else of the firmware is changed.
 */
#include "main.h"
#include "main_diag.h"
#include <fenykl.h>

FENYKL_LOG_MODULE(main_diag_log, "diag", FENYKL_LOG_INFO);

#define DIAG_PERIOD (1000u / MAIN_TICK_MS)

extern void main_diag_chroma_stub(void);
extern void main_diag_mixer_stub(void);

/* Read by the stubs on any core: written once, before any entry points at a stub. */
uint32_t main_diag_chroma_base;
uint32_t main_diag_mixer_base;

struct diag_counts {
	uint32_t n[4];
} __attribute__((aligned(64)));

static FENYKL_SHARED struct diag_counts diag_chroma, diag_mixer;

struct diag_entry {
	const char *name;
	uint32_t word;		/* jump-table pointer word */
	uint32_t stock;		/* stock target it holds */
	void (*stub)(void);
	bool swapped;
};

static struct diag_entry diag_entries[] = {
	{ "chroma-I", 0x60602554u, 0x604BA53Du, main_diag_chroma_stub, false },
	{ "chroma-II", 0x6060255Cu, 0x604BA53Du, main_diag_chroma_stub, false },
	{ "mixer-1", 0x605F9D28u, 0x604ACC95u, main_diag_mixer_stub, false },
};

#define DIAG_N (sizeof(diag_entries) / sizeof(diag_entries[0]))

static void main_diag_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_BOOL(main_diag_on, "main.diag.grain", "Grain diag", &main_grp_look, 1,
		.on_change = main_diag_apply);

struct diag_state {
	uint32_t ticks;
	uint32_t seen_chroma[3], seen_mixer[3];
	bool ready, warned;
};

static struct diag_state diag_st;

static bool diag_cas(uint32_t word, uint32_t old, uint32_t new)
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

static const volatile uint32_t *diag_counts(const struct diag_counts *c)
{
	return FENYKL_UNCACHED(c->n);
}

static void diag_set(bool on)
{
	for (unsigned int i = 0; i < DIAG_N; i++) {
		struct diag_entry *e = &diag_entries[i];
		uint32_t stub = (uint32_t)e->stub, now = fenykl_rd32(e->word);

		if (on && !e->swapped) {
			if (now != e->stock) {
				if (!diag_st.warned)
					fenykl_log_err(&main_diag_log, "%s: %08x holds %08x, not stock", e->name,
						       e->word, now);
				diag_st.warned = true;
				continue;
			}
			e->swapped = diag_cas(e->word, e->stock, stub);
			fenykl_log_info(&main_diag_log, "%s: %08x -> stub %08x: %d", e->name, e->word,
					stub, e->swapped);
		} else if (!on && e->swapped) {
			if (diag_cas(e->word, stub, e->stock) || fenykl_rd32(e->word) == e->stock)
				e->swapped = false;
			fenykl_log_info(&main_diag_log, "%s: stock target back: %d", e->name, !e->swapped);
		}
	}
}

static void diag_log_counts(const char *what, const struct diag_counts *c, uint32_t *seen,
			    bool force)
{
	const volatile uint32_t *n = diag_counts(c);
	uint32_t a = n[0], b = n[1], d = n[2];

	if (!force && a == seen[0] && b == seen[1] && d == seen[2])
		return;
	seen[0] = a;
	seen[1] = b;
	seen[2] = d;
	fenykl_log_info(&main_diag_log, "%s calls: cpu0 %u cpu1 %u cpu2 %u", what, a, b, d);
}

static void main_diag_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_diag_log, "Grain diag %d (was %d)", main_diag_on, old);
}

void main_diag_start(void)
{
	volatile uint32_t *a = (volatile uint32_t *)diag_counts(&diag_chroma);
	volatile uint32_t *b = (volatile uint32_t *)diag_counts(&diag_mixer);

	for (unsigned int i = 0; i < 4; i++)
		a[i] = b[i] = 0;
	main_diag_chroma_base = (uint32_t)a;
	main_diag_mixer_base = (uint32_t)b;
	fenykl_dcache_flush();
	for (unsigned int i = 0; i < DIAG_N; i++)
		fenykl_log_info(&main_diag_log, "%s: word %08x = %08x (stock %08x)", diag_entries[i].name,
				diag_entries[i].word, fenykl_rd32(diag_entries[i].word),
				diag_entries[i].stock);
	diag_st.ready = true;
}

void main_diag_tick(void)
{
	if (!diag_st.ready)
		return;
	diag_st.ticks++;
	if (diag_st.ticks % DIAG_PERIOD)
		return;
	diag_set(main_diag_on != 0);
	diag_log_counts("chroma", &diag_chroma, diag_st.seen_chroma, false);
	diag_log_counts("mixer", &diag_mixer, diag_st.seen_mixer, false);
}

void main_diag_set_level(unsigned int level)
{
	fenykl_log_set_level(&main_diag_log, level);
}

void main_diag_status(void)
{
	diag_log_counts("chroma", &diag_chroma, diag_st.seen_chroma, true);
	diag_log_counts("mixer", &diag_mixer, diag_st.seen_mixer, true);
}
