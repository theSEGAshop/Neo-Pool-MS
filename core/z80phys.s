;
; z80phys.s - the Master System's version of the busiest parts of physics.c's substep loop (Neo-Pool SMS).
; Each routine does exactly what the C it replaces does (physics.c keeps that C for the PC build), so the
; results are bit for bit the same; tests/run_bench.sh checks them against the Mega Drive's physics.
;
; ball_t (SDCC packs it): x 0, y 4, vx 8, vy 12, rx 16, ry 20, sz 24, state 28; 29 bytes.
; The C side (physics.c) sets ps_balls / ps_ord before calling, and supplies ps_pair (the rest of a pair's
; tests and the collision) for the pairs that get past the cheap checks here.
;
	.module z80phys
	.globl	_ps_balls, _ps_ord, _ps_p, _ps_on, _ps_same, _ps_bp
	.globl	_ps_pair, _fx_add_sub4

B_X	= 0
B_Y	= 4
B_VX	= 8
B_VY	= 12
B_ST	= 28
B_SIZE	= 29

	.area	_DATA
ps_bit:	.ds	2
ps_i:	.ds	1
ps_pp:	.ds	2		; pairs: the p[] entry of bi
ps_qq:	.ds	2		; pairs: the p[] entry of bj
ps_end:	.ds	2		; &p[on]
ps_xih:	.ds	2
ps_yih:	.ds	2
ps_mi:	.ds	1
ps_bi:	.ds	2
ps_k:	.ds	2		; sort: the ball being inserted
ps_a:	.ds	1
ps_top:	.ds	2		; sort: ball with the largest key so far (0 = "off the table": the largest)

	.area	_CODE

; ---------------------------------------------------------------------------------------------------------
; void ps_move(void)
;   for each ball on the table: if moving (vx|vy != 0): x += vx/4, y += vy/4 (toward zero), same &= ~bit.
;   ps_on = number of balls on the table.
_ps_move::
	push	ix
	ld	ix, (_ps_balls)
	xor	a
	ld	(_ps_on), a
	ld	hl, #1
	ld	(ps_bit), hl
	ld	a, #16
	ld	(ps_i), a
1$:	ld	a, B_ST(ix)
	or	a
	jr	nz, 8$				; off the table
	ld	hl, #_ps_on
	inc	(hl)
	; moving?
	ld	a, B_VX+0(ix)
	or	a, B_VX+1(ix)
	or	a, B_VX+2(ix)
	or	a, B_VX+3(ix)
	or	a, B_VY+0(ix)
	or	a, B_VY+1(ix)
	or	a, B_VY+2(ix)
	or	a, B_VY+3(ix)
	jr	z, 8$
	push	ix
	pop	hl				; &x
	push	hl
	ld	de, #B_VX
	add	hl, de
	ex	de, hl				; de = &vx
	pop	hl
	call	_fx_add_sub4
	push	ix
	pop	hl
	ld	de, #B_Y
	add	hl, de				; &y
	push	hl
	ld	de, #(B_VY - B_Y)
	add	hl, de
	ex	de, hl				; &vy
	pop	hl
	call	_fx_add_sub4
	ld	hl, (ps_bit)
	ld	a, l
	cpl
	ld	l, a
	ld	a, h
	cpl
	ld	h, a
	ld	a, (_ps_same)
	and	a, l
	ld	(_ps_same), a
	ld	a, (_ps_same+1)
	and	a, h
	ld	(_ps_same+1), a
8$:	ld	de, #B_SIZE
	add	ix, de
	ld	hl, (ps_bit)
	add	hl, hl
	ld	(ps_bit), hl
	ld	hl, #ps_i
	dec	(hl)
	jr	nz, 1$
	pop	ix
	ret

; ---------------------------------------------------------------------------------------------------------
; ball pointer for id A -> HL (ps_balls + 29 * id)
ball_of:
	ld	l, a
	ld	h, #0
	add	hl, hl
	ld	de, #_ps_bp
	add	hl, de
	ld	a, (hl)
	inc	hl
	ld	h, (hl)
	ld	l, a
	ret

; key compare: CF set when key(ball HL) <= key(ball DE) ("a <= b"), where key = x, or +inf off the table.
; Uses A, BC; keeps HL, DE.
key_le:
	push	hl
	push	de
	ld	bc, #B_ST
	add	hl, bc
	ld	a, (hl)				; a's state
	ex	de, hl
	add	hl, bc
	or	a
	jr	nz, 5$				; a off: a <= b only if b is off too
	ld	a, (hl)
	or	a
	jr	nz, 6$				; b off, a on: a < b
	pop	de
	pop	hl
	; both on: signed compare of the x fields, top byte first
	push	hl
	push	de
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
	xor	a, #0x80
	ld	b, #4
1$:	cp	a, c
	jr	c, 6$				; a < b
	jr	nz, 7$				; a > b
	dec	b
	jr	z, 6$				; equal: a <= b
	dec	hl
	dec	de
	ld	a, (de)
	ld	c, a
	ld	a, (hl)
	jr	1$
