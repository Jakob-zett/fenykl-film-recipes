/*
 * main: option "Film roll" (Look group): shoot the camera like a roll of film. Off (default) leaves
 * everything as it is. 12, 24 or 36 puts a roll of that length in the camera:
 *   - a frame counter "12/36" in the live view (second column, under the pre-capture tag), yellow
 *     once the roll is full; frames past the end count on ("37/36"), as a real roll gives one or two
 *     more;
 *   - the recipe is fixed for the roll: once its first frame is taken, the Fn actions "Next look"
 *     and "Next recipe" refuse and show "Film 12/36" instead (the settings tab still changes
 *     anything, as a way out);
 *   - a Fn press on a full roll loads a new one (counter 0) and picks its recipe in the same press.
 * The counter is the option "Roll frame" (0..99), saved with the other options, so the roll
 * survives a power-off; set it to 0 in the settings tab to rewind. A change of "Film roll" in the
 * settings tab starts a new roll.
 *
 * A frame is counted when a PRIM image-pool block that was free is in use at the next tick (body.h
 * fenykl_shot_cond pool_used, the mask main_still.c reads): every still takes one at the shutter
 * and keeps it until the frame is developed (0.5..1.4 s, camera run 5). Several blocks taken in one
 * 50 ms tick count once (long-exposure NR takes three for one frame; a burst is at most one frame
 * per tick even in silent sequential H). Not counted: blocks taken while a screenshot holds block 0
 * (the caller's skip) and anything in movie mode. Known limits, not checked on the camera: a burst
 * whose block is freed and taken again inside one tick is a frame short; pre-capture counts every
 * frame it held, also those it drops.
 *
 * Reads only; writes no firmware word. The options go through fenykl_cfg_set (menu, log, file).
 * The declarations are in this order on purpose: "Film roll" before "Roll frame", so that a file
 * loaded late (card gate closed at init) sets the length first and the frame after it.
 */
#include "main.h"
#include "main_layout.h"
#include "main_roll.h"
#include <body.h>
#include <fenykl.h>

#if MAIN_FN		/* with main_fn.c: the shot capability gives the PRIM mask, the Fn actions */
FENYKL_LOG_MODULE(main_roll_log, "roll", FENYKL_LOG_INFO);

extern const struct fenykl_cfg_group main_grp_look;

static const char *const main_roll_names[] = { "Off", "12", "24", "36" };
static const uint8_t main_roll_lens[] = { 0, 12, 24, 36 };
_Static_assert(sizeof(main_roll_names) / sizeof(main_roll_names[0]) ==
	       sizeof(main_roll_lens) / sizeof(main_roll_lens[0]), "one length per name");

#define ROLL_WIDEST "99/36"	/* the long counter text at its widest */
#define ROLL_TEXT 6u		/* "99/36" and the NUL */

static void main_roll_len_apply(const struct fenykl_cfg_opt *o, int32_t old);

FENYKL_CFG_ENUM(main_roll_len_sel, "main.roll.len", "Film roll", &main_grp_look, 0,
		main_roll_names, .on_change = main_roll_len_apply);
FENYKL_CFG_INT(main_roll_frame, "main.roll.frame", "Roll frame", &main_grp_look, 0, 0,
	       MAIN_ROLL_FRAME_MAX, 1);

extern const struct fenykl_cfg_opt fenykl_cfg_main_roll_frame;

static struct {
	uint32_t prev;			/* the in-use mask at the last tick */
	bool started;			/* the options are loaded: a length change is the user's */
	struct main_roll_stats st;
} roll;

unsigned int main_roll_len(void)
{
	int32_t i = main_roll_len_sel;

	return i >= 0 && (unsigned int)i < sizeof(main_roll_lens) ? main_roll_lens[i] : 0;
}

bool main_roll_full(void)
{
	unsigned int len = main_roll_len();

	return len && main_roll_frame >= (int32_t)len;
}

bool main_roll_locked(void)
{
	unsigned int len = main_roll_len();

	return len && main_roll_frame > 0 && main_roll_frame < (int32_t)len;
}

static unsigned int roll_dec(char *buf, unsigned int v)
{
	unsigned int n = 0;

	if (v >= 10)
		buf[n++] = (char)('0' + v / 10 % 10);
	buf[n++] = (char)('0' + v % 10);
	return n;
}

void main_roll_text(char *buf, unsigned int frame, unsigned int len, bool shrt)
{
	unsigned int n;

	if (frame > MAIN_ROLL_FRAME_MAX)
		frame = MAIN_ROLL_FRAME_MAX;
	if (len > MAIN_ROLL_FRAME_MAX)
		len = MAIN_ROLL_FRAME_MAX;
	n = roll_dec(buf, frame);
	if (!shrt) {
		buf[n++] = '/';
		n += roll_dec(buf + n, len);
	}
	buf[n] = 0;
}

/* A new roll: the counter back to 0. */
static void roll_rewind(void)
{
	int e = fenykl_cfg_set(&fenykl_cfg_main_roll_frame, 0);

	if (e)
		fenykl_log_warn(&main_roll_log, "Roll frame 0: %d", e);
}

static void main_roll_len_apply(const struct fenykl_cfg_opt *o, int32_t old)
{
	(void)o;
	fenykl_log_info(&main_roll_log, "Film roll %s (was %s)", main_roll_names[main_roll_len_sel],
			main_roll_names[old]);
	if (!roll.started)
		return;		/* the file being loaded: its "Roll frame" follows */
	roll.st.resets++;
	roll_rewind();
}

