@ECHO OFF
REM IORTWALK: runs ISATIME at the BIOS ISA I/O recovery setting, then at each
REM PIIX/PIIX3/PIIX4 recovery time from slowest to fastest, one report per run.
REM Every run uses -a, so the reports include the accesses with side effects.
REM Usage: IORTWALK [directory [ISATIME options]]
REM Each invocation writes to a new RUN1-RUN9 subdirectory of the directory
REM (default: current), so reports from an earlier, crashed run are kept.
REM Report IORTxy.TXT: x = SYSCLKs added to 8-bit, y = to 16-bit (0 = disabled).
REM If the machine hangs, check the last report: if it ends in a row without
REM values, that -a access hung it, otherwise the recovery time setting did.

SET IORTDIR=.
IF NOT "%1"=="" SET IORTDIR=%1
SET IORTOPT=-a %2 %3 %4 %5 %6 %7 %8 %9
SET IORTRUN=
FOR %%N IN (9 8 7 6 5 4 3 2 1) DO IF NOT EXIST %IORTDIR%\RUN%%N\NUL SET IORTRUN=%IORTDIR%\RUN%%N
IF "%IORTRUN%"=="" GOTO full
MD %IORTRUN%
IF NOT EXIST %IORTRUN%\NUL GOTO mdfail
ECHO Writing reports to %IORTRUN%

ECHO BIOS setting: IORTDEF.TXT
ISATIME %IORTOPT% > %IORTRUN%\IORTDEF.TXT
IF ERRORLEVEL 3 GOTO stopped
IF ERRORLEVEL 1 GOTO failed

ECHO 8-bit +8, 16-bit +4: IORT84.TXT
ISATIME -8 8 -16 4 %IORTOPT% > %IORTRUN%\IORT84.TXT
IF ERRORLEVEL 3 GOTO stopped
IF ERRORLEVEL 2 GOTO nopiix
IF ERRORLEVEL 1 GOTO failed

ECHO 8-bit +7, 16-bit +4: IORT74.TXT
ISATIME -8 7 -16 4 %IORTOPT% > %IORTRUN%\IORT74.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit +6, 16-bit +4: IORT64.TXT
ISATIME -8 6 -16 4 %IORTOPT% > %IORTRUN%\IORT64.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit +5, 16-bit +4: IORT54.TXT
ISATIME -8 5 -16 4 %IORTOPT% > %IORTRUN%\IORT54.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit +4, 16-bit +4: IORT44.TXT
ISATIME -8 4 -16 4 %IORTOPT% > %IORTRUN%\IORT44.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit +3, 16-bit +3: IORT33.TXT
ISATIME -8 3 -16 3 %IORTOPT% > %IORTRUN%\IORT33.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit +2, 16-bit +2: IORT22.TXT
ISATIME -8 2 -16 2 %IORTOPT% > %IORTRUN%\IORT22.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit +1, 16-bit +1: IORT11.TXT
ISATIME -8 1 -16 1 %IORTOPT% > %IORTRUN%\IORT11.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO 8-bit and 16-bit disabled (3.5 SYSCLKs): IORT00.TXT
ISATIME -8 0 -16 0 %IORTOPT% > %IORTRUN%\IORT00.TXT
IF ERRORLEVEL 1 GOTO stopped

ECHO All runs completed, reports in %IORTRUN%
GOTO end

:nopiix
ECHO No PIIX, PIIX3 or PIIX4 ISA bridge, only IORTDEF.TXT is meaningful
GOTO end
:failed
ECHO ISATIME failed, check the options and the last report in %IORTRUN%
GOTO end
:stopped
ECHO Stopped, reports so far in %IORTRUN%
GOTO end
:full
ECHO %IORTDIR%\RUN1 to RUN9 already exist, move them away or use another directory
GOTO end
:mdfail
ECHO Cannot create %IORTRUN%
:end
SET IORTDIR=
SET IORTOPT=
SET IORTRUN=
