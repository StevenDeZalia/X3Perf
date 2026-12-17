# X3Perf 1.19.20: system summary in the logs

Built from 1.19.16 (1.19.17-1.19.19's measurements not carried over). One change: a system
summary at the top of X3Perf.log (`SystemInfo`, built-in default 1; src/sysinfo.inc), so a
tester's log says what it ran on without the tester having to report it. Nothing in the game's
code paths changes.

What is written, read once at injection with standard Windows calls on this computer:
- Windows version and build;
- CPU name (the core count and P-/E-core layout stay in the existing frame-timing line);
- memory: total visible to Windows, then per filled slot (from the firmware's SMBIOS table) the
  slot label, size, form factor (DIMM, SODIMM, soldered), type (DDR4, LPDDR5, ...), rated and
  running speed, and rank; a channel count guessed from the slot labels, marked as a guess;
- graphics: each Direct3D 9 adapter's name, vendor / device id and driver version;
- display: the game window's size and whether it is windowed or covers the screen, and the
  screen's resolution and refresh rate;
- power: plugged in, on battery or no battery, the power plan (standard plans by name, any
  other as "custom") and the Windows power mode; checked once a minute and logged again only
  when it changes;
- a line confirming the X3TC.exe Steam 3.4 signatures matched.
The other logs get a one-line summary (Windows, CPU, memory, graphics). Nothing is sent
anywhere. Not written: computer or user names, serial numbers, memory manufacturer or part
numbers, network addresses, folder paths. Memory timings (CL and the rest) cannot be read without
a kernel driver; testers who tune their memory can send a CPU-Z memory screenshot instead.

Decision (written before the test):
- Keep: the summary is correct for this laptop (CPU, memory, graphics, display, Windows, power
  all match what Windows itself shows), a power change is logged, and the test is otherwise
  clean (0 safety failures, 0 cache mismatches, 0 skip differences, no crash).
- Fix or reject: any wrong value, anything personal in the output, or any problem in the game.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.16 1.19.20   (instructions DIFFER: code added
   for the summary and the once-a-minute power check)
3. Test: load the test save, inject, hear "1 point 19 point 20 ready". During the calm part,
   unplug the charger for about 2 minutes, then plug it back in. Run x3perf.3mindelay.battle and
   let it finish. Exit the game.
   Pass: the "# system" lines at the top of X3Perf.log match the laptop (compare with Task
   Manager's Performance tab and Settings > System > About); two "power:" lines appear for the
   unplug and the plug-in; 0 unsafe and 0 safety failures; skip differences 0; no crash.