5$:	ld	a, (hl)
	or	a
	jr	nz, 6$				; both off: equal keys
7$:	pop	de
	pop	hl
	or	a				; CF = 0: a > b
	ret
6$:	pop	de
	pop	hl
	scf
	ret

; ---------------------------------------------------------------------------------------------------------
; void ps_sort(void)
;   insertion sort of ps_ord[16] by key (stable, as sort_balls), then ps_p[0..on-1] = the balls in that order
_ps_sort::
	ld	hl, (_ps_ord)
	ld	a, (hl)
	call	ball_of
	ld	(ps_top), hl
	ld	a, #1
	ld	(ps_a), a
1$:	ld	hl, (_ps_ord)
	ld	a, (ps_a)
	ld	e, a
	ld	d, #0
	add	hl, de
	ld	a, (hl)				; id = o[a]
	push	af
	call	ball_of
	ld	(ps_k), hl
	ex	de, hl				; de = k
	ld	hl, (ps_top)
	call	key_le				; top <= k ?
	jr	nc, 3$
	pop	af
	ld	hl, (ps_k)
	ld	(ps_top), hl
	jr	8$
3$:	; shift: b = a - 1; do { o[b+1] = o[b]; b--; } while (b >= 0 && key(o[b]) > k); o[b+1] = id
	ld	a, (ps_a)
	dec	a
	ld	b, a				; b
4$:	ld	hl, (_ps_ord)
	ld	e, b
	ld	d, #0
	add	hl, de
	ld	a, (hl)
	inc	hl
	ld	(hl), a				; o[b+1] = o[b]
	dec	b
	bit	7, b
	jr	nz, 6$				; b < 0
	ld	hl, (_ps_ord)
	ld	e, b
	ld	d, #0
	add	hl, de
	ld	a, (hl)				; o[b]
	push	bc
	call	ball_of
	ld	de, (ps_k)
	call	key_le				; key(o[b]) <= k ?
	pop	bc
	jr	nc, 4$				; > k: keep shifting
6$:	ld	hl, (_ps_ord)
	inc	b
	ld	e, b
	ld	d, #0
	add	hl, de
	pop	af
	ld	(hl), a				; o[b+1] = id
8$:	ld	hl, #ps_a
	inc	(hl)
	ld	a, (hl)
	cp	a, #16
	jr	c, 1$
	; ps_p
	ld	a, (_ps_on)
	or	a
	ret	z
	ld	b, a
	ld	hl, (_ps_ord)
	ld	de, #_ps_p
9$:	ld	a, (hl)
	inc	hl
	push	hl
	push	de
	push	bc
	call	ball_of
	pop	bc
	pop	de
	ex	de, hl
	ld	(hl), e
	inc	hl
	ld	(hl), d
	inc	hl
	ex	de, hl
	pop	hl
	djnz	9$
	ret

; ---------------------------------------------------------------------------------------------------------
; is ball HL moving? Z set when vx | vy == 0. Keeps HL.
is_moving:
	push	hl
	ld	de, #B_VX
	add	hl, de
	ld	a, (hl)
	ld	b, #7
1$:	inc	hl
	or	a, (hl)
	djnz	1$
	pop	hl
	ret

; whole units (the high word) of the fx at HL + A -> DE. Keeps HL.
hi_of:
	push	hl
	add	a, #2
	ld	e, a
	ld	d, #0
	add	hl, de
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	pop	hl
	ret

; void ps_pairs(void)
;   pairs_pass's sweep: for each bi in p[] order, each later bj until the x gap is >= BALL_D. The cheap
;   tests are here; ps_pair(bi, bj) does the rest exactly as pairs_pass (including the exact tests for a
;   gap of 6 or 7 whole units) and returns 1 when it called collide_hit (then bi's "moving" and y are
;   looked at again).
;   ps_pair returns 2 for "break" (the exact x test said everything further on is too far).
_ps_pairs::
	ld	a, (_ps_on)
	add	a, a
	ld	e, a
	ld	d, #0
	ld	hl, #_ps_p
	ld	(ps_pp), hl
	add	hl, de
	ld	(ps_end), hl
1$:	ld	hl, (ps_pp)
	ld	de, (ps_end)
	or	a
	sbc	hl, de
	ret	nc				; p == end
	ld	hl, (ps_pp)
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	inc	hl
	ld	(ps_qq), hl			; q = p + 1
	ex	de, hl
	ld	(ps_bi), hl
	ld	a, #B_X
	call	hi_of
	ld	(ps_xih), de
	ld	a, #B_Y
	call	hi_of
	ld	(ps_yih), de
	call	is_moving
	ld	a, #0
	jr	z, 2$
	inc	a
