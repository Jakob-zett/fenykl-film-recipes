/* The E-M10 II interrupt masking and D-cache flush main_look.c uses (fenykl_irq_save/restore,
   fenykl_dcache_flush), as mocks at the real addresses with the jmp trick: sim_masked counts the
   masks, sim_psw records the restore, sim_flushes counts dcache_flush_all. */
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
	mov	d0,(_sim_psw)
	ret	[],0

/* unsigned irq_lock(level@D0); ret [d2],8 (the callers' frame) */
	MOCK	irq_lock
	mov	0x55,d0
	ret	[d2],8

/* void irq_unlock(cookie@D0); ret [d2],8 */
	MOCK	irq_unlock
	ret	[d2],8

/* void dcache_flush_all(); ret [d2],8 */
	MOCK	dcache_flush_all
	mov	(_sim_flushes),d0
	add	1,d0
	mov	d0,(_sim_flushes)
	ret	[d2],8
