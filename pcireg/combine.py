#!/usr/bin/python3
#
# 86Box          A hypervisor and IBM PC system emulator that specializes in
#                running old operating systems and software designed for IBM
#                PC systems and compatibles from 1981 through fairly recent
#                system designs based on the PCI bus.
#
#                This file is part of the 86Box Probing Tools distribution.
#
#                Tool for combining DOS (PMODE/W) and Windows executables.
#
#
#
# Authors:       RichardG, <richardg867@gmail.com>
#
#                Copyright 2026 RichardG.
#
import struct, sys

# Resulting file layout:
# - MZ header, which must be 64 bytes long as PMODE/W reads its settings from the file right after it
# - PMODE/W image
# - Loader (combine.S), which is the DOS entry point
# - PE header and section table
# - DOS LE executable
# - Windows PE sections

def align(value, alignment):
	return (value + alignment - 1) // alignment * alignment

def pad(data, alignment):
	return data + (b'\x00' * (align(len(data), alignment) - len(data)))

def check(condition, message):
	if not condition:
		sys.exit('combine.py: ' + message)

def combine(dos, win, loader):
	# Parse DOS executable.
	check(dos[:2] == b'MZ', 'DOS executable has no MZ header')
	last_page, pages, relocs, header_paras, min_alloc, max_alloc, ss, sp, _, ip, cs = struct.unpack_from('<11H', dos, 2)
	le_offset, = struct.unpack_from('<I', dos, 0x3c)
	check(dos[le_offset:le_offset + 2] == b'LE', 'DOS executable has no LE header')
	check(b'PMODE/W' in dos[0x40:0x80], 'DOS executable does not use PMODE/W')
	check((relocs, header_paras, cs) == (0, 4, 0), 'DOS executable has an unexpected MZ header')
	extender = pad(dos[0x40:(pages - bool(last_page)) * 512 + last_page], 16)
	le = bytearray(dos[le_offset:])

	# Parse Windows executable.
	pe_offset, = struct.unpack_from('<I', win, 0x3c)
	check(win[:2] == b'MZ' and win[pe_offset:pe_offset + 4] == b'PE\x00\x00', 'Windows executable has no PE header')
	section_count, = struct.unpack_from('<H', win, pe_offset + 6)
	optional_size, = struct.unpack_from('<H', win, pe_offset + 20)
	section_table = 24 + optional_size
	pe = bytearray(win[pe_offset:pe_offset + section_table + (40 * section_count)])
	check(struct.unpack_from('<H', pe, 24)[0] == 0x10b, 'Windows executable is not 32-bit')
	file_alignment, = struct.unpack_from('<I', pe, 24 + 36)
	old_headers_size, = struct.unpack_from('<I', pe, 24 + 60)

	# Determine the new layout.
	mz_size = 0x40 + len(extender) + len(loader)
	pe_offset = align(mz_size, 16)
	headers_size = align(pe_offset + len(pe), file_alignment)
	sections = range(section_table, len(pe), 40)
	check(headers_size <= min(struct.unpack_from('<I', pe, section + 12)[0] for section in sections),
	      'Windows executable needs a larger --section-alignment to fit the DOS extender')

	# Relocate the LE data pages, which are relative to the start of the file.
	data_pages, = struct.unpack_from('<I', le, 0x80)
	struct.pack_into('<I', le, 0x80, data_pages - le_offset + headers_size)
	le = pad(bytes(le), file_alignment)

	# Relocate PE sections and symbol table.
	delta = headers_size + len(le) - old_headers_size
	for offset in [section + 20 for section in sections] + [12]:
		pointer, = struct.unpack_from('<I', pe, offset)
		if pointer:
			struct.pack_into('<I', pe, offset, pointer + delta)
	struct.pack_into('<I', pe, 24 + 60, headers_size)
	struct.pack_into('<I', pe, 24 + 64, 0) # checksum

	# Fill in the loader's variables.
	loader = bytearray(loader)
	struct.pack_into('<IIH', loader, 4, headers_size, pe_offset, ip)

	# Create new MZ header, with the loader as the entry point.
	mz = struct.pack('<2s13H', b'MZ', mz_size % 512, align(mz_size, 512) // 512, 0, 4, min_alloc, max_alloc,
			 ss, sp, 0, 0, len(extender) // 16, 0x40, 0).ljust(0x3c, b'\x00') + struct.pack('<I', pe_offset)

	# Put everything together.
	ret = pad(mz + extender + bytes(loader), 16) + bytes(pe)
	return pad(ret, file_alignment) + le + win[old_headers_size:]

def main():
	if len(sys.argv) != 5:
		sys.exit('Usage: combine.py dos.exe windows.exe loader.bin output.exe')

	data = []
	for fn in sys.argv[1:4]:
		with open(fn, 'rb') as f:
			data.append(f.read())
	data = combine(*data)
	with open(sys.argv[4], 'wb') as f:
		f.write(data)

if __name__ == '__main__':
	main()
