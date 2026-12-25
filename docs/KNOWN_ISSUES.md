# Known issues

## Open

| ID | Issue | Cause | Impact | Workaround | Since |
|---|---|---|---|---|---|
| KI-1 | Ctrl+Shift+Insert does nothing on the Latitude 7430 | Insert shares a key; needs Fn | Controller shortcut appears dead | Hold Fn as well | 1.18.1 |
| KI-2 | Calm frame time creeps up over very long sessions (10.7 -> 11.2 ms in 65 h) | Game: each battle round leaves a few objects; sector +14 objects, scene walk +6% | Small, equal with X3Perf features on or off | Reload the save | Seen 1.18.2 |
| KI-3 | Occasional frames over 200 ms (about one second in 600) | Game / system (equal with features on or off) | Brief hitches | None | Seen 1.18.2 |
| KI-4 | Long sessions use more memory (~1.2 GB more after 17 h; not kept after save/reload) | Game-side accumulation (MEDIUM) | Memory only | Reload the save | Seen 1.3.1 |
| KI-5 | Shot counter may undercount slightly | An object freed and a new one placed at the same address within one frame counts once | Measurement only | None | 1.18.3 |
| KI-6 | Tested on two computers only (a laptop and a desktop; COMPATIBILITY.md) | Research stage | Results on other computers unknown | Reports welcome (issues) | |
| KI-7 | build.bat writes no line, and no message, for a file it names that the folder lacks; `.clang-format` is named by build.bat but missing from the version folders after 1.19.4 (seen in 1.19.27, 1.19.30 and 1.19.31), so their SHA256SUMS.txt does not list it | `certutil`'s error text contains ":" and is filtered out with the hash header | That file is not covered by the checksums; nothing else is affected (it is not compiled) | Check the line count after building (BUILD.md); from the next build the folder gets a copy of `.clang-format`; build.bat to stop on a missing file in a later build | Found 2026-12-24 (dry run) |
| KI-8 | compare.bat's last line says "Machine code (.text) differs." when any section of the two files differs in size, even if `.text` has the same instructions | compare.ps1 counts a size difference in any section as a failure before printing the summary | A behaviour-neutral build can look like a real change | Read the `.text` verdict line (TESTING.md, "Behaviour-neutral changes"); compare.ps1 to judge `.text` alone in its summary in a later change | Found 2026-12-24 (process test build) |

## Limitations by design

- Only X3TC 3.4 Steam is supported; other builds install nothing whose bytes differ.
- Only the player's sector is accelerated: the collision pass and the scene walk run for the current
  sector only (one collision call per frame).
- Rendering is not changed (Present is only timed).
- Settings changed by shortcut are not saved; re-injecting starts from `X3Perf.ini`.
- The profiler's numbers are biased (1 ms timer); used as a guide only. Its "xcall" table is unreliable.

## Outside the project's control

- **Intel D3D9 driver wait:** the driver makes the game thread wait ~0.4 ms per frame.
- **Background busy loop:** while the game is in the background (alt-tab) its loop polls XInput and
  draws no frames (seen for 7.5 minutes in 1.18). With the controller check On, those polls are cheap.
- **Scene discard:** after ~8.5 h the game once discarded most of the scene in a few seconds (1.7.6
  overnight); nothing was missing in game and the cache rebuilt correctly.
- **E-cores:** in Windows "Balanced" mode the game thread spends many battle frames on E-cores.
- **New MSCI scripts** appear only after a full game restart.

## Fixed

| ID | Issue | Fixed in |
|---|---|---|
| F-1 | Game crashed at injection: spoken "ready" line overflowed a 200-character speech buffer | 1.18.1 (same version, before testing) |
| F-2 | Profiler's first window start printed as an underflow | 1.11.2 |
| F-3 | Collision shadow reported false "stale" cases (measurement artefacts) | 1.14.2 |
| F-4 | Per-type detail limits exhausted by tail additions | 1.16.2 |
| F-5 | 1.18.3's first build.bat written empty (caught before building) | 1.18.3 |
| F-6 | Compiler warning C4405 (`out` in `CallOrigSlerp`'s inline assembly) on every build since 1.5 | 1.19 |
| F-7 | 1.19.5's first build failed: 3 `static_cast`s from `HMODULE` to `BYTE*` (the stand-in Windows headers used for checking declared handles as `void*`; corrected to match the real headers). Also a file copy to the laptop arrived stale; every copy is now read back and compared | 1.19.5 (before testing) |
