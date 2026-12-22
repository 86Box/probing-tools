/*
 * 86Box	A hypervisor and IBM PC system emulator that specializes in
 *		running old operating systems and software designed for IBM
 *		PC systems and compatibles from 1981 through fairly recent
 *		system designs based on the PCI bus.
 *
 *		This file is part of the 86Box Probing Tools distribution.
 *
 *		DOS/4GW loader stub for PC-98.
 *
 *		DOS/4GW can't detect PC-98 systems by itself, and requires the
 *		DOS16M environment variable to be set to 1 on them.
 *
 *
 *
 * Authors:	RichardG, <richardg867@gmail.com>
 *
 *		Copyright 2026 RichardG.
 */
#include <i86.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>

int
main(int argc, char **argv)
{
    static char *new_argv[64];
    int          i;

    /* Tell DOS/4GW to use the PC-98 mode switching method, unless overridden by the user or running on
       an IBM PC compatible, which can be told apart by the segment of the BIOS reset vector. */
    if (!getenv("DOS16M") && (*((unsigned short far *) MK_FP(0xffff, 0x0003)) != 0xf000))
        putenv("DOS16M=1");

    /* Disable the DOS/4GW startup banner. */
    if (!getenv("DOS4G"))
        putenv("DOS4G=quiet");

    /* Run DOS/4GW with the path to this executable and the original arguments. */
    new_argv[0] = "dos4gw";
    for (i = 0; (i < argc) && (i < ((sizeof(new_argv) / sizeof(new_argv[0])) - 2)); i++)
        new_argv[i + 1] = argv[i];
    execvp("dos4gw.exe", (const char **) new_argv);

    /* We only get here if DOS/4GW could not be executed. */
    puts("DOS4GW.EXE not found. Place it in the same directory or in the PATH.");
    return 1;
}
