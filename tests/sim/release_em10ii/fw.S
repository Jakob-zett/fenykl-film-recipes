/* The E-M10 II key injection and task wakeup the release library (sdk/lib/release_em10ii.c) calls,
   as mocks at their real addresses (the jmp trick, as tests/sim/main/look_fw.S): ui_key_inject_level
   appends {code, level} to sim_inj (up to 32 calls, all counted in sim_inj_n) and returns
   sim_inj_ret; OlyTaskWakeup counts in sim_wakes and returns 0. Each returns with the register list
   and frame its callers' CALL uses (firmware.toml). */
	.macro	MOCK name
	.section .fw.\name,"ax"
	jmp	_mock_\name
	.section .mock,"ax"
_mock_\name:
	.endm

/* unsigned ui_key_inject_level(code@D0, level@D1); ret [d2,d3,a2,a3],0x24 */
	MOCK	ui_key_inject_level
	mov	(_sim_inj_n),d2
	cmp	32,d2
	bcc	1f
	mov	d2,d3
	asl	3,d3
	mov	_sim_inj,a0
	add	d3,a0
	mov	d0,(a0)
	mov	d1,(4,a0)
1:	inc	d2
	mov	d2,(_sim_inj_n)
	mov	(_sim_inj_ret),d0
	ret	[d2,d3,a2,a3],0x24

/* int OlyTaskWakeup(id@D0); ret [d2,d3],12 */
	MOCK	OlyTaskWakeup
	mov	(_sim_wakes),d2
	inc	d2
	mov	d2,(_sim_wakes)
	clr	d0
	ret	[d2,d3],12
