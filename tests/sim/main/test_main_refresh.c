/*
 * The E-M10 II option "Auto update" (sdk/projects/main/main_refresh.c) with "Muted look"
 * (main_look.c) on the fake Muted words and tables of test_main_look.c, look_fw.S for the mask and
 * the flush. Checks: the option declaration (Bool, default Off, in the Look group); Off: a changed
 * look waits for the periodic check and the request is only counted; On: the look is in place one
 * tick after the change (words and tone curve), the request is closed; a change into a resting copy
 * stays open tick by tick and closes once the quiet time is over; Stock is put back at once; a
 * request from another module (main_fn.c later) without on_change; switching Off drops an open
 * request. plugin_main sets sim_exit_code to 0 or the number of the first failed check.
 */
#define FENYKL_LOG_COMPILE_LEVEL (-1)
#define LOOK_TONE_FNV 0xF31391C5u	/* sim tone table: min(1023, 4 i) */
#define LOOK_FNV_SRGB 0xFB520E15u
#define LOOK_FNV_ADOBE 0xD4F34CBDu
#include "../../../sdk/projects/main/main_look.c"
#include "../../../sdk/projects/main/main_refresh.c"

#define CHECK(n, cond)					\
	do {						\
		if (!(cond) && !sim_fail)		\
			sim_fail = (n);			\
	} while (0)

uint32_t sim_exit_code = 99;
uint32_t sim_masked, sim_psw, sim_flushes;	/* look_fw.S */
static uint32_t sim_fail;

#define SIM_LO 0x605EEFF0u
#define SIM_HI (0x605EFBC4u + LOOK_TABLE_BYTES)

static uint8_t sim_pat(uint32_t a)
{
	return (uint8_t)(a * 7u + (a >> 8) * 13u + 3u);
}

static void sim_tick(void)
{
	main_look_tick();
}

/* Runs ticks until the next tick is not a periodic check: only a refresh can store then. */
static void sim_off_period(void)
{
	while ((look_st.ticks + 1u) % LOOK_PERIOD == 0 || (look_st.ticks + 2u) % LOOK_PERIOD == 0)
		sim_tick();
}

/* What the settings tab does: the value, then on_change. */
static void sim_set(int r)
{
	int32_t old = main_look_sel;

	main_look_sel = r;
	main_look_apply(&fenykl_cfg_main_look_sel, old);
}

static bool sim_at(int r)
{
	return look_in_place(r);
}

void plugin_main(uint32_t load_base, uint32_t image_size)
{
	const struct fenykl_cfg_opt *o = &fenykl_cfg_main_refresh_auto;

	(void)load_base, (void)image_size;
	CHECK(1, o->type == FENYKL_CFG_BOOL && o->def == 0 && main_refresh_auto == 0);
	CHECK(2, o->group == &main_grp_look && o->label);

	for (uint32_t a = SIM_LO; a < SIM_HI; a++)
		fenykl_wr8(a, sim_pat(a));
	fenykl_wr32(look_tables[0].word, look_tables[0].stock);
	fenykl_wr32(look_tables[1].word, look_tables[1].stock);
	for (unsigned int i = 0; i < 256; i++)
		fenykl_wr16(LOOK_TONE_ADDR + 2u * i, (uint16_t)(4u * i > 1023u ? 1023u : 4u * i));
	main_look_start();
	CHECK(3, look_tone.ready && sim_at(0));

	/* Off: the change waits for the periodic check; the request is only counted */
	sim_off_period();
	sim_set(2);
	sim_tick();
	CHECK(4, !sim_at(2) && fenykl_rd32(look_tables[0].word) == look_tables[0].stock);
	CHECK(5, refresh_st.skipped == 1 && refresh_st.requests == 0 && !refresh_st.open);
	for (unsigned int i = 0; i < LOOK_PERIOD; i++)
		sim_tick();
	CHECK(6, sim_at(2));

	/* On: back to Stock at once, then a recipe at once (words and tone curve) */
	main_refresh_auto = 1;
	sim_off_period();
	sim_set(0);
	sim_tick();
	CHECK(7, sim_at(0) && refresh_st.done == 1 && !refresh_st.open);
	sim_off_period();
	sim_set(3);			/* copy 0 rests (just released): copy 1 */
	sim_tick();
	CHECK(8, sim_at(3) && look_tone.now == look_recipes[3].tone && refresh_st.done == 2);

	/* a change into the copy that has just been released: open until its quiet time is over */
	for (unsigned int i = 0; i < LOOK_QUIET + 1u; i++)
		sim_tick();
	sim_off_period();
	sim_set(4);			/* copy 0 has rested: into it */
	sim_tick();
	CHECK(9, sim_at(4) && refresh_st.done == 3);
	sim_off_period();
	sim_set(5);			/* copy 0 released 2 ticks ago: rests */
	sim_tick();
	CHECK(10, !sim_at(5) && refresh_st.open && refresh_st.waits >= 1);
	for (unsigned int i = 0; i < LOOK_QUIET + 2u && refresh_st.open; i++)
		sim_tick();
	CHECK(11, sim_at(5) && !refresh_st.open && refresh_st.done == 4 && refresh_st.dropped == 0);

	/* a request from another module, the value already set without on_change */
	sim_off_period();
	main_look_sel = 0;
	main_look_refresh();
	sim_tick();
	CHECK(12, sim_at(0) && refresh_st.done == 5);

	/* switched Off while a request waits: dropped, the periodic path stays */
	sim_off_period();
	sim_set(2);
	main_refresh_auto = 0;
	sim_tick();
	CHECK(13, !refresh_st.open && refresh_st.done == 5);
	for (unsigned int i = 0; i < LOOK_QUIET + 2u * LOOK_PERIOD; i++)
		sim_tick();
	CHECK(14, sim_at(2));
	CHECK(15, sim_masked > 0 && sim_flushes > 0);

	sim_exit_code = sim_fail;
}
