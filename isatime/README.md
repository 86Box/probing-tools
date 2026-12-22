isatime
=======
DOS tool for measuring how long I/O port accesses take on real hardware.

Usage
-----
```
ISATIME [-a] [-s samples] [-8 n] [-16 n] [-k] [port...]
```

Run `ISATIME` from plain DOS, without EMM386, QEMM, Windows or any other software which runs DOS in virtual 8086 mode, as those can trap port accesses and virtualize the interrupt flag. A warning is printed if virtual 8086 mode is detected. Save the results to a file with `ISATIME > ISATIME.TXT`.

The following accesses are timed, each as 8, 16 and 32-bit reads where safe, plus a few harmless writes:

* **Interrupt controllers:** PIC 1 at `20h`/`21h` (IMR write-back), PIC 2 at `A0h`, ELCR at `4D0h`
* **Interval timer:** PIT counter 0 at `40h`
* **DMA controllers:** DMA 1 at `00h` and `08h`, DMA 2 at `C0h`, page/POST register at `80h` (write-back)
* **Keyboard controller and system ports:** `60h`, `64h`, `61h`, `92h`, `CF9h`
* **Real-time clock:** index `70h` (write `0Dh`) and data `71h`, with register `0Dh` selected
* **Video:** MDA `3B4h`/`3BAh`; VGA `3C4h`, `3CCh`, `3D4h`, `3DAh`
* **Sound Blaster:** base+`4h`, `8h`, `Ah`, `Ch`, `Eh` (base taken from the `BLASTER` variable, `220h` otherwise)
* **AdLib/OPL:** `388h`
* **MPU-401:** base and base+`1h` (`P` value of the `BLASTER` variable, `330h` otherwise)
* **Game port:** `201h` (including the `FFh` write which triggers the one-shots)
* **PCI:** the first port of every I/O BAR of every PCI device, and the PIIX4 ACPI PM timer

