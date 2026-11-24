/* Harness for test_main_diag.c: entries that jump into the diag stubs like the firmware's jmp (a1)
   / jmp (a0), and the stock targets (placed at 0x604BA53D / 0x604ACC95 by the test's ldflags) that
   record the registers and stack pointer they arrive with and return to the C caller. Plus the
   interrupt-mask and D-cache mocks main_diag.c uses (as look_fw.S). */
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
	ret	[],0

	MOCK	irq_mask_restore
	ret	[],0

	MOCK	irq_lock
	mov	0x55,d0
	ret	[d2],8

	MOCK	irq_unlock
	ret	[d2],8

	MOCK	dcache_flush_all
	ret	[d2],8

	.section .mock,"ax"
	.global	_sim_enter_chroma
_sim_enter_chroma:
	movm	[d2,d3,a2,a3],(sp)
	mov	sp,a3
	mov	a3,(_sim_sp_in)
	mov	0x11111111,d2
	mov	0x33333333,d3
	mov	0x22222222,a2
	mov	0x44444444,a3
	mov	_main_diag_chroma_stub,a1	/* as the selector's jmp (a1) */
	jmp	(a1)

	.global	_sim_enter_mixer
_sim_enter_mixer:
	movm	[d2,d3,a2,a3],(sp)
	mov	sp,a3
	mov	a3,(_sim_sp_in)
	mov	0x11111111,d2
	mov	0x33333333,d3
	mov	0x22222222,a2
	mov	0x44444444,a3
	mov	_main_diag_mixer_stub,a0	/* as the mixer's jmp (a0) */
	jmp	(a0)

	.macro	TARGET name
	.section .fw.\name,"ax"
	.global	_sim_target_\name
_sim_target_\name:
	mov	a0,(_sim_a0)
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
	.endm

	TARGET	diagchroma
	TARGET	diagmixer
