#
# 86Box		A hypervisor and IBM PC system emulator that specializes in
#		running old operating systems and software designed for IBM
#		PC systems and compatibles from 1981 through fairly recent
#		system designs based on the PCI bus.
#
#		This file is part of the 86Box Probing Tools distribution.
#
#		Makefile for combining DOS and Windows executables.
#
#
#
# Authors:	RichardG, <richardg867@gmail.com>
#
#		Copyright 2026 RichardG.
#

# This must be included after gcc.mk, with DEST being the 32-bit Windows executable,
# COMBINE_DOS the DOS executable and COMBINE_DEST the final combined executable.

PYTHON			?= python3

# Leave space for the DOS extender before the first section.
override LDFLAGS	+= -Wl,--section-alignment,0x4000

all: $(COMBINE_DEST)

$(COMBINE_DEST): $(COMBINE_DOS) $(DEST) ../clib/combine.S ../clib/combine.py
	$(CROSS)as ../clib/combine.S -o combine.o
	$(CROSS)objcopy -O binary -j .text combine.o combine.tmp
	$(CROSS)strip $(DEST) -o combine32.tmp
	$(PYTHON) ../clib/combine.py $(COMBINE_DOS) combine32.tmp combine.tmp $@
	-rm -f combine.o combine.tmp combine32.tmp

$(COMBINE_DOS):
	$(error $(COMBINE_DOS) not found, run wmake to build it first)

clean: clean-combined

clean-combined:
	-rm -f $(COMBINE_DEST)
