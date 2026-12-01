/*
 * main: the "Next recipe" action of the Button Function entry (main_fn.c). A press in live view
 * sets a whole film recipe, five options of the Look group at once, through fenykl_cfg_set like
 * the settings tab (menu, log and saved file follow): "Muted look" (main_look.c), "Grain"
 * (main_grain.c), "Grain size" (main_grain_size.c), "Tint" (main_tint.c), "Vignette"
 * (main_vignette.c), in that order (Tint reads Grain, Grain carries the look's tone). The recipe's
 * name is shown for 2 s in the "Next look" name box (act_look.c, act_look_show). Each press is done
 * at once (never busy), so presses in a row step through act_recipes.
 *
 * One mode for all: picture mode ART Grainy Film (I or II), chosen once, in P/A/S/M (the picture
 * mode list holds the ART filters: setting 111 value 12 -> key 0x01010068, olympus-e120-lab
 * e120_lab/MODE-CAPTURE.md) or on the mode dial. Every recipe but "Stock" turns the colour carrier
 * on (Grain None = no grain, Weak/Strong/Heavy = grain), so look, grain, grain size and tint apply
 * there; with picture mode Muted only the look applies. "Stock" puts all five options back (Grain
 * Off: Grainy Film is stock black and white again). olympus-e120-lab e120_lab/FILM-RECIPES.md has
 * the table and the camera steps.
 *
 * The step starts from the recipe that matches the five options now (so a power-on with a saved
 * recipe goes on from it), else from the last recipe this action set, else from the first.
 * Option values are indices into each option's names array; the look indices follow
 * look_recipes.h's LOOK_FUJI_NAMES after Stock and Test, and a recipe whose look name is not at its
 * index (a regenerated header in another order) keeps the current look and logs it.
 */
#include "main.h"
#include "main_look.h"
#include "main_grain.h"
#include "main_grain_size.h"
#include "main_tint.h"
#include "main_vignette.h"
#include "main_roll.h"
#include <body.h>
#include <fenykl.h>

extern const struct fenykl_cfg_opt fenykl_cfg_main_look_sel;
extern const struct fenykl_cfg_opt fenykl_cfg_main_grain_sel;
extern const struct fenykl_cfg_opt fenykl_cfg_main_grain_size_sel;
extern const struct fenykl_cfg_opt fenykl_cfg_main_tint_sel;
extern const struct fenykl_cfg_opt fenykl_cfg_main_vignette_sel;

FENYKL_LOG_MODULE(act_recipe_log, "recipefn", FENYKL_LOG_INFO);

/* "Muted look": look_names in main_look.c = Stock, Test, LOOK_FUJI_NAMES */
enum {
	LK_STOCK, LK_TEST, LK_CLASSIC_CHROME, LK_CLASSIC_NEG, LK_PROVIA, LK_ASTIA, LK_VELVIA,
	LK_PRO_NEG_STD, LK_ETERNA, LK_REALA_ACE, LK_ETERNA_BB, LK_ACROS, LK_ACROS_YE, LK_ACROS_R,
	LK_ACROS_G, LK_MONOCHROME, LK_LEITER, LK_COUNT
};

static const char *const act_recipe_look_names[LK_COUNT] = {
	"Stock", "Test", "ClassicChrome", "ClassicNeg", "Provia", "Astia", "Velvia", "ProNegStd",
	"Eterna", "RealaAce", "EternaBB", "Acros", "AcrosYe", "AcrosR", "AcrosG", "Monochrome", "Leiter",
};

enum { GR_OFF, GR_NONE, GR_WEAK, GR_STRONG, GR_HEAVY };	/* "Grain", main_grain.c */
enum { GS_OFF, GS_X1_5, GS_X2, GS_X3 };			/* "Grain size", main_grain_size.c */
enum { TN_OFF, TN_LOOK };				/* "Tint", main_tint.c ("Test" unused) */
enum { VG_STOCK, VG_OFF, VG_SOFT, VG_STRONG, VG_HEAVY };	/* "Vignette", main_vignette.c */

/* Fuji-style film recipes (own names; the film each is modelled on is in FILM-RECIPES.md). Vignette
   is Stock throughout: Grainy Film never builds its vignette mask, so another level does nothing
   in the film mode (olympus-e120-lab e120_lab/VIGNETTE-GRAINY.md, camera runs 8/9). */
