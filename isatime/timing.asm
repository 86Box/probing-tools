;
; 86Box		A hypervisor and IBM PC system emulator that specializes in
;		running old operating systems and software designed for IBM
;		PC systems and compatibles from 1981 through fairly recent
;		system designs based on the PCI bus.
;
;		This file is part of the 86Box Probing Tools distribution.
;
;		Timing kernels for the I/O port access timing tool.
;
;		Every kernel times a fixed block of identical, unrolled
;		I/O instructions. Kind 0 is the same code without the I/O
;		instructions, used to measure the overhead to subtract.
;
;		Kinds: 0 = none, 1 = in8, 2 = in16, 3 = in32,
;		       4 = out8, 5 = out16, 6 = out32
;
;
;
; Authors:	RichardG, <richardg867@gmail.com>
;
;		Copyright 2026 RichardG.
;

		.386
_TEXT		segment word public use16 'CODE'
		assume	cs:_TEXT, ds:nothing

		public	_cpu_detect, _cpuid_regs, _pit_read, _pit_read_tsc
		public	_tsc_block, _pit_block

TSC_BLOCK	equ	16		; accesses per TSC sample, keep in sync with isatime.c
PIT_BLOCK	equ	16		; accesses per PIT loop iteration, keep in sync with isatime.c

; Arguments (cdecl, near calls):
;   [bp+4]  kind
;   [bp+6]  port
;   [bp+8]  value to write (dword)
;   [bp+12] near pointer to a dword receiving the last value read or written
;   [bp+14] PIT kernels only: loop iterations

;
; TSC kernel: CPUID, RDTSC, block, CPUID, RDTSC (serialized on both ends,
; as recommended by Intel for timing short sequences without RDTSCP).
;
TSCK		macro	op, a, b
		xor	eax, eax
		cpuid
		rdtsc
		mov	esi, eax
		mov	dx, [bp+6]
		mov	eax, [bp+8]
		rept	TSC_BLOCK
		op	a, b
		endm
		mov	edi, eax
		xor	eax, eax
		cpuid
		rdtsc
		sub	eax, esi
		jmp	tsc_done
		endm

;
; PIT kernel: latch and read channel 0, loop over blocks, latch and read again.
; Only used on CPUs without TSC, which are all in-order, so the loop overhead
; measured by kind 0 can be subtracted as is.
;
PITK		macro	op, a, b, val, last
		local	lp
		mov	al, 0
		out	43h, al
		in	al, 40h
		mov	ah, al
		in	al, 40h
		xchg	al, ah
		mov	si, ax
		mov	dx, [bp+6]
		mov	cx, [bp+14]
		mov	val, [bp+8]
lp:
		rept	PIT_BLOCK
		op	a, b
		endm
		loop	lp
		mov	last, val
		mov	al, 0
		out	43h, al
		in	al, 40h
		mov	ah, al
		in	al, 40h
		xchg	al, ah
		sub	si, ax
		endm

		.8086

;
; uint16_t cpu_detect(void);
; Returns: bits 0-7 = CPU class (0 = 8086/8088/80186, 2 = 286, 3 = 386,
; 4 = 486, otherwise the CPUID family), bit 8 = CPUID, bit 9 = TSC,
; bit 10 = virtual 8086 mode.
;
_cpu_detect	proc	near
		push	bp
		mov	bp, sp
		push	bx
		push	cx
		push	dx
		pushf

		; 8086/8088/80186: FLAGS bits 12-15 are always set.
		pushf
		pop	ax
		mov	cx, ax
		and	ax, 0fffh
		push	ax
		popf
		pushf
		pop	ax
		and	ax, 0f000h
		cmp	ax, 0f000h
		jne	not_8086
		xor	ax, ax
		jmp	cpu_out

not_8086:	; 286: FLAGS bits 12-15 are always clear in real mode.
		or	cx, 0f000h
		push	cx
		popf
		pushf
		pop	ax
		and	ax, 0f000h
		jnz	not_286
		mov	ax, 2
		jmp	cpu_out

not_286:
		.386
		; Virtual 8086 mode check.
		xor	bx, bx
		smsw	ax
		test	al, 1
		jz	not_v86
		mov	bx, 0400h
not_v86:
		; 386: EFLAGS.AC cannot be toggled.
		pushfd
		pop	eax
		mov	ecx, eax
		xor	eax, 40000h
		push	eax
		popfd
		pushfd
		pop	eax
		push	ecx
		popfd
		xor	eax, ecx
		test	eax, 40000h
		jnz	not_386
		mov	ax, 3
		or	ax, bx
		jmp	cpu_out

not_386:	; 486 without CPUID: EFLAGS.ID cannot be toggled.
		mov	eax, ecx
		xor	eax, 200000h
		push	eax
		popfd
		pushfd
		pop	eax
		push	ecx
		popfd
		xor	eax, ecx
		test	eax, 200000h
		jnz	has_cpuid
		mov	ax, 4
		or	ax, bx
		jmp	cpu_out

has_cpuid:
		.586
		push	ebx
		push	ecx
		push	edx
		xor	eax, eax
		cpuid
		or	eax, eax
		jz	cpuid_l0
		mov	eax, 1
		cpuid
		mov	cx, dx			; feature flags 0-15
		shr	ax, 8
		and	ax, 0fh			; family
		or	ah, 01h			; CPUID present
		test	cx, 10h
		jz	cpuid_done
		or	ah, 02h			; TSC present
		jmp	cpuid_done
