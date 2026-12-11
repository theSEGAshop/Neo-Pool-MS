;
; z80math.s - the fixed-point maths' two hot helpers for the Master System (SDCC, sdcccall(1)).
; Same results as the C in fixed.h, much faster than SDCC's 32-bit library routines.
;
	.module z80math
	.area _CODE

; uint32_t mulu16_z80(uint16_t a /* HL */, uint16_t b /* DE */)  ->  HL:DE = a * b (HL high word)
_mulu16_z80::
	ld	b, h
	ld	c, l			; bc = a
	ld	hl, #0
	ld	a, #16
1$:	add	hl, hl
	rl	e
	rl	d
	jr	nc, 2$
	add	hl, bc
	jr	nc, 2$
	inc	de
2$:	dec	a
	jr	nz, 1$
	ex	de, hl			; HL = high, DE = low
	ret

; uint32_t divu16_z80(uint32_t n /* HL:DE, HL high */, uint16_t d /* stack */)
;   -> (n % d) << 16 | n / d   (HL = remainder, DE = quotient); needs (n >> 16) < d
_divu16_z80::
	push	hl
	ld	hl, #4
	add	hl, sp
	ld	c, (hl)
	inc	hl
	ld	b, (hl)			; bc = d
	pop	hl
	ld	a, #16
1$:	ex	de, hl
	add	hl, hl			; low word << 1
	ex	de, hl
	adc	hl, hl			; high word << 1, plus the bit from the low word
	jr	c, 3$			; 17 bits: certainly >= d
	or	a
	sbc	hl, bc
	jr	nc, 4$
	add	hl, bc			; didn't fit: put it back (quotient bit 0)
	dec	a
	jr	nz, 1$
	jr	9$
3$:	or	a
	sbc	hl, bc
4$:	inc	e			; quotient bit 1
	dec	a
	jr	nz, 1$
9$:	ret				; (the caller removes d: SDCC does for a function returning 32 bits)

; void fx_add_sub4(fx *pos /* HL */, const fx *vel /* DE */)
;   *pos += *vel >> ps_shift, the shift done on the magnitude (so it truncates toward zero, as v / 2^n in C)
	.area	_DATA
_ps_shift::	.ds	1
	.area	_CODE
_fx_add_sub4::
	push	hl			; pos
	ex	de, hl			; hl = vel
	ld	c, (hl)
	inc	hl
	ld	b, (hl)
	inc	hl
	ld	e, (hl)
	inc	hl
	ld	d, (hl)			; v = DE:BC (DE high)
	ld	a, d
	push	af			; the sign
	bit	7, d
	call	nz, neg32
	ld	a, (_ps_shift)
	or	a
	jr	z, 2$
1$:	srl	d
	rr	e
	rr	b
	rr	c
	dec	a
	jr	nz, 1$
2$:	pop	af
	bit	7, a
	call	nz, neg32
	pop	hl			; pos += DE:BC
	ld	a, (hl)
	add	a, c
	ld	(hl), a
	inc	hl
	ld	a, (hl)
	adc	a, b
	ld	(hl), a
	inc	hl
	ld	a, (hl)
	adc	a, e
	ld	(hl), a
	inc	hl
	ld	a, (hl)
	adc	a, d
	ld	(hl), a
	ret
neg32:				; DE:BC = -DE:BC
	xor	a
	sub	c
	ld	c, a
	ld	a, #0
	sbc	a, b
	ld	b, a
	ld	a, #0
	sbc	a, e
	ld	e, a
	ld	a, #0
	sbc	a, d
	ld	d, a
	ret

; uint8_t fx_nz2(const fx *v /* HL */)  ->  A = (v[0] | v[1]) != 0
_fx_nz2::
	ld	a, (hl)
	ld	b, #7
1$:	inc	hl
	or	a, (hl)
	djnz	1$
	ret	z
	ld	a, #1
	ret

