/* The E-M10 II setting and key reads main_startmode.c uses, as mocks at their real addresses (the
   jmp trick, as look_fw.S): setting_set stores the API value of setting 111 in sim_pmode and counts
   in sim_sets (sim_set_id = its id), setting_get returns sim_pmode for 111 (else 0xFFFF),
   ui_key_get_state returns sim_dial for the mode-dial code and 1 otherwise. Each returns with the
   register list and frame its callers' CALL uses (firmware.toml). */
	.macro	MOCK name
	.section .fw.\name,"ax"
	jmp	_mock_\name
	.section .mock,"ax"
_mock_\name:
	.endm

/* unsigned setting_set(id@D0, value@D1); ret [d2,d3,a2],16 */
	MOCK	setting_set
	mov	d0,(_sim_set_id)
	mov	(_sim_sets),a0
	inc	a0
	mov	a0,(_sim_sets)
	cmp	111,d0
	bne	1f
	mov	d1,(_sim_pmode)
1:
	ret	[d2,d3,a2],16

/* unsigned setting_get(id@D0); ret [d2,d3,a2,a3],20 */
	MOCK	setting_get
	cmp	111,d0
	bne	1f
	mov	(_sim_pmode),d0
	ret	[d2,d3,a2,a3],20
1:
	mov	0xFFFF,d0
	ret	[d2,d3,a2,a3],20

/* unsigned ui_key_get_state(code@D0); ret [d2,d3,a2],24 */
	MOCK	ui_key_get_state
	cmp	0x02021901,d0
	bne	1f
	mov	(_sim_dial),d0
	ret	[d2,d3,a2],24
1:
	mov	1,d0
	ret	[d2,d3,a2],24