2$:	ld	(ps_mi), a
3$:	ld	hl, (ps_qq)
	ld	de, (ps_end)
	or	a
	sbc	hl, de
	jp	nc, 9$				; q == end
	ld	hl, (ps_qq)
	ld	e, (hl)
	inc	hl
	ld	d, (hl)
	ex	de, hl				; hl = bj
	; gx = HI(bj->x) - xih
	ld	a, #B_X
	call	hi_of
	push	hl
	ld	hl, (ps_xih)
	ex	de, hl
	or	a
	sbc	hl, de				; gx
	bit	7, h
	jr	nz, 4$				; negative: < 6
	ld	a, h
	or	a
	jr	nz, 90$			; >= 256: break
	ld	a, l
	cp	a, #8
	jr	nc, 90$			; >= 8: break
	cp	a, #6
	jr	c, 4$
	pop	hl
	jr	6$				; 6 or 7: the exact test in C
4$:	pop	hl
	; moving check
	ld	a, (ps_mi)
	or	a
	jr	nz, 5$
	call	is_moving
	jr	z, 8$				; both at rest: next q
5$:	; |gy| = |HI(bj->y) - yih|: >= 8 surely too far (next q)
	ld	a, #B_Y
	call	hi_of
	push	hl
	ld	hl, (ps_yih)
	ex	de, hl
	or	a
	sbc	hl, de
	bit	7, h
	jr	z, 51$
	ex	de, hl
	ld	hl, #0
	or	a
	sbc	hl, de				; |gy|
51$:	ld	a, h
	or	a
	jr	nz, 80$
	ld	a, l
	cp	a, #8
	jr	nc, 80$
	pop	hl
6$:	; the rest in C: ps_pair(bi /* HL */, bj /* DE */) -> A: 0 nothing, 1 collided, 2 break
	ex	de, hl
	ld	hl, (ps_bi)
	call	_ps_pair
	cp	a, #2
	jr	z, 9$
	or	a
	jr	z, 8$
	; collided: mi and yih again (x stays as it was)
	ld	hl, (ps_bi)
	ld	a, #B_Y
	call	hi_of
	ld	(ps_yih), de
	call	is_moving
	ld	a, #0
	jr	z, 7$
	inc	a
7$:	ld	(ps_mi), a
	jr	8$
80$:	pop	hl
8$:	ld	hl, (ps_qq)
	inc	hl
	inc	hl
	ld	(ps_qq), hl
	jp	3$
90$:	pop	hl
9$:	ld	hl, (ps_pp)
	inc	hl
	inc	hl
	ld	(ps_pp), hl
	jp	1$

; ---------------------------------------------------------------------------------------------------------
; void ps_edges(void)
;   edges_pass: for each ball on the table whose ps_eok bit is clear: well inside the cushions (whole units
;   x 9..246, y 9..118) -> ok, else ps_edge(i) does the exact work; then the crossed-centre bit: whole units
;   of x <= 123 -> set, >= 125 -> not, 124 -> ps_cross(i) decides exactly.
	.globl	_ps_eok, _ps_ecross, _ps_edge, _ps_cross
_ps_edges::
	push	ix
	ld	ix, (_ps_balls)
	xor	a
	ld	(ps_i), a
	ld	hl, #1
	ld	(ps_bit), hl
1$:	ld	a, B_ST(ix)
	or	a
	jr	nz, 8$
	ld	hl, (ps_bit)
	ld	a, (_ps_eok)
	and	a, l
	jr	nz, 8$
	ld	a, (_ps_eok+1)
	and	a, h
	jr	nz, 8$
	; well inside? x: high word 9..246, y: 9..118
	ld	a, B_X+3(ix)
	or	a
	jr	nz, 5$
	ld	a, B_X+2(ix)
	cp	a, #9
	jr	c, 5$
	cp	a, #247
	jr	nc, 5$
	ld	a, B_Y+3(ix)
	or	a
	jr	nz, 5$
	ld	a, B_Y+2(ix)
	cp	a, #9
	jr	c, 5$
	cp	a, #119
	jr	nc, 5$
	; inside: ok |= bit
	ld	hl, (ps_bit)
	ld	a, (_ps_eok)
	or	a, l
	ld	(_ps_eok), a
	ld	a, (_ps_eok+1)
	or	a, h
	ld	(_ps_eok+1), a
	; crossed centre
	ld	a, B_X+3(ix)
	or	a
	jr	nz, 8$				; (can't be: inside)
	ld	a, B_X+2(ix)
	cp	a, #124
	jr	c, 3$				; <= 123: crossed
	jr	nz, 8$				; >= 125: not
	ld	a, (ps_i)
	push	ix
	call	_ps_cross
	pop	ix
	jr	8$
3$:	ld	hl, (ps_bit)
	ld	a, (_ps_ecross)
	or	a, l
	ld	(_ps_ecross), a
	ld	a, (_ps_ecross+1)
	or	a, h
	ld	(_ps_ecross+1), a
	jr	8$
5$:	ld	a, (ps_i)
	push	ix
	call	_ps_edge
	pop	ix
8$:	ld	de, #B_SIZE
	add	ix, de
	ld	hl, (ps_bit)
	add	hl, hl
	ld	(ps_bit), hl
	ld	hl, #ps_i
	inc	(hl)
	ld	a, (hl)
	cp	a, #16
	jp	c, 1$
	pop	ix
	ret