cpuid_l0:	mov	ax, 0104h		; CPUID without leaf 1
cpuid_done:	pop	edx
		pop	ecx
		pop	ebx
		or	ax, bx
		.8086

cpu_out:	popf
		pop	dx
		pop	cx
		pop	bx
		pop	bp
		ret
_cpu_detect	endp

;
; void cpuid_regs(uint32_t leaf, uint32_t *regs);
; Stores EAX, EBX, ECX, EDX of the given CPUID leaf.
;
		.586
_cpuid_regs	proc	near
		push	bp
		mov	bp, sp
		push	ebx
		push	ecx
		push	edx
		push	si
		mov	eax, [bp+4]
		xor	ecx, ecx
		cpuid
		mov	si, [bp+8]
		mov	[si], eax
		mov	[si+4], ebx
		mov	[si+8], ecx
		mov	[si+12], edx
		pop	si
		pop	edx
		pop	ecx
		pop	ebx
		pop	bp
		ret
_cpuid_regs	endp
		.8086

;
; uint16_t pit_read(void);
; Latches and reads the current count of PIT channel 0.
;
_pit_read	proc	near
		mov	al, 0
		out	43h, al
		in	al, 40h
		mov	ah, al
		in	al, 40h
		xchg	al, ah
		ret
_pit_read	endp

;
; uint16_t pit_read_tsc(uint32_t *tsc);
; Reads the TSC immediately before latching PIT channel 0.
;
		.586
_pit_read_tsc	proc	near
		push	bp
		mov	bp, sp
		push	edx
		push	bx
		rdtsc
		mov	bx, [bp+4]
		mov	[bx], eax
		mov	al, 0
		out	43h, al
		in	al, 40h
		mov	ah, al
		in	al, 40h
		xchg	al, ah
		pop	bx
		pop	edx
		pop	bp
		ret
_pit_read_tsc	endp

;
; uint32_t tsc_block(uint16_t kind, uint16_t port, uint32_t val, uint32_t *last);
; Returns the TSC delta (low 32 bits) for TSC_BLOCK accesses of the given kind.
;
_tsc_block	proc	near
		push	bp
		mov	bp, sp
		push	ebx
		push	esi
		push	edi
		mov	bx, [bp+4]
		shl	bx, 1
		jmp	word ptr cs:tsc_table[bx]

tsc_table	dw	tsc_none, tsc_in8, tsc_in16, tsc_in32
		dw	tsc_out8, tsc_out16, tsc_out32

tsc_none:	xor	eax, eax
		cpuid
		rdtsc
		mov	esi, eax
		mov	dx, [bp+6]
		mov	eax, [bp+8]
		mov	edi, eax
		xor	eax, eax
		cpuid
		rdtsc
		sub	eax, esi
		jmp	tsc_done

tsc_in8:	TSCK	in, al, dx
tsc_in16:	TSCK	in, ax, dx
tsc_in32:	TSCK	in, eax, dx
tsc_out8:	TSCK	out, dx, al
tsc_out16:	TSCK	out, dx, ax
tsc_out32:	TSCK	out, dx, eax

tsc_done:	mov	bx, [bp+12]
		mov	[bx], edi
		mov	edx, eax
		shr	edx, 16
		pop	edi
		pop	esi
		pop	ebx
		pop	bp
		ret
_tsc_block	endp
		.8086

;
; uint16_t pit_block(uint16_t kind, uint16_t port, uint32_t val, uint32_t *last, uint16_t loops);
; Returns the number of PIT channel 0 count units elapsed (modulo 65536) for
; loops * PIT_BLOCK accesses of the given kind. Count units are PIT clocks in
; modes 2 and 4, half PIT clocks in mode 3.
;
_pit_block	proc	near
		push	bp
		mov	bp, sp
		push	bx
		push	si
		push	di
		mov	bx, [bp+4]
		shl	bx, 1
		jmp	word ptr cs:pit_table[bx]

pit_table	dw	pit_none, pit_in8, pit_in16, pit_in32
		dw	pit_out8, pit_out16, pit_out32

pit_none:	mov	al, 0
		out	43h, al
		in	al, 40h
		mov	ah, al
		in	al, 40h
		xchg	al, ah
		mov	si, ax
		mov	dx, [bp+6]
		mov	cx, [bp+14]
		mov	ax, [bp+8]
pit_none_lp:	loop	pit_none_lp
		mov	di, ax
		mov	al, 0
		out	43h, al
		in	al, 40h
		mov	ah, al
		in	al, 40h
		xchg	al, ah
		sub	si, ax
		jmp	pit_done16

pit_in8:	PITK	in, al, dx, ax, di
		jmp	pit_done16
pit_in16:	PITK	in, ax, dx, ax, di
		jmp	pit_done16
pit_out8:	PITK	out, dx, al, ax, di
		jmp	pit_done16
pit_out16:	PITK	out, dx, ax, ax, di
		jmp	pit_done16

		.386
pit_in32:	push	edi
		PITK	in, eax, dx, eax, edi
		jmp	pit_done32
pit_out32:	push	edi
		PITK	out, dx, eax, eax, edi

pit_done32:	mov	bx, [bp+12]
		mov	[bx], edi
		pop	edi
		jmp	pit_out
		.8086

pit_done16:	mov	bx, [bp+12]
		mov	[bx], di
		mov	word ptr [bx+2], 0

pit_out:	mov	ax, si
		pop	di
		pop	si
		pop	bx
		pop	bp
		ret
_pit_block	endp

_TEXT		ends
		end
