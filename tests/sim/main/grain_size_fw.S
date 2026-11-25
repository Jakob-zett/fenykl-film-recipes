/* Harness for test_main_grain_size.c: the interrupt-mask and D-cache mocks (as grain_fw.S), an entry
   that reaches the kind-3 table entry as the dispatcher 0x6046E9C3 does (calls (a1) with a0 = the
   local {context, 0}), and a fake stock kind-3 entry at 0x6046ED33 that records the registers it
   arrives with and returns to the dispatcher (rets). Placed by the test's ldflags. */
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

/* void sim_enter_kind3(uint32_t local@D0): marked callee-saved registers, then calls through the
   word 0x605D1108 like the dispatcher; records sp at the call. */
	.global	_sim_enter_kind3
_sim_enter_kind3:
	movm	[d2,d3,a2,a3],(sp)
	mov	d0,a0
	mov	0x11111111,d2
	mov	0x33333333,d3
	mov	0x22222222,a2
	mov	0x44444444,a3
	add	-4,sp			/* the slot calls stores its return address in */
	mov	sp,a1
	mov	a1,(_sim_sp_in)
	mov	(0x605D1108),a1
	calls	(a1)
	.global	_sim_after_calls
_sim_after_calls:
	add	4,sp
	movm	(sp),[d2,d3,a2,a3]
	ret	[],0

/* the stock kind-3 entry 0x6046ED33 (the test copies these bytes back over the stock bytes the
   firmware check reads) */
	.section .fw.gsizekind3,"ax"
	.global	_sim_kind3
_sim_kind3:
	mov	a0,(_sim_a0)
	mov	d2,(_sim_d2)
	mov	d3,(_sim_d3)
	mov	a2,(_sim_a2)
	mov	a3,(_sim_a3)
	mov	mdr,d0
	mov	d0,(_sim_mdr)
	mov	sp,a1
	mov	a1,(_sim_sp_out)
	mov	(_sim_hits),d0
	inc	d0
	mov	d0,(_sim_hits)
	rets
	.global	_sim_kind3_end
_sim_kind3_end:
