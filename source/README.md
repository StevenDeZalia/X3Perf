# X3Perf 1.19.22: system summary, display line states facts only

Built from 1.19.21 (system summary at the top of X3Perf.log, `SystemInfo`, built-in default 1;
src/sysinfo.inc; game window found on the game thread; power mode names its setting). One
change: the display line no longer guesses full screen or windowed.

Why: 1.19.21 logged X3's window as "1600x900, borderless, not covering the screen" on a
1920x1080 screen, but X3 was set to full screen at 1600x900. Windows 10/11 usually runs a
Direct3D 9 full-screen game as a frameless window at the game's resolution and scales it up, so
the desktop stays at its own mode and the window cannot tell full screen from windowed. The line
now reads, for example: "game window 1600x900 (game thread's window), no title bar; screen
1920x1080 at 60 Hz". The game's resolution and the screen's are what matter for performance.

Decision (written before the test):
- Keep: the display line shows the game's resolution, title bar or not, and the screen mode, the
  rest of the summary is unchanged, and the test is clean (0 safety failures, 0 cache mismatches,
  0 skip differences, no crash).
- Fix again: any wrong value.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.21 1.19.22   (instructions DIFFER slightly: the
   display line's code)
3. Test: load the test save, inject, hear "1 point 19 point 22 ready". Run
   x3perf.3mindelay.battle and let it finish. Exit the game. (No charger step: the power lines
   passed in 1.19.20 and 1.19.21.)
   Pass: "# system: display: game window 1600x900 (...), no title bar; screen 1920x1080 at 60 Hz";
   0 unsafe and 0 safety failures; skip differences 0; no crash.