On Intel PIIX, PIIX3 and PIIX4 (including PIIX4E/M) chipsets, the ISA I/O Recovery Timer register (IORT, offset `4Ch` of the ISA bridge's PCI configuration space) is shown before the measurements: its raw value, whether the programmable 8-bit and 16-bit I/O recovery times are enabled, the resulting recovery time in SYSCLKs (3.5 minimum plus the programmed amount when enabled), and the DMA reserved page register aliasing control (`90h`-`9Fh` aliasing of `80h`-`8Fh`). The register is only changed if `-8` or `-16` is given, see below; the report then shows both the original value and the value in effect for the measurements. Other chipsets show `not found`.

Each group of ports shows what was detected (`BLASTER` variable, MPU-401 status, game port response, VGA display combination, ELCR, USB legacy keyboard emulation state on PIIX3/PIIX4 and so on). Absent devices are measured anyway, as the time taken by an access which nothing claims is data as well; a value of `FF` usually means nothing responded.

The optional parameters are:

* `-a`: also perform accesses which may have side effects (marked with `*`), see below.
* `-s samples`: number of samples per access (default 64 with TSC, 32 without; maximum 256).
* `-8 n`: set the 8-bit ISA I/O recovery time for this run, as `1` to `8` SYSCLKs added to the 3.5 SYSCLK minimum, or `0` to disable the added time (3.5 SYSCLKs).
* `-16 n`: same for 16-bit ISA I/O, `1` to `4` SYSCLKs added or `0` to disable.
* `-k`: leave the `-8`/`-16` setting in place when the program ends, instead of restoring the original value.
* `port...`: only measure the given hexadecimal ports. Ports not in the built-in list are only measured with `-a`.

The exit code is 0 on success, 1 for invalid parameters, 2 if `-8`/`-16` were given without a PIIX, PIIX3 or PIIX4 ISA bridge (nothing is measured or changed), and 3 if interrupted with Ctrl-C/Ctrl-Break.

### Changing the ISA I/O recovery time

`-8` and `-16` change only the enable bit and count of the given recovery time in IORT; the other bits, including the DMA aliasing control and the other recovery time, keep their values. Disabling a recovery time clears its enable bit and keeps the programmed count, as the BIOS would. The new value is read back and shown, with a warning if it did not stick, followed by the measurements.

The original value is restored when the program ends, whether normally, through Ctrl-C/Ctrl-Break (DOS only notices these while writing to the screen, or on every DOS call with `BREAK ON`), or by answering Abort to a DOS critical error (the usual `Abort, Retry, Fail?` question is asked on the screen by ISATIME while the setting is in effect). The last line of the report states the restored value, or the value left in place with `-k`.

Before changing the register, and again when it ends, ISATIME flushes everything written so far to the disk: the report itself (DOS commit on standard output when it is redirected to a file), the DOS buffers (disk reset) and the SMARTDRV 4.0+ write-behind cache. A setting which crashes the machine therefore does not take earlier reports with it, and its own report keeps the header up to the `Setting` line. With `-a`, the report is also flushed before and after each access marked with `*` (see [Safety](#safety)). Keep in mind that the report is written while the setting is in effect; this only matters if the disk controller holding it is on the ISA bus.

### IORTWALK.BAT

```
IORTWALK [directory [ISATIME options]]
```

Runs ISATIME with `-a` at the BIOS setting first, then at each recovery time from slowest to fastest, saving one report per run, so every report includes the accesses with side effects (see [Safety](#safety)). Both recovery times are stepped together, covering every 8-bit and 16-bit setting in nine runs:

| Report        | 8-bit recovery    | 16-bit recovery   |
|---------------|-------------------|-------------------|
| `IORTDEF.TXT` | BIOS setting      | BIOS setting      |
| `IORT84.TXT`  | 3.5 + 8 SYSCLKs   | 3.5 + 4 SYSCLKs   |
| `IORT74.TXT`  | 3.5 + 7           | 3.5 + 4           |
| `IORT64.TXT`  | 3.5 + 6           | 3.5 + 4           |
| `IORT54.TXT`  | 3.5 + 5           | 3.5 + 4           |
| `IORT44.TXT`  | 3.5 + 4           | 3.5 + 4           |
| `IORT33.TXT`  | 3.5 + 3           | 3.5 + 3           |
| `IORT22.TXT`  | 3.5 + 2           | 3.5 + 2           |
| `IORT11.TXT`  | 3.5 + 1           | 3.5 + 1           |
| `IORT00.TXT`  | disabled, 3.5     | disabled, 3.5     |

The two digits are the SYSCLKs added to the 8-bit and 16-bit recovery time, `0` meaning disabled. `+1`/`+1` is the chipset's power-on default.

Each invocation creates a new `RUN1` to `RUN9` subdirectory of the given directory (the current one by default, give it without a trailing backslash) and writes the reports there, so reports from an earlier run, such as one which crashed the machine, are never overwritten. ISATIME options after the directory are passed to every run in addition to `-a`, for example `IORTWALK A: -s 16 201`. ISATIME must be in the current directory or on the `PATH`.

If the machine crashes, look at the end of the last report in the directory:

* **A row with a port and access size but no values:** that access, done because of `-a`, hung the machine. This does not depend on the recovery time: running IORTWALK again hangs at the same access, already in `IORTDEF.TXT`. To walk the recovery times without it, run ISATIME manually for each setting, without `-a` (for example `ISATIME -8 8 -16 4 > IORT84.TXT`), or with `-a` and a list of the ports to measure.
* **Anything else:** the recovery time setting crashed the machine; reboot and run IORTWALK again for another attempt.

Accesses marked with `*` can change what the next run sees: the first run consumes pending keyboard, DSP or MIDI data, acknowledges sound card interrupts and clears the DMA terminal count bits, so later reports may show other values for those rows. Compare the timings between reports, not the values.

On chipsets other than PIIX, PIIX3 and PIIX4, only `IORTDEF.TXT` is meaningful: the first changed run refuses to start (its report says so) and the walk stops. It also stops if a run is interrupted with Ctrl-C/Ctrl-Break.

### Method

* **CPUs with TSC (Pentium and newer):** the TSC frequency is first calibrated against PIT channel 0 (5 runs of 33.5 ms with interrupts disabled, median used). Each sample is `CPUID`, `RDTSC`, 16 unrolled identical `IN`/`OUT` instructions, `CPUID`, `RDTSC`. The same sequence without the I/O instructions is sampled alongside, and its median is subtracted from every sample. `CPUID` serializes on both ends, so out-of-order execution cannot move the I/O instructions outside of the measured window; I/O instructions themselves are not completed until the access is done, so write posting inside the CPU does not affect the result.
* **CPUs without TSC (8086 to 486, as well as CPUs with CPUID disabled):** PIT channel 0 is latched before and after 256 accesses (16 unrolled instructions in a 16-iteration loop), and the same loop without the I/O instructions is subtracted. As these CPUs execute in order, the loop overhead is additive. Resolution is one PIT clock (838 ns) divided by 256, so about 3.3 ns per access; results are shown in nanoseconds only, as the CPU clock is unknown. 32-bit accesses are not available on CPUs older than the 386, and PCI is not probed on them either.

Interrupts are disabled during every sample. Samples are repeated (64 by default) and the median and minimum are shown, so that the odd SMI or refresh cycle does not affect the result. Values are per access: a 16-bit access to an 8-bit ISA device is split into two bus cycles by the chipset, and its time is shown as a whole.

### Safety

By default, only accesses known not to change hardware state or lose data are performed:

* Reads of data ports which consume data (`60h` keyboard controller, Sound Blaster DSP read data, MPU-401 data), reads which acknowledge interrupts or clear status (Sound Blaster `2xEh`/`2xFh`, DMA status `08h`) and wide reads which spill into neighboring ports with unknown or harmful contents are skipped unless `-a` is specified.
* Reads which toggle flip-flops (PIT counters, DMA address registers) are always done in multiples of 16 per port, leaving the flip-flops as they were.
* The only writes are those which write back the value just read (PIC 1 IMR, port `80h`), the RTC index (`0Dh`, which leaves NMI enabled as during normal operation), the VGA sequencer index (selects register `00h` around each 16-bit read, then restores it), and the game port one-shot trigger. Wider writes require `-a`.
* PCI I/O BARs are only read for device classes where the first register is known to be harmless to read (IDE bus master registers, display, audio, parallel, USB and SMBus controllers); others, as well as BARs with I/O decoding disabled, require `-a`.

Note that `-a` may lose keystrokes or MIDI input, acknowledge sound card interrupts or touch unknown chipset registers. It should be harmless on an idle system, but use it with care. In case an access hangs the machine, the report is flushed to the disk (as described in [Changing the ISA I/O recovery time](#changing-the-isa-io-recovery-time)) before and after each access marked with `*`, so a report cut short at a row without values shows the access responsible. This makes `-a` noticeably slower when the report is written to a floppy disk.

### Interpreting the results

Results from an emulator or virtual machine reflect the emulator's own timing model, not the hardware it emulates. For example, 86Box keeps the IORT value but its I/O timings do not depend on it.

The ISA I/O recovery times shown are those in effect for the measurements (set by the BIOS unless `-8`/`-16` is given), and apply between back-to-back 8-bit or 16-bit ISA I/O cycles (from the end of one command strobe to the start of the next). The 16-bit recovery time encodings are taken from each chip's datasheet, which disagree: `00b` is 4 SYSCLKs and `11b` is 3 on PIIX and PIIX3, while it is the other way around on PIIX4.

Building
--------
* **Windows:** Run `wmake` from an OpenWatcom "Build Environment" command prompt.
* **Linux:** Run `wmake` with OpenWatcom tools present in `$PATH`.