; int8_t fx_cmp(const fx *a /* HL */, const fx *b /* DE */)  ->  A = -1, 0, 1 as *a <, ==, > *b (signed)
_fx_cmp::
	inc	hl
	inc	hl
	inc	hl
	inc	de
	inc	de
	inc	de
	ld	a, (de)
	xor	a, #0x80
	ld	c, a
	ld	a, (hl)
	xor	a, #0x80		; top bytes with the sign flipped: compare unsigned
	ld	b, #4
1$:	cp	a, c
	jr	c, 8$
	jr	nz, 9$
	dec	b
	jr	z, 7$
	dec	hl
	dec	de
	ld	a, (de)
	ld	c, a
	ld	a, (hl)
	jr	1$
7$:	xor	a
	ret
8$:	ld	a, #0xFF
	ret
9$:	ld	a, #1
	ret

; fx fx_mul_z80(fx a /* HL:DE */, fx b /* stack */)  ->  HL:DE = floor(a * b / 65536), as fx_mul in fixed.h
;   |a| * |b| from 16x16 products (skipping zero halves), then the sign (rounding the magnitude up when
;   negative and the dropped low 16 bits are not zero, so the result is the floor)
	.area	_DATA
fm_sign:	.ds	1
fm_a:		.ds	4
fm_b:		.ds	4
fm_q:		.ds	4
fm_lo0:		.ds	1
	.area	_CODE
_fx_mul_z80::
	ld	(fm_a), de
	ld	(fm_a+2), hl
	ld	a, h
	ld	(fm_sign), a
	ld	hl, #2
	add	hl, sp
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
	ld	(fm_b), de
	ld	(fm_b+2), hl
	ld	a, (fm_sign)
	xor	a, h
	ld	(fm_sign), a
	; |b|
	bit	7, h
	jr	z, 1$
	ld	b, d
	ld	c, e
	ex	de, hl
	call	neg32
	ld	(fm_b), bc
	ld	(fm_b+2), de
1$:	; |a|
	ld	de, (fm_a)
	ld	hl, (fm_a+2)
	bit	7, h
	jr	z, 2$
	ld	b, d
	ld	c, e
	ex	de, hl
	call	neg32
	ld	(fm_a), bc
	ld	(fm_a+2), de
2$:	; lo = al * bl ; q = lo >> 16
	ld	hl, (fm_a)
	ld	de, (fm_b)
	call	_mulu16_z80			; HL:DE
	ld	a, d
	or	a, e
	ld	(fm_lo0), a			; low 16 bits non-zero?
	ld	(fm_q), hl
	ld	hl, #0
	ld	(fm_q+2), hl
	; bh?
	ld	hl, (fm_b+2)
	ld	a, h
	or	a, l
	jr	z, 3$
	ex	de, hl
	ld	hl, (fm_a)
	call	_mulu16_z80			; al * bh
	call	addq
3$:	; ah?
	ld	hl, (fm_a+2)
	ld	a, h
	or	a, l
	jr	z, 5$
	ld	de, (fm_b)
	call	_mulu16_z80			; ah * bl
	call	addq
	ld	hl, (fm_b+2)
	ld	a, h
	or	a, l
	jr	z, 5$
	ex	de, hl
	ld	hl, (fm_a+2)
	call	_mulu16_z80			; ah * bh: only its low word counts, << 16
	ld	hl, (fm_q+2)
	add	hl, de
	ld	(fm_q+2), hl
5$:	ld	de, (fm_q)
	ld	hl, (fm_q+2)
	ld	a, (fm_sign)
	bit	7, a
	ret	z
	; negative: -(q + (lo0 != 0))
	ld	a, (fm_lo0)
	or	a
	jr	z, 6$
	inc	de
	ld	a, d
	or	a, e
	jr	nz, 6$
	inc	hl
6$:	ld	b, d
	ld	c, e
	ex	de, hl
	call	neg32				; DE:BC = -
	ld	h, d
	ld	l, e
	ld	d, b
	ld	e, c
	ret
addq:				; fm_q += HL:DE
	push	hl
	ld	hl, (fm_q)
	add	hl, de
	ld	(fm_q), hl
	pop	de
	ld	hl, (fm_q+2)
	adc	hl, de
	ld	(fm_q+2), hl
	ret
