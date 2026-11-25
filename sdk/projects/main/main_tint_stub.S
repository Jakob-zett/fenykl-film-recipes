/*
 * main: tint stub (E-M10 II v1.4), the target of two rows main_tint.c adds to the RGB-curve key
 * table 0x60601C44 while the option "Tint" is on. No firmware code byte is changed.
 *
 * The RGB-curve selector 0x604B8098 (entered by call [d2,d3,a2,a3],28 from the colour builder at
 * 0x604B85C9, a2 = request) picks three 256 x u16 curves, one per output, that the builder packs
 * into the per-channel RGB gamma LUT (c0 | c1 << 10 | c2 << 20, config +1060 or +2084). For ART
 * keys 0x01010066..0x02000096 it looks the key up in the table (16 rows of {key - 0x01010065,
 * target}, open addressing from (key - 0x01010065) & 15, an empty row ends at the default
 * 0x604B8320) and jumps to the row's target by jmp (a1). Cross Process I/II and Vintage I/II/III
 * have targets that pick three different curves; Grainy Film has no row and gets one stock gamma
 * curve for all three outputs (default: group 0x60600920, or 0x60600940 when the request's tone
 * byte +1060 is 2, 0x605DEF4E when +1071 is 2).
 *
 * This stub does what the stock Cross Process I target 0x604B818E does, with the plugin's groups
 * instead of 0x606009A0/C0/E0: for each output, space flag 0x604BDD42 (request), mode (request +14),
 * group pointer pick 0x604B8049; out0 -> (4,sp), out1 -> (d3), out2 -> (8,sp); returns 1 with the
 * selector's own ret [d2,d3,a2,a3],28 (as its default does, so the builder still applies the
 * camera's contrast to the curves). main_tint_groups points at two sets (stock 0x60600920 and
 * 0x60600940 stand-ins, 96 bytes apart) of three 32-byte groups (R, G, B; 8 curve pointers each, the
 * layout 0x604B8049 indexes), each curve the stock gamma curve with the look's per-channel tint.
 * With main_tint_groups = 0, or request +1071 = 2, it goes on to the stock default 0x604B8320 with
 * everything as the selector had it. Counts its calls per core like main_grain_stub.S (u32[4] at the
 * uncached main_tint_count_base, index = core id at the per-core register 0x8050).
 * On entry: a0 = the row, a1 = this stub, a2 = request, d2 = key - 0x01010065, d3 = out1 pointer.
 */
	.section .text.main_tint,"ax"

	.global	_main_tint_rgb_stub
_main_tint_rgb_stub:
	movm	[d2,a2],(sp)
	mov	(_main_tint_count_base),a2
	mov	(0x8050),d2
	asl2	d2
	add	d2,a2
	mov	(a2),d2
	inc	d2
	mov	d2,(a2)
	movm	(sp),[d2,a2]

	movbu	(1071,a2),d0
	cmp	2,d0
	beq	.Lstock
	mov	(_main_tint_groups),a3
	cmp	0,a3
	beq	.Lstock
	mov	a2,a0
	call	_main_tint_fw_tone2,[],0	/* 0x604BDD81: d0 = request +1060 == 2 */
	extbu	d0
	cmp	0,d0
	beq	1f
	add	96,a3				/* the 0x60600940 set */
1:
	mov	a2,a0
	call	_main_tint_fw_space,[],0	/* 0x604BDD42: d0 = space flag */
	extbu	d0
	movhu	(14,a2),d1
	mov	a3,a0
	call	_main_tint_fw_pick,[d2,d3],8	/* 0x604B8049: a0 = curve */
	mov	(4,sp),a1
	mov	a0,(a1)				/* out0 (R) */

	mov	a2,a0
	call	_main_tint_fw_space,[],0
	extbu	d0
	movhu	(14,a2),d1
	mov	a3,a0
	add	32,a0
	call	_main_tint_fw_pick,[d2,d3],8
	mov	d3,a1
	mov	a0,(a1)				/* out1 (G) */

	mov	a2,a0
	call	_main_tint_fw_space,[],0
	extbu	d0
	movhu	(14,a2),d1
	mov	a3,a0
	add	64,a0
	call	_main_tint_fw_pick,[d2,d3],8
	mov	(8,sp),a1
	mov	a0,(a1)				/* out2 (B) */

	mov	1,d0
	ret	[d2,d3,a2,a3],28

.Lstock:
	mov	0x604B8320,a1			/* the selector's default, as an empty row */
	jmp	(a1)
