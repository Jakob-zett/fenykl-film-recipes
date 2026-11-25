/*
 * main: grain size stub (E-M10 II v1.4), reached from the kind-3 entry of the image-request kind
 * table 0x605D10FC (word 0x605D1108, stock 0x6046ED33), which main_grain_size.c repoints while the
 * option "Grain size" is not Off. No firmware code byte is changed.
 *
 * The dispatcher 0x6046E9C3 calls the table entry by calls (a1) with a0 = a local {context, 0}; the
 * context holds the request at +4. Every kind-3 request (all cores, also live view) passes here, so
 * the stub only acts on the grain texture preparation: stage 0xF002 (set only by the texture builder
 * 0x6049CE75, at 0x6049D012), source format 0x0304 (the stored 1536 x 1536 texture, 8 bit),
 * destination format 0x03A2 and a 1:1 job (source size == destination size, as stock). There it
 * makes the source rectangle smaller by the factor main_grain_size_q / 4096 (source pixels per
 * output pixel): width and height (+12/+14 of the source descriptor at request +20), the resize
 * input size (+16/+18) and their halves (+24/+26, as the builder writes them). The firmware's own
 * configuration then switches on its resizer (olympus-e120-lab e120_lab/GRAIN-SIZE.md: registers
 * 0x9E000C98..0x9E000CF0, step 4096 * (in - 1) / (out - 1)) and scales the texture up to the same
 * destination: the prepared grain gets coarser, the destination buffer, its cache entry and the
 * mixer stay as they are.
 *
 * Registers: a0 and every callee-saved register reach 0x6046ED33 as the dispatcher passed them;
 * d0, d1 and a1 are scratch (the handler sets them before reading them). MDR is saved around mul.
 * Counts its changes per core (u32[4] at main_grain_size_base, index = core id at 0x8050) and keeps
 * the last destination width | height << 16 at main_grain_size_last.
 */
	.section .text.main_grain_size,"ax"

	.global	_main_grain_size_stub
_main_grain_size_stub:
	movm	[d2,d3,a2,a3],(sp)
	mov	(a0),a2			/* the processing context */
	mov	(4,a2),a2		/* its request */
	movhu	(12,a2),d0		/* stage */
	cmp	0xF002,d0
	bne	.Lstock
	movhu	(28,a2),d0		/* source format (request +20 +8) */
	cmp	0x0304,d0
	bne	.Lstock
	movhu	(284,a2),d0		/* destination format (request +276 +8) */
	cmp	0x03A2,d0
	bne	.Lstock
	movhu	(288,a2),d0		/* destination width (+276 +12) */
	movhu	(36,a2),d1		/* source resize-input width (+20 +16) */
	cmp	d0,d1
	bne	.Lstock			/* not the stock 1:1 job: leave it */
	movhu	(290,a2),d0		/* destination height (+276 +14) */
	movhu	(38,a2),d1		/* source resize-input height (+20 +18) */
	cmp	d0,d1
	bne	.Lstock
	mov	(_main_grain_size_q),d2
	cmp	4096,d2
	bcc	.Lstock			/* q >= 4096: 1:1 */
	cmp	1024,d2
	bcs	.Lstock			/* q < 1024: more than 4x, refused */
	mov	mdr,d3
	movhu	(288,a2),d0
	mul	d2,d0
	lsr	12,d0			/* source width = destination width * q / 4096 */
	movhu	(290,a2),d1
	mul	d2,d1
	lsr	12,d1			/* source height */
	mov	d3,mdr
	movhu	d0,(32,a2)		/* source width (+12) */
	movhu	d1,(34,a2)		/* source height (+14) */
	movhu	d0,(36,a2)		/* resize-input width (+16) */
	movhu	d1,(38,a2)		/* resize-input height (+18) */
	lsr	1,d0
	lsr	1,d1
	movhu	d0,(44,a2)		/* half width (+24) */
	movhu	d1,(46,a2)		/* half height (+26) */
	movhu	(290,a2),d0		/* destination width | height << 16 */
	asl	16,d0
	movhu	(288,a2),d1
	or	d1,d0
	mov	d0,(_main_grain_size_last)
	mov	(_main_grain_size_base),a2
	mov	(0x8050),d2		/* core id */
	asl2	d2
	add	d2,a2
	mov	(a2),d2
	inc	d2
	mov	d2,(a2)
.Lstock:
	movm	(sp),[d2,d3,a2,a3]
	mov	0x6046ED33,a1		/* the stock kind-3 entry */
	jmp	(a1)
