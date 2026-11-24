/* Harness for test_main_grain.c: the interrupt-mask and D-cache mocks (as look_fw.S), entries that
   reach the grain stubs like the firmware does, and fakes at the firmware addresses the stubs go to:
   the selector's null return 0x604BA604 (records the registers it arrives with and returns to the C
   caller) and the mixer helper 0x604AC945 (marks the block and returns as the stock helper does,
   ret [d2,d3],8). Placed by the test's ldflags. */
	.macro	MOCK name
	.section .fw.\name,"ax"
	jmp	_mock_\name
	.section .mock,"ax"
_mock_\name:
	.endm

	MOCK	psw_get
	mov	0x00000700,d0
	ret	[],0

	MOCK	irq_disable_all
	mov	(_sim_masked),d0
	add	1,d0
	mov	d0,(_sim_masked)
	ret	[],0

	MOCK	irq_mask_restore
	ret	[],0

	MOCK	irq_lock
	mov	0x55,d0
	ret	[d2],8

	MOCK	irq_unlock
	ret	[d2],8

	MOCK	dcache_flush_all
	mov	(_sim_flushes),d0
	add	1,d0
	mov	d0,(_sim_flushes)
	ret	[d2],8

	.section .mock,"ax"

/* void sim_enter_chroma(void): as the fixed-chroma selector's jmp (a1) into a table target, with
   marked callee-saved registers; the fake null return comes back to the C caller. */
	.global	_sim_enter_chroma
_sim_enter_chroma:
	movm	[d2,d3,a2,a3],(sp)
	mov	sp,a3
	mov	a3,(_sim_sp_in)
	mov	0x11111111,d2
	mov	0x33333333,d3
	mov	0x22222222,a2
	mov	0x44444444,a3
	mov	_main_grain_chroma_stub,a1
	jmp	(a1)

/* void sim_enter_mixer(uint32_t context@D0): as the mixer builder 0x604ACC37, entered by
   call [d2,d3,a2,a3],20, with d3 = 1024 and a3 = context, jumping into the selector-1 target by
   jmp (a0); the stub's ret [d2,d3,a2,a3],20 comes back here. Records d0, d1, d2, d3, a2, a3 and sp
   after the return. */
	.global	_sim_enter_mixer
_sim_enter_mixer:
	movm	[d2,d3,a2,a3],(sp)
	mov	d0,a1
	mov	0x11111111,d2
	mov	0x33333333,d3
	mov	0x22222222,a2
	mov	0x44444444,a3
	add	-4,sp			/* the return-address slot a call stores at (sp) */
	mov	sp,a0
	mov	a0,(_sim_sp_in)
	call	_sim_builder,[d2,d3,a2,a3],20
	mov	d0,(_sim_d0)
	mov	d1,(_sim_d1)
	mov	d2,(_sim_d2)
	mov	d3,(_sim_d3)
	mov	a2,(_sim_a2)
	mov	a3,(_sim_a3)
	mov	sp,a0
	mov	a0,(_sim_sp_out)
	add	4,sp
	movm	(sp),[d2,d3,a2,a3]
	ret	[],0

/* the builder's frame: 16 bytes of saved registers and the slot the stub's call to the helper
   stores its return address in, as 0x604ACC37's own [d2,d3,a2,a3],20 */
_sim_builder:
	mov	a1,a3
	mov	1024,d3
	mov	0x5555,d0
	mov	d0,d1
	mov	_main_grain_mixer_stub,a0
	jmp	(a0)

/* the fixed-chroma selector's null return (mov 0,a0; retf [d2,d3,a2],16 on the camera) */
	.section .fw.grainnull,"ax"
	.global	_sim_target_null
_sim_target_null:
	mov	a1,(_sim_a1)
	mov	d2,(_sim_d2)
	mov	d3,(_sim_d3)
	mov	a2,(_sim_a2)
	mov	a3,(_sim_a3)
	mov	sp,a3
	mov	a3,(_sim_sp_out)
	mov	(_sim_hits),d2
	inc	d2
	mov	d2,(_sim_hits)
	movm	(sp),[d2,d3,a2,a3]
	ret	[],0

/* the mixer helper 0x604AC945 (called with a0 = block by call [d2,d3],8): marks +56, clobbers d2 and
   d3 as the stock helper does, counts */
	.section .fw.grainhelper,"ax"
	.global	_sim_helper
_sim_helper:
	mov	a0,(_sim_helper_a0)
	mov	0x00FF8000,d2
	mov	d2,(56,a0)
	mov	0x007F00FF,d3
	mov	(_sim_helper_hits),d0
	inc	d0
	mov	d0,(_sim_helper_hits)
	ret	[d2,d3],8
