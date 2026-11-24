/*
 * main: colour grain stubs (E-M10 II v1.4), reached from firmware jump-table entries that
 * main_grain.c repoints while the option "Grain" is on. No firmware code byte is changed. Both run
 * on the core that runs the capture's colour configuration (CPU0 for stills, camera run 2026-11-24)
 * and count their calls per core (u32[4] at the uncached base main_grain.c stores before it repoints
 * any entry, index = core id at the per-core register 0x8050), like main_diag_stub.S.
 *
 *   chroma stub: Grainy Film I/II fixed-chroma selector targets (0x60602554/0x6060255C, stock
 *                0x604BA53D, entered by jmp (a1) from selector 0x604BA4F3). Goes on to the selector's
 *                own "no fixed chroma" return 0x604BA604 (mov 0,a0; retf [d2,d3,a2],16) through a1, as
 *                if the selector had found no entry: the configuration keeps the image's Cb/Cr
 *                instead of writing the neutral YC word 0x00808001 at +76. MDR is untouched (retf).
 *
 *   mixer stub:  grain mixer selector-1 row (0x605F9D28, stock 0x604ACC95, entered by jmp (a0) from
 *                the mixer builder 0x604ACC37). Does what the stock target does (block a2 = context
 *                +8 + 6056, helper 0x604AC945, then the common tail at 0x604AD1AD) with these words
 *                set: source 0 (the image) keeps Cb and Cr (gains 1024, stock 0); source 1 (the
 *                grain texture) stays without Cb/Cr and takes its mode word +108, its Y gain +112 and
 *                the output word +152 from main_grain_mode1/gain/coef (stock 0x2A0000/1024/1024).
 *                Camera run 2026-11-24: +112 = 256 and 512 gave the same grain, pixel for pixel, so
 *                the levels also try +152 and +108. On entry d3 = 1024 (0x604ACC56), a3 = the
 *                builder's context; the stub returns for the builder with its ret [d2,d3,a2,a3],20
 *                and d0 = d1 = 0 as the stock tail does. Only MDR differs from stock (the return
 *                address of the helper call).
 *
 * The block words (olympus-e120-lab GRAIN-COLOR.md, PRESET-GRAIN-BIND.md): +4 mode, +64/+108 0x2A0000,
 * +68 source-0 Y | Cb << 16, +72 source-0 Cr, +112 source-1 Y | Cb << 16, +116 source-1 Cr,
 * +140 output offsets 0/128/128, +148 1, +152 1024 (written by the helper; meaning unknown).
 */
	.section .text.main_grain,"ax"

	.macro	GRAIN_COUNT base
	movm	[d2,a2],(sp)
	mov	(\base),a2
	mov	(0x8050),d2
	asl2	d2
	add	d2,a2
	mov	(a2),d2
	inc	d2
	mov	d2,(a2)
	movm	(sp),[d2,a2]
	.endm

	.global	_main_grain_chroma_stub
_main_grain_chroma_stub:
	GRAIN_COUNT _main_grain_chroma_base
	mov	0x604BA604,a1		/* the selector's own null return */
	jmp	(a1)

	.global	_main_grain_mixer_stub
_main_grain_mixer_stub:
	GRAIN_COUNT _main_grain_mixer_base
	mov	(8,a3),d0		/* 0x604ACC95.. as stock */
	mov	6056,a2
	add	d0,a2
	mov	a2,a0
	call	_main_grain_fw_mixer_init,[d2,d3],8	/* 0x604AC945 (absolute symbol, main_grain.c) */
	mov	0x0EEE2001,d0		/* 0x604ACCA3 */
	mov	d0,(4,a2)		/* 0x604AD1AD.. the common tail */
	mov	0x002A0000,d0
	mov	d0,(64,a2)
	mov	0x04000400,d1
	mov	d1,(68,a2)		/* source 0: Y 1024, Cb 1024 (stock d3: Cb 0) */
	mov	d3,(72,a2)		/* source 0: Cr 1024 (stock 0) */
	mov	(_main_grain_mode1),d1
	mov	d1,(108,a2)		/* source 1: shift/mode word main_grain_mode1 (stock d0 = 0x2A0000) */
	mov	(_main_grain_gain),d1
	mov	d1,(112,a2)		/* source 1: Y main_grain_gain (stock d3 = 1024), Cb 0 */
	mov	(_main_grain_coef),d1
	mov	d1,(152,a2)		/* output section: main_grain_coef (stock 1024, from the helper) */
	clr	d1
	mov	d1,(116,a2)		/* source 1: Cr 0 */
	mov	d1,d0
	ret	[d2,d3,a2,a3],20
