/*
 * 86Box	A hypervisor and IBM PC system emulator that specializes in
 *		running old operating systems and software designed for IBM
 *		PC systems and compatibles from 1981 through fairly recent
 *		system designs based on the PCI bus.
 *
 *		This file is part of the 86Box Probing Tools distribution.
 *
 *		Real mode loader for the combined DOS and Windows executable.
 *
 *		Both Windows and PMODE/W look for their respective executable
 *		through the file offset at 3Ch in the MZ header. That offset
 *		points to the Windows executable, so this loader hooks INT 21h
 *		to have PMODE/W read the DOS executable's offset instead.
 *
 *		combine.py places this after the PMODE/W image, as PMODE/W
 *		must be loaded right after the PSP, and fills in the variables.
 *
 *
 *
 * Authors:	RichardG, <richardg867@gmail.com>
 *
 *		Copyright 2026 RichardG.
 */
	.code16
	.intel_syntax noprefix
	.text

	/* Size of this loader in paragraphs. */
	.equ	LOADER_PARAS, 24

_start:
	jmp	short init

	/* Variables filled in by combine.py. */
	.org	4
	.equ	le_offset, . - _start		/* file offset of the DOS (LE) header */
	.long	0
	.equ	pe_offset, . - _start		/* file offset of the Windows (PE) header */
	.long	0
	.equ	entry, . - _start		/* PMODE/W entry point */
	.word	0
	.word	0				/* (segment filled in below) */

	.equ	old_int21, . - _start
	.long	0
	.equ	old_terminate, . - _start
	.long	0

init:
	/* Registers must be preserved for PMODE/W. */
	push	ax
	push	bx
	push	cx
	push	dx
	push	si
	push	di
	push	ds
	push	es

	/* Shrink our memory block to make room for a new block at the top of memory. */
	mov	bx, es:[2]
	mov	ax, es
	sub	bx, ax
	sub	bx, LOADER_PARAS + 1
	mov	ah, 0x4a
	int	0x21
	jc	fail
	mov	bx, LOADER_PARAS
	mov	ah, 0x48
	int	0x21
	jc	fail

	/* Set PMODE/W's entry point and new top of memory. */
	mov	bx, es
	add	bx, 0x10
	mov	cs:[entry + 2], bx
	mov	bx, ax
	dec	bx
	mov	es:[2], bx

	/* Copy ourselves to the new block, as PMODE/W will overwrite us. */
	mov	es, ax
	push	cs
	pop	ds
	xor	si, si
	xor	di, di
	mov	cx, LOADER_PARAS * 8
	cld
	rep	movsw

	/* Hook INT 21h. */
	mov	ds, ax
	mov	ax, 0x3521
	int	0x21
	mov	ds:[old_int21], bx
	mov	ds:[old_int21 + 2], es
	mov	dx, offset int21 - _start
	mov	ax, 0x2521
	int	0x21

	/* Hook the terminate address in the PSP. PMODE/W does the same to restore the interrupt
	   vectors it found on startup, which include our hook, so we have to clean up after that. */
	pop	es
	mov	ax, es:[0x0a]
	mov	ds:[old_terminate], ax
	mov	ax, es:[0x0c]
	mov	ds:[old_terminate + 2], ax
	mov	word ptr es:[0x0a], offset terminate - _start
	mov	es:[0x0c], ds

	/* Start PMODE/W. */
	pop	ds
	pop	di
	pop	si
	pop	dx
	pop	cx
	pop	bx
	pop	ax
	jmp	dword ptr cs:[entry]

fail:
	push	cs
	pop	ds
	mov	dx, offset fail_msg - _start
	mov	ah, 0x09
	int	0x21
	mov	ax, 0x4cff
	int	0x21
fail_msg:
	.ascii	"Not enough memory\r\n$"

int21:
	cmp	ah, 0x3f
	je	read
chain:
	jmp	dword ptr cs:[old_int21]

read:
	/* Get current file position. */
	push	si
	push	ax
	push	cx
	push	dx
	mov	ax, 0x4201
	xor	cx, cx
	xor	dx, dx
	pushf
	call	dword ptr cs:[old_int21]
	mov	si, ax
	jc	1f
	test	dx, dx
	jnz	1f
	cmp	ax, 0x3c
	jbe	2f
1:
	/* This read can't contain the offset. */
	pop	dx
	pop	cx
	pop	ax
	pop	si
	jmp	chain
2:
	pop	dx
	pop	cx
	pop	ax

	/* Perform the read. */
	pushf
	call	dword ptr cs:[old_int21]
	jc	4f

	/* Check if we've read the offset, and that it is the expected one. */
	push	ax
	push	bx
	add	ax, si
	cmp	ax, 0x40
	jb	3f
	mov	bx, 0x3c
	sub	bx, si
	add	bx, dx
	mov	ax, cs:[pe_offset]
	cmp	[bx], ax
	jne	3f
	mov	ax, cs:[pe_offset + 2]
	cmp	[bx + 2], ax
	jne	3f

	/* Replace the offset. Our job is now done, so make sure this is never matched again. */
	mov	ax, cs:[le_offset]
	mov	[bx], ax
	mov	ax, cs:[le_offset + 2]
	mov	[bx + 2], ax
	mov	word ptr cs:[pe_offset + 2], 0xffff
	push	dx
	push	ds
	lds	dx, cs:[old_int21]
	mov	ax, 0x2521
	pushf
	call	dword ptr cs:[old_int21]
	pop	ds
	pop	dx
3:
	pop	bx
	pop	ax
	clc
4:
	pop	si
	sti
	retf	2

terminate:
	/* Remove our INT 21h hook if it's still there. */
	push	ax
	push	bx
	push	ds
	xor	ax, ax
	mov	ds, ax
	mov	bx, 0x21 * 4
	cmp	word ptr [bx], offset int21 - _start
	jne	1f
	mov	ax, cs
	cmp	[bx + 2], ax
	jne	1f
	pushf
	cli
	mov	ax, cs:[old_int21]
	mov	[bx], ax
	mov	ax, cs:[old_int21 + 2]
	mov	[bx + 2], ax
	popf
1:
	pop	ds
	pop	bx
	pop	ax
	jmp	dword ptr cs:[old_terminate]

	/* Fail to assemble if we're larger than LOADER_PARAS. */
	.org	LOADER_PARAS * 16
