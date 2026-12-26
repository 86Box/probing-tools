ediddump
========
DOS tool for dumping monitor EDID data.

Usage
-----
```
EDIDDUMP [-v|-d]
∟ Dump monitor EDID data. Specify -v to only try VBE, or -d to only try direct
  video card access. By default, direct access is only tried if VBE fails.
```

EDID data will be displayed on screen along with some basic information, and saved to a file:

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

Building
--------
* **Windows:** Run `wmake` from an OpenWatcom "Build Environment" command prompt.
* **Linux:** Run `wmake` with OpenWatcom tools present in `$PATH`.