bool main_roll_fn_gate(void)
{
	unsigned int len = main_roll_len();
	char text[FENYKL_HUD_TEXT_MAX + 1] = "Film ";

	if (!len || main_roll_frame <= 0)
		return true;
	if (main_roll_full()) {
		roll.st.rolls++;
		fenykl_log_info(&main_roll_log, "full at %d/%u: new roll", main_roll_frame, len);
		roll_rewind();
		return true;
	}
	roll.st.locked++;
	main_roll_text(text + 5, (unsigned int)main_roll_frame, len, false);
	fenykl_log_info(&main_roll_log, "Fn refused: roll at %d/%u", main_roll_frame, len);
	act_look_msg(text);
	return false;
}

int main_roll_step(uint32_t used, bool skip)
{
	uint32_t fresh = used & ~roll.prev;

	roll.prev = used;
	if (!fresh)
		return 0;
	if (skip) {
		roll.st.skipped++;
		return 0;
	}
	return 1;
}

void main_roll_start(void)
{
	roll.started = true;
	if (main_roll_len())
		fenykl_log_info(&main_roll_log, "roll of %u in, at frame %d", main_roll_len(),
				main_roll_frame);
}

void main_roll_tick(bool skip)
{
	struct fenykl_shot_cond c;
	unsigned int len = main_roll_len();
	int32_t v;
	int e;

	fenykl_shot_cond(&c);
	if (!main_roll_step(c.pool_used, skip || c.movie) || !len)
		return;
	roll.st.frames++;
	v = main_roll_frame < MAIN_ROLL_FRAME_MAX ? main_roll_frame + 1 : MAIN_ROLL_FRAME_MAX;
	e = fenykl_cfg_set(&fenykl_cfg_main_roll_frame, v);
	if (e) {
		fenykl_log_warn(&main_roll_log, "Roll frame %d: %d", v, e);
		return;
	}
	fenykl_log_info(&main_roll_log, "frame %d/%u (mask %08x)%s", v, len, c.pool_used,
			v == (int32_t)len ? ": roll full" : "");
}

void main_roll_get_stats(struct main_roll_stats *st)
{
	*st = roll.st;
}

/* --- the frame counter, a HUD feature ---------------------------------------------------------- */

static const uint8_t roll_inks[][3] = { FENYKL_HUD_WHITE, FENYKL_HUD_YELLOW };

static struct {
	struct fenykl_hud_elem elem;
	char drawn[ROLL_TEXT];		/* the text shown, "" while hidden */
	bool full;			/* drawn in yellow */
	bool shrt;			/* the long text does not fit: frame number only */
	uint32_t refused;
} roll_hud = {
	.elem = {
		.x = MAIN_LAYOUT_ROLL_X,
		.y = MAIN_LAYOUT_ROLL_Y,
		.w = MAIN_LAYOUT_ROLL_W,
		.h = FENYKL_HUD_LV_LINE_H,
		.bg = MAIN_LAYOUT_BG,
		.align = MAIN_LAYOUT_ALIGN,
		.style = MAIN_LAYOUT_STYLE,
		.ink = FENYKL_HUD_WHITE,
	},
};

static int feat_roll_start(void)
{
	int w = fenykl_hud_text_width(MAIN_LAYOUT_STYLE, ROLL_WIDEST);
	int r;

	if (w < 0) {
		fenykl_log_err(&main_roll_log, "text width %d: no usable font", w);
		return w;
	}
	roll_hud.shrt = w + FENYKL_HUD_LV_MARGIN > roll_hud.elem.w;
	if (roll_hud.shrt)
		fenykl_log_warn(&main_roll_log, "%d px counter does not fit %d px: frame only", w,
				roll_hud.elem.w);
	r = fenykl_hud_add(&roll_hud.elem);
	if (r)
		fenykl_log_err(&main_roll_log, "hud add %d", r);
	return r;
}

static void roll_hud_hide(void)
{
	if (roll_hud.drawn[0])
		fenykl_hud_hide(&roll_hud.elem);
	memset(roll_hud.drawn, 0, sizeof(roll_hud.drawn));
}

static void feat_roll_tick(void)
{
	unsigned int len = main_roll_len();
	char text[ROLL_TEXT] = { 0 };
	bool full = main_roll_full();
	int r;

	if (!len) {
		roll_hud_hide();
		return;
	}
	main_roll_text(text, (unsigned int)main_roll_frame, len, roll_hud.shrt);
	if (full == roll_hud.full && !memcmp(text, roll_hud.drawn, sizeof(text)))
		return;
	for (unsigned int i = 0; i < 3; i++)
		roll_hud.elem.ink[i] = roll_inks[full][i];
	r = fenykl_hud_text(&roll_hud.elem, text);
	if (r) {
		/* retried every tick: log the first only */
		if (roll_hud.refused++ == 0)
			fenykl_log_warn(&main_roll_log, "counter not drawn: %d", r);
		return;
	}
	memcpy(roll_hud.drawn, text, sizeof(text));
	roll_hud.full = full;
}

static void feat_roll_stop(void)
{
	roll_hud_hide();
}

static void feat_roll_status(void)
{
	const struct main_roll_stats *st = &roll.st;

	fenykl_log_info(&main_roll_log, "Film roll %s at %d: frames %u skipped %u",
			main_roll_names[main_roll_len_sel], main_roll_frame, st->frames, st->skipped);
	fenykl_log_info(&main_roll_log, "  new rolls %u (Fn) %u (option), Fn refused %u", st->rolls,
			st->resets, st->locked);
	if (roll_hud.refused)
		fenykl_log_warn(&main_roll_log, "  counter refused %u", roll_hud.refused);
}

const struct main_feat feat_roll = {
	.name = "roll",
	.log = &main_roll_log,
	.period = MAIN_SLOW,
	.start = feat_roll_start,
	.tick = feat_roll_tick,
	.stop = feat_roll_stop,
	.status = feat_roll_status,
};
#endif
