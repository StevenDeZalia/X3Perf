# X3Perf 1.19.28: the game's graphics settings in the log

1.19.27 (the player build) plus one change, logging only: X3Perf.log now records the game's own
graphics settings, the ones chosen in the game's launcher, so a tester's log shows how the game
was set up without the tester having to report it. Nothing in the game is changed by it.

Example line, written about a second after injection (the test laptop's settings on 2026-12-23):

    # system: game settings: 1600x900, full screen; texture quality high, shader quality high;
    antialiasing on, 4x; anisotropic filtering on, 8x; glow on, ship colour variations on, more
    dynamic lights on; disable vertex size optimisation off, alternative video playback off;
    Automatic Quality Control off (lower 10 fps, upper 25 fps); detail level 100 of 100; not in the
    launcher: high-quality bump maps on, environment mapping on; raw VideoFlags 00000100 ...

(one line in the log.) The full line is written again whenever a setting changes. With Automatic
Quality Control on, a "# at N s, detail level N of 100" line follows whenever the game changes its
detail level, at most one every 10 s (at most 2,000 per session).

How it works: the game loads its settings from its registry key at start and keeps them in its
game state (pointer at 0x603064). X3Perf reads them from there once a second (SysGameTick in
src/sysinfo.inc); it never opens the registry. The option bits are decoded the way the game's
own launcher dialog reads them; Automatic Quality Control is the bit the game's AutoDetail
function (0x4975B0) tests. The raw values are in the line too, so a wrong decoding can be fixed
later from old logs. These lines are written with SystemInfo=0 too: they are the game's settings,
not the computer's. Also new in this folder: build.bat carries the project's licence notice.

## Plan (written before the test)

Goal: a tester's log says which graphics settings and whether Automatic Quality Control was on,
so runs from other computers can be compared fairly.

Hypothesis: the values the game keeps in its game state match the launcher's settings, and
reading them once a second costs nothing measurable.

Test:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.27 1.19.28
3. Laptop: start the game with the launcher as usual (Automatic Quality Control off), load X01,
   inject, hear "1 point 19 point 28 ready". Run x3perf.3mindelay.battle and let it finish. Exit.
4. Decoding check (second short run, about 2 minutes, no script needed): in the launcher turn
   Automatic Quality Control ON and change one more option you can see (for example Glow or
   antialiasing), start, load X01, inject, fly for 2 minutes, exit. Then set the launcher back
   to how it was (Automatic Quality Control off).
5. Optional: the desktop, same as step 3 (its line should say 2560x1440).

Confirm if all of these hold:
- compare.bat: differences only in the system-summary code (the new settings functions and the
  call to them) and the version text; every other function the same.
- Step 3: one "# system: game settings:" line about a second after injection; resolution
  1600x900; Automatic Quality Control off; detail level 100 of 100; no detail lines; no other
  settings lines.
- Step 4: the line says Automatic Quality Control on and shows the other option changed; detail
  lines appear only if the game lowers or raises the detail level.
- Safety as in 1.19.27: 0 unsafe and 0 safety failures; skip differences 0; D3DX cache 0
  mismatches; no crash. Frame times on X01 in line with 1.19.27 (short check only).

Reject if: the line is missing, a value disagrees with what the launcher shows, the line repeats
without a change, compare.bat shows changes elsewhere, or any safety counter is not 0.

Result so far (laptop, 2026-12-23):
- First build (labels from the game's benchmark report): run 14:05 (3-minute script, battle to
  1,267 objects) and run 14:16 logged one settings line each, safety 0, frame times as 1.19.27. Run
  14:16 showed no change (the launcher change evidently had not reached the game). Run 14:23, after
  changing the launcher (Automatic Quality Control on, antialiasing off, anisotropic 4x, glow off,
  ship colour variations off, disable vertex size optimisation on), showed exactly those raw-value
  changes: VideoD3DFlags 523BAD5F -> 52BBAD5E (0x800000 Automatic Quality Control, 0x1
  antialiasing), VideoD3DFlags2 2C9 -> 2A49 (0x80 glow, 0x800 ship colours, 0x2000 vertex size),
  filter value 2 -> 1 (8x -> 4x). The launcher screenshot gave antialias value 1 = 4x.
- Revised labels (this source): decoded from the launcher dialog's own code; adds antialiasing
  and anisotropic on/off with their levels, disable vertex size optimisation and alternative
  video playback; bump maps and environment mapping marked "not in the launcher". Needs one
  rebuild and a short run: the line must read as the launcher shows.

Result: (after the rebuilt test)
