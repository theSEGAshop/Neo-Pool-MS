;
; smslink.s - one transaction with the Neo-Pool-MD adapter on controller port 2 (Neo-Pool SMS, bank 0).
; The lines and the steps are in adapter/npsm_proto.h (the Master System Media Centre's link).
;
; I/O control port 0x3F: bit 7 port B TH level, bit 6 port B TR level, bit 3 / bit 2 their direction (0 = output);
; port A's lines stay inputs (bits 0, 1 set; their levels bits 4, 5 set). Port B's D0-D1 are port 0xDC bits 6-7,
; D2-D3 port 0xDD bits 0-1.
;
; uint8_t sl_xfer(const uint8_t *cmd /* HL, 8 bytes */, uint8_t *ans /* DE, up to 32 bytes */)
;   -> A = answer bytes read (a multiple of 4), 0 if the adapter didn't answer (no adapter, or it isn't in our mode)
; void sl_release(void)   every line of port 2 back to an input
;
	.module smslink
	.area	_CODE

IOC	= 0x3F
BASE	= 0x33			; port A inputs; port B TR and TH outputs
TRH	= 0x40
THH	= 0x80

	.area	_DATA
sl_words:	.ds	1
sl_left:	.ds	1
	.area	_CODE

; a short wait after each TR edge, for D0-D3 to settle through the level shifter and the cable (~9 us)
settle:
	ld	b, #6
1$:	djnz	1$
	ret

; reads port B's D0-D3 into A (low nibble); uses C
.macro NIB
	in	a, (0xDC)
	rlca
	rlca
	and	a, #3
	ld	c, a
	in	a, (0xDD)
	add	a, a
	add	a, a
	and	a, #0x0C
	or	a, c
.endm

_sl_release::
	ld	a, #0xFF
	out	(IOC), a
	ret

_sl_xfer::
	push	de			; ans
	; idle: TR high, TH high
	ld	a, #(BASE | TRH | THH)
	out	(IOC), a
	call	settle
	; 1. the command: 64 bits, highest bit first, TH set while TR is high, then a TR low pulse
	ld	c, #8
1$:	ld	d, (hl)
	inc	hl
	ld	e, #8
2$:	ld	a, #(BASE | TRH)
	sla	d
	jr	nc, 3$
	or	a, #THH
3$:	out	(IOC), a		; TH = the bit, TR high
	and	a, #~TRH
	out	(IOC), a		; TR low: the adapter samples TH
	nop
	nop
	or	a, #TRH
	out	(IOC), a		; TR high
	dec	e
	jr	nz, 2$
	dec	c
	jr	nz, 1$
	; 2. turnaround: TR low, then wait for D0-D3 to read 0xD (the answer's first nibble)
	ld	a, #(BASE | THH)
	out	(IOC), a
	ld	hl, #1500		; about 15 ms
4$:	NIB
	cp	a, #0x0D
	jr	z, 5$
	dec	hl
	ld	a, h
	or	a, l
	jr	nz, 4$
	pop	de
	jp	90$			; no answer
5$:	pop	hl			; hl = ans
	; 3. the stream: the first word (the header), then as many as it says
	ld	a, #1
	ld	(sl_words), a
	xor	a
	ld	(sl_left), a		; bytes read
	ld	d, #0xD0		; the first nibble, already here, as a high nibble
	ld	e, #0			; TR is low now (0), high (1)
	jr	7$
6$:	; next byte: high nibble
	call	toggle
	call	settle
	NIB
	rlca
	rlca
	rlca
	rlca
	ld	d, a
7$:	call	toggle
	call	settle
	NIB
	or	a, d
	ld	(hl), a
	inc	hl
	ld	a, (sl_left)
	inc	a
	ld	(sl_left), a
	cp	a, #4
	jr	nz, 8$
	; the header is in: how many words in all?  4 + (n ? n + 1 : 0), rounded up to 4
	push	hl
	dec	hl
	dec	hl			; hl -> [2] n
	ld	a, (hl)
	cp	a, #25
	jr	c, 71$
	pop	hl
	jr	89$			; nonsense: end it here
71$:	or	a
	jr	z, 72$
	add	a, #(4 + 1 + 3)
	jr	73$
72$:	ld	a, #(4 + 3)
73$:	srl	a
	srl	a
	ld	(sl_words), a
	pop	hl
8$:	; more bytes?
	ld	a, (sl_words)
	add	a, a
	add	a, a
	ld	c, a
	ld	a, (sl_left)
	cp	a, c
	jr	c, 6$
89$:	; 4. the end: one more falling edge (TR is high after an odd nibble), then TR high
	ld	a, #(BASE | THH)
	out	(IOC), a
	call	settle
	ld	a, #(BASE | TRH | THH)
	out	(IOC), a
	ld	a, (sl_left)
	ret
90$:	ld	a, #(BASE | TRH | THH)
	out	(IOC), a
	xor	a
	ret

toggle:				; TR to the other level (E holds it); TH stays high
	ld	a, e
	xor	a, #1
	ld	e, a
	ld	a, #(BASE | THH)
	jr	z, 1$
	or	a, #TRH
1$:	out	(IOC), a
	ret
