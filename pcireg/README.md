pcireg
======
DOS, PC-98, UEFI, Windows and Linux tool for reading, writing (where supported) and dumping PCI configuration space registers; scanning the PCI bus; and more.

`PCIREG.EXE` is a combined executable which runs on both DOS and 32-bit Windows. Windows always runs the Windows version, even from a DOS prompt; on Windows 9x, restart in MS-DOS mode to run the DOS version. A 64-bit Windows version is also available as `pcireg64.exe`.

`pcireg98.exe` is an experimental DOS version for PC-98 systems with a PCI bus, which has not been tested on real hardware yet. It requires `dos4gw.exe` to be in the same directory or in the `PATH`. If it fails to start, try setting the DOS/4GW memory range manually with `SET DOS16M=1 @2M-4M` or similar.

Usage
-----
```
PCIREG -s [-d]
∟ Display all devices on the PCI bus. Specify -d to dump registers as well.

PCIREG -t [-8]
∟ Display BIOS IRQ steering table. Specify -8 to display as 86Box code.
  (Not available in UEFI, Windows and PC-98 versions)

PCIREG -i [bus] device [function]
∟ Show information about the specified device.

PCIREG -r [bus] device [function] register
∟ Read the specified register.

PCIREG -w [bus] device [function] register value
∟ Write byte, word or dword to the specified register.

PCIREG {-d|-dw|-dl} [bus] device [function [register]]
∟ Dump registers as bytes (-d), words (-dw) or dwords (-dl). Optionally
  specify the register to start from (requires bus to be specified as well).

All numeric parameters should be specified in hexadecimal (without 0x prefix).
{bus device function register} can be substituted for a single port CF8h dword.
Register dumps are saved to PCIbbddf.BIN where bb=bus, dd=device, f=function.
```

Building
--------
### DOS target

* **Windows:** Run `wmake` from an OpenWatcom "Build Environment" command prompt.
* **Linux:** Run `wmake` with OpenWatcom tools present in `$PATH`.

This produces `pciregd.exe`, a DOS-only executable which is also required to build the combined `PCIREG.EXE` below.

### PC-98 DOS target

* Same as the DOS target, but run `wmake -f Makefile.pc98 clean all` instead. The `clean` is required when switching between both targets, as they share object files.

### UEFI target

* **Linux:** Run `make -f Makefile.uefi ARCH=x86_64` with a GCC toolchain installed.
  * Note that 32-bit UEFI targets are not supported yet.

### Windows target

* **Windows:** Currently not supported due to issues building `pciutils` on MSYS2.
* **Linux:** Build `pciutils` then `pcireg` itself with a MinGW toolchain installed.
  * 32-bit, combined with the DOS version (which must be built first; also requires Python 3):
  ```
  git clone https://github.com/pciutils/pciutils.git pciutils
  cd pciutils
  make CROSS_COMPILE=i686-w64-mingw32- HOST=i586-windows OPT="-O2 -march=i386" ZLIB=no DNS=no SHARED=no IDSDIR=""
  sudo make install-lib PREFIX=/usr/i686-w64-mingw32
  cd ..
  make -f Makefile.win32 X64=n
  ```
    * The resulting executable will only run on a 686 or newer CPU if the MinGW-w64 runtime was built for one, which is the case on most Linux distributions. See the [build workflow](../.github/workflows/build.yml) for how to rebuild the runtime for 386 and newer CPUs.
  * 64-bit:
  ```
  git clone https://github.com/pciutils/pciutils.git pciutils
  cd pciutils
  make CROSS_COMPILE=x86_64-w64-mingw32- HOST=x86_64-windows ZLIB=no DNS=no SHARED=no IDSDIR=""
  sudo make install-lib PREFIX=/usr/x86_64-w64-mingw32
  cd ..
  make -f Makefile.win32 X64=y
  ```

### Linux target

* **Linux:** Run `make -f Makefile.gcc` with a GCC toolchain and development files for `libpci` installed.

### PCI ID database

* Run `python3 pciids.py` to update the PCI ID files, then `lha a1o5 PCIIDS.LHA PCIIDS_*.BIN` to compress them in the expected format.
  * The latest version of `pci.ids` is automatically downloaded and used to update the database.
