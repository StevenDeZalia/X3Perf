# X3Perf 1.19.21: system summary, game-window line fixed

Built from 1.19.20 (system summary at the top of X3Perf.log, `SystemInfo`, built-in default 1;
src/sysinfo.inc). One change, fixing what 1.19.20's test found:
- The game window: 1.19.20 searched all of the process's windows at injection and skipped
  windows owned by another window, which missed X3TC's ("game window not found"). 1.19.21 reads
  the display line on the game thread, about a second after injection, from that thread's own
  windows with any owner allowed; if none is found it tries every window of the process. If it
  still finds nothing, each window of the process is logged with why it was skipped (visible,
  owned, client size, class name, which thread; no window titles).
- The power mode now says which of Windows' two settings applies: "(plugged-in setting)" or
  "(on-battery setting)", following the power source.
Everything else is as in 1.19.20 (whose test confirmed CPU, memory, graphics, Windows and power
against Task Manager and Settings).

Decision (written before the test):
- Keep: the display line shows the game window's size and mode and the screen's, the power lines
  name the setting, the rest of the summary is unchanged, and the test is clean (0 safety
  failures, 0 cache mismatches, 0 skip differences, no crash).
- Fix again: the window is still not found (the diagnostic lines will say why), or any wrong value.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.20 1.19.21   (instructions DIFFER: code changed
   in the summary's display and power parts)
3. Test: load the test save, inject, hear "1 point 19 point 21 ready". Unplug the charger for
   about 2 minutes, then plug it back in. Run x3perf.3mindelay.battle and let it finish. Exit the
   game.
   Pass: X3Perf.log has a "# system: display: game window WxH (...)" line a second or so after
   injection, matching the game's resolution and windowed / full-screen setting; the power lines
   end in "(plugged-in setting)" / "(on-battery setting)"; 0 unsafe and 0 safety failures; skip
   differences 0; no crash.