const struct act_recipe act_recipes[] = {
	{ "Stock",        LK_STOCK,          GR_OFF,    GS_OFF,  TN_OFF,  VG_STOCK },
	{ "Kodachrome64", LK_CLASSIC_CHROME, GR_WEAK,   GS_OFF,  TN_LOOK, VG_STOCK },
	{ "Saul Leiter",  LK_LEITER,         GR_WEAK,   GS_X1_5, TN_LOOK, VG_STOCK },
	{ "Portra 400",   LK_CLASSIC_CHROME, GR_STRONG, GS_OFF,  TN_LOOK, VG_STOCK },
	{ "Superia 400",  LK_CLASSIC_NEG,    GR_STRONG, GS_X2,   TN_LOOK, VG_STOCK },
	{ "Portra 160",   LK_PRO_NEG_STD,    GR_WEAK,   GS_X1_5, TN_LOOK, VG_STOCK },
	{ "Velvia 50",    LK_VELVIA,         GR_WEAK,   GS_OFF,  TN_LOOK, VG_STOCK },
	{ "CineStill800", LK_ETERNA,         GR_STRONG, GS_X2,   TN_LOOK, VG_STOCK },
	{ "BleachBypass", LK_ETERNA_BB,      GR_WEAK,   GS_X1_5, TN_LOOK, VG_STOCK },
	{ "Tri-X 400",    LK_ACROS_YE,       GR_STRONG, GS_X2,   TN_OFF,  VG_STOCK },
	{ "Delta 3200",   LK_ACROS_R,        GR_HEAVY,  GS_X3,   TN_OFF,  VG_STOCK },
	{ "Reala 100",    LK_REALA_ACE,      GR_NONE,   GS_OFF,  TN_LOOK, VG_STOCK },
	{ "Acros 100",    LK_ACROS,          GR_NONE,   GS_OFF,  TN_OFF,  VG_STOCK },
};

const unsigned int act_recipe_count = sizeof(act_recipes) / sizeof(act_recipes[0]);

struct act_recipe_state {
	int last;		/* recipe this action set last; -1 = none */
	uint32_t presses, failed, look_kept;
};

static struct act_recipe_state act_recipe_st = { .last = -1 };

static bool act_recipe_streq(const char *a, const char *b)
{
	while (*a && *a == *b)
		a++, b++;
	return *a == *b;
}

/* The recipe whose five values the options hold now, or -1. */
int act_recipe_find(void)
{
	for (unsigned int i = 0; i < act_recipe_count; i++) {
		const struct act_recipe *r = &act_recipes[i];

		if (main_look_sel == r->look && main_grain_sel == r->grain &&
		    main_grain_size_sel == r->grain_size && main_tint_sel == r->tint &&
		    main_vignette_sel == r->vignette)
			return (int)i;
	}
	return -1;
}

/* The recipe after the current one (see the top), wrapping. */
int act_recipe_next(void)
{
	int cur = act_recipe_find();

	if (cur < 0)
		cur = act_recipe_st.last;
	if (cur < 0 || (unsigned int)cur + 1u >= act_recipe_count)
		return 0;
	return cur + 1;
}

/* Whether the look option names r->look the way act_recipe_look_names does. */
static bool act_recipe_look_ok(const struct act_recipe *r)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_look_sel;

	return r->look < LK_COUNT && r->look <= o->max &&
	       act_recipe_streq(o->names[r->look], act_recipe_look_names[r->look]);
}

/* Sets recipe i's five options; the number of options refused. */
int act_recipe_apply(unsigned int i)
{
	const struct act_recipe *r = &act_recipes[i];
	const struct {
		const struct fenykl_cfg_opt *o;
		uint8_t v;
	} set[] = {
		{ &fenykl_cfg_main_look_sel, r->look },
		{ &fenykl_cfg_main_grain_sel, r->grain },
		{ &fenykl_cfg_main_grain_size_sel, r->grain_size },
		{ &fenykl_cfg_main_tint_sel, r->tint },
		{ &fenykl_cfg_main_vignette_sel, r->vignette },
	};
	int bad = 0;

	for (unsigned int k = 0; k < sizeof(set) / sizeof(set[0]); k++) {
		int e;

		if (k == 0 && !act_recipe_look_ok(r)) {
			act_recipe_st.look_kept++;
			fenykl_log_warn(&act_recipe_log, "%s: look %u is not %s, kept", r->name,
					(unsigned int)r->look, act_recipe_look_names[r->look % LK_COUNT]);
			continue;
		}
		e = fenykl_cfg_set(set[k].o, set[k].v);
		if (e) {
			bad++;
			fenykl_log_warn(&act_recipe_log, "%s: %s %d", r->name, set[k].o->label, e);
		}
	}
	act_recipe_st.last = (int)i;
	return bad;
}

static bool act_recipe_claim(void)
{
	return fenykl_gui_live_view();
}

static int act_recipe_start(uint32_t press_us)
{
	int next;
	int bad;

	(void)press_us;
	if (!main_roll_fn_gate())
		return 1;	/* a roll is running: refused, not busy */
	next = act_recipe_next();
	bad = act_recipe_apply((unsigned int)next);
	act_recipe_st.presses++;
	if (bad)
		act_recipe_st.failed++;
	fenykl_log_info(&act_recipe_log, "recipe -> %s: %d refused", act_recipes[next].name, bad);
	act_look_show(act_recipes[next].name);
	return 1;	/* done: not busy */
}

static bool act_recipe_step(void)
{
	return false;
}

static void act_recipe_status(void)
{
	fenykl_log_info(&act_recipe_log, "next recipe: presses %u failed %u look kept %u",
			act_recipe_st.presses, act_recipe_st.failed, act_recipe_st.look_kept);
}

const struct main_fn_act act_recipe = {
	.name = "Next recipe",
	.help = "(Fenykl) Next film recipe",
	.log = &act_recipe_log,
	.claim = act_recipe_claim,
	.start = act_recipe_start,
	.step = act_recipe_step,
	.status = act_recipe_status,
};
