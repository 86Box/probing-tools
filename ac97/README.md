ac97
====
DOS and Linux tool for probing AC'97 audio controllers and codecs.

Usage
-----
Run `ac97` on a system with one or more of the following audio controllers. **On Linux, make sure all `snd_*` modules are unloaded** to avoid external interference.

* ALi M5451 or M5455
* AMD-768, AMD-8111 or Geode CS5535/CS5536
* Avance Logic ALS300 or ALS300+
* Ensoniq AudioPCI or Sound Blaster PCI (except ES1370/5507)
* ESS Maestro, Maestro 2/2E, Maestro 3, Allegro or Canyon3D-2
* ForteMedia FM801
* ICEnsemble/VIA Envy24 or Envy24HT (only cards with an AC'97 codec)
* Intel, Nvidia or VIA AC'97
* SiS 7012, 7018 or 7019
* Sound Blaster Live! or Audigy
* Trident 4DWave-DX or 4DWave-NX

The following memory mapped audio controllers are supported by the DOS version only:

* ATI IXP
* Aureal Vortex, Vortex 2 or Vortex Advantage
* Crystal CS4280, CS4281, CS4612, CS4615 or similar
* NeoMagic MagicMedia 256 (reading the codec is known to be problematic on some of these)
* Yamaha DS-1 family (YMF724/740/744/754)

On the first stage, audio controller information will be displayed on screen. On the second stage, AC'97 codec registers corresponding to optional features will be probed, and a register dump will be displayed and saved to `CODbbddf.BIN` where `bb`=bus, `dd`=device, `f`=function where the controller is located.

The optional `-s` parameter makes the second stage silent, only saving the codec register dump to file, which is useful if multiple audio controllers are being probed at once.

Building
--------
### DOS target

* **Windows:** Run `wmake` from an OpenWatcom "Build Environment" command prompt.
* **Linux:** Run `wmake` with OpenWatcom tools present in `$PATH`.

### Linux target

* **Linux:** Run `make -f Makefile.gcc` with a GCC toolchain and development files for `libpci` installed.
