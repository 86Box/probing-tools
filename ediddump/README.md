ediddump
========
DOS and Windows tool for dumping monitor EDID data.

`EDIDDUMP.EXE` is a combined executable which runs on both DOS and 32-bit Windows. Windows always runs the Windows version, even from a DOS prompt; on Windows 9x, restart in MS-DOS mode to run the DOS version.

EDID data will be displayed on screen along with some basic information, and saved to a file.

DOS usage
---------
```
EDIDDUMP [-v|-d]
∟ Dump monitor EDID data. Specify -v to only try VBE, or -d to only try direct
  video card access. By default, direct access is only tried if VBE fails.
```

EDID data is saved to:

* `EDIDVBE.BIN` if obtained through the VBE DDC functions of the primary video card's BIOS;
* `EDbbddfn.BIN` if obtained through direct access, where `bb`=PCI bus, `dd`=device, `f`=function where the video card is located, and `n`=DDC bus on that card.

Direct access is supported on the following PCI or AGP video cards:

* 3dfx Voodoo Banshee, Voodoo3, Voodoo4 or Voodoo5
* ATI Mach64 (CT, VT, GT and newer), Rage, Rage 128 or Radeon (up to X850)
* Bochs or 86Box VBE
* Chips & Technologies 69000 or 69030
* Cirrus Logic CL-GD5430 and newer (except Laguna)
* IGS CyberPro
* Intel i740, or integrated graphics on 810 through 965 chipsets
* Matrox Millennium, Mystique, G100, G200, G400, G450 or G550
* NVIDIA Riva 128 through GeForce 7
* Rendition Vérité
* S3 Trio64V+, Trio64V2, Trio3D, ViRGE or Savage
* SiS 6306, 6326, 300, 315, 330 or integrated graphics derived from those
* Trident TGUI9440 and newer
* VIA UniChrome
* XGI Volari

Some of these must be the active VGA card for direct access to work. Older video cards may support DDC through VBE only, such as those which use general purpose pins that change from one card to the next.

Windows usage
-------------
```
EDIDDUMP [-a]
∟ Dump EDID data obtained by Windows from connected monitors. Specify -a to
  include monitors which are not currently connected.
```

EDID data is saved to `xxxnnnn.BIN` where `xxxnnnn` is the monitor's Plug and Play ID, with a number added at the end if there is more than one monitor of the same model.

This works on Windows 95 and newer, except NT 4.0 and older, which do not support Plug and Play monitors. EDID data is only available if the monitor was detected as Plug and Play; it is read from the registry instead of the monitor itself, and Windows may not have stored any extension blocks.

Building
--------
### DOS target

* **Windows:** Run `wmake` from an OpenWatcom "Build Environment" command prompt.
* **Linux:** Run `wmake` with OpenWatcom tools present in `$PATH`.

This produces `edidd.exe`, a DOS-only executable which is also required to build the combined `EDIDDUMP.EXE` below.

### Windows target

* Run `make -f Makefile.win32` with a MinGW-w64 toolchain, after building the DOS target. Also requires Python 3. The MinGW-w64 runtime provided by most distributions requires a 686-class CPU; see the [GitHub workflow](../.github/workflows/build.yml) for how to rebuild it for older ones.
