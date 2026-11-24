/*
 * main: grain diagnosis stubs (E-M10 II v1.4). Each stub is reached from a firmware jump table
 * entry the plugin repoints (main_diag.c) instead of the stock mid-function target, counts the call
 * for the executing core and jumps on to the stock target with every register, the stack and the
 * frame as they were, MDR included: the firmware jumps through a1 (selector) or a0 (mixer), which
 * therefore holds the target on entry, so the stub loads the stock target into the same register
 * and jumps through it (only the flags change; both stock targets set their flags before reading
 * them: 0x604BA53D starts mov a0,d3 / and, 0x604ACC95 starts mov (8,a3),d0).
 *
 *   chroma stub: Grainy Film I/II fixed-chroma selector targets (table 0x60602550/0x60602558,
 *                 pointer at +4), stock target 0x604BA53D (selector 0x604BA4F3, jmp (a1));
 *   mixer stub:   grain mixer selector-1 row (0x605F9D24, pointer at +4), stock target
 *                 0x604ACC95 (mixer builder, jmp (a0)).
 *
 * The counters are u32[3] (core id 0..2 at the per-core register 0x8050), written through the
 * uncached base the C side stores in main_diag_*_base before it repoints any entry.
 */
	.section .text.main_diag,"ax"

	.global	_main_diag_chroma_stub
_main_diag_chroma_stub:
	movm	[d2,a2],(sp)
	mov	(_main_diag_chroma_base),a2
	mov	(0x8050),d2
	asl2	d2
	add	d2,a2
	mov	(a2),d2
	inc	d2
	mov	d2,(a2)
	movm	(sp),[d2,a2]
	mov	0x604BA53D,a1		/* as the selector's mov (4,a1),a1; jmp (a1) leaves it: a1 = the stock target */
	jmp	(a1)

	.global	_main_diag_mixer_stub
_main_diag_mixer_stub:
	movm	[d2,a2],(sp)
	mov	(_main_diag_mixer_base),a2
	mov	(0x8050),d2
	asl2	d2
	add	d2,a2
	mov	(a2),d2
	inc	d2
	mov	d2,(a2)
	movm	(sp),[d2,a2]
	mov	0x604ACC95,a0		/* as the mixer's mov (4,a0),a0; jmp (a0) leaves it: a0 = the stock target */
	jmp	(a0)
