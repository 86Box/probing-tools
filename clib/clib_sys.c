/*
 * 86Box    A hypervisor and IBM PC system emulator that specializes in
 *          running old operating systems and software designed for IBM
 *          PC systems and compatibles from 1981 through fairly recent
 *          system designs based on the PCI bus.
 *
 *          This file is part of the 86Box Probing Tools distribution.
 *
 *          Common library for C-based tools.
 *
 *
 *
 * Authors: RichardG, <richardg867@gmail.com>
 *
 *          Copyright 2021 RichardG.
 *
 */
#include "clib_sys.h"
#ifdef __POSIX_UEFI__
#    include <uefi.h>
#elif defined(_WIN32)
#    include <windows.h>
#elif defined(__GNUC__) && !defined(__POSIX_UEFI__)
#    include <unistd.h>
#elif defined(__PMODEW__)
#    include <i86.h>
#    include <string.h>
#endif

/* Interrupt functions. */
#if defined(__WATCOMC__) || defined(__GNUC__)
/* Defined in header. */
#else
void
cli()
{
}

void
sti()
{
}
#endif

/* Time functions. */
#ifndef __WATCOMC__
void
delay(unsigned int ms)
{
#    ifdef _WIN32
    Sleep(ms);
#    else
    usleep(ms * 1000);
#    endif
}
#endif

/* Port I/O functions. */
#if defined(__WATCOMC__) || defined(__GNUC__)
/* Defined in header. */
#else
uint8_t
inb(uint16_t port)
{
    return 0xff;
}

void
outb(uint16_t port, uint8_t val)
{
}

uint16_t
inw(uint16_t port)
{
    return 0xffff;
}

void
outw(uint16_t port, uint16_t val)
{
}

uint32_t
inl(uint16_t port)
{
    return 0xffffffff;
}

void
outl(uint16_t port, uint32_t val)
{
}
#endif

uint16_t
io_find_range(uint16_t size)
{
    static uint16_t next = 0x1000;
    uint16_t        base;

    /* Continue from the last range found, as a device which was just assigned there may not respond yet. */
    for (base = (next + size - 1) & ~(size - 1); base >= 0x1000; base += size) {
        /* Test first and last words only, as poking through the entire space
           can lead to trouble (VIA ACPI has magic reads that hang the CPU). */
        if ((inw(base) == 0xffff) && (inw(base + size - 2) == 0xffff)) {
            next = base + size;
            return base;
        }
    }

    return 0;
}

/* Memory functions. */
#ifdef __PMODEW__
volatile uint8_t *
mem_map(uint32_t base, uint32_t size)
{
    union REGS regs;

    /* Map physical memory through DPMI, as paging is enabled if a memory manager is present. */
    memset(&regs, 0, sizeof(regs));
    regs.w.ax = 0x0800;
    regs.w.bx = base >> 16;
    regs.w.cx = base;
    regs.w.si = size >> 16;
    regs.w.di = size;
    int386(0x31, &regs, &regs);
    if (regs.w.cflag)
        return NULL;

    return (volatile uint8_t *) (((uint32_t) regs.w.bx << 16) | regs.w.cx);
}
#endif
