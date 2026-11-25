/* Harness for test_main_tint.c: the interrupt-mask and D-cache mocks (as grain_fw.S), an entry that
   reaches the tint stub as the RGB-curve selector 0x604B8098 does (entered by call
   [d2,d3,a2,a3],28 with a0 = request, a1/d0/d1 = the three output pointers, then jmp (a1) into a
   key-table target), and fakes at the firmware addresses the stub goes to:
     0x604BDD42 space flag: request +48 bit 0 (retf [],0),
     0x604BDD81 tone flag: request +1060 == 2 (retf [],0),
     0x604B8049 pointer pick: a0 = group[2 * (mode & 3) + flag], clobbers d2/d3 (retf [d2,d3],8),
     0x604B8320 the selector's default: counts, d0 = 7, ret [d2,d3,a2,a3],28 as the selector.
   Placed by the test's ldflags. */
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

/* void sim_enter_rgb(uint32_t request@D0): the colour builder's call into the selector, with
   marked callee-saved registers; records d0, d2, d3, a2, a3 and sp after the return. The outputs
   are sim_out[0..2]. */
	.global	_sim_enter_rgb
_sim_enter_rgb:
	movm	[d2,d3,a2,a3],(sp)
	mov	d0,(_sim_req)
	mov	0x11111111,d2
	mov	0x33333333,d3
	mov	0x22222222,a2
	mov	0x44444444,a3
	add	-4,sp			/* the return-address slot a call stores at (sp) */
	mov	sp,a0
	mov	a0,(_sim_sp_in)
	mov	(_sim_req),a0
	mov	_sim_out,a1
	mov	_sim_out,d0
	add	4,d0
	mov	_sim_out,d1
	add	8,d1
	call	_sim_selector,[d2,d3,a2,a3],28
	mov	d0,(_sim_d0)
	mov	d2,(_sim_d2)
	mov	d3,(_sim_d3)
	mov	a2,(_sim_a2)
	mov	a3,(_sim_a3)
	mov	sp,a0
	mov	a0,(_sim_sp_out)
	add	4,sp
	movm	(sp),[d2,d3,a2,a3]
	ret	[],0

/* the selector's start as on the camera (0x604B8098..), then the key-table jump */
_sim_selector:
	mov	a0,a2
	mov	a1,(4,sp)
	mov	d1,(8,sp)
	mov	d0,d3
	mov	3,d2			/* key - 0x01010065 of Grainy Film I */
	mov	0x99999999,a3
	mov	_main_tint_rgb_stub,a1
	jmp	(a1)

	.section .fw.tintspace,"ax"
_sim_fw_space:
	movbu	(48,a0),d0
	and	1,d0
	retf	[],0

	.section .fw.tinttone2,"ax"
_sim_fw_tone2:
	movbu	(1060,a0),d0
	cmp	2,d0
	beq	1f
	clr	d0
	retf	[],0
1:
	mov	1,d0
	retf	[],0

	.section .fw.tintpick,"ax"
_sim_fw_pick:
	mov	d1,d2
	and	3,d2
	asl	3,d2
	add	d2,a0
	and	1,d0
	asl2	d0
	add	d0,a0
	mov	(a0),a0
	mov	0x77777777,d2
	mov	0x88888888,d3
	retf	[d2,d3],8

	.section .fw.tintdefault,"ax"
_sim_fw_default:
	mov	(_sim_default_hits),d0
	inc	d0
	mov	d0,(_sim_default_hits)
	mov	7,d0
	ret	[d2,d3,a2,a3],28
