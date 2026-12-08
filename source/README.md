# X3Perf 1.1 (measurement build 2)

Counts and times the per-frame universe walk in X3TC 3.4 (Steam). It changes no
game behaviour and no files: hooks live in memory only and vanish when the game exits.

Target: `X3TC.exe` SHA-256 `17584e3947f388fe513670c70b24fcc35e6ce55f7e48eac38ef93c1c612426b4`.
On any other build the DLL checks the code bytes, finds a mismatch, logs it, and patches nothing.

## Build (once)
1. Install Visual Studio 2022 Community with the **Desktop development with C++** workload.
2. Open **x86 Native Tools Command Prompt for VS 2022** from the Start menu (it must be x86).
3. `cd` to this folder and run `build.bat`.
   You get `X3Perf.dll` and `X3PerfInject.exe`.

## Use
1. Keep `X3Perf.dll`, `X3PerfInject.exe` and `X3Perf.ini` together, e.g. in `C:\X3Logs\X3Perf`.
2. Start X3TC from Steam and load your save as usual.
3. Run `X3PerfInject.exe`. It should print "X3Perf.dll loaded".
4. Play or sit still as your benchmark procedure says. One line per second goes to `X3Perf.log`.
5. Quit the game to remove the hooks.

## Log columns (one row per second)
| Column | Meaning |
|---|---|
| frames | frames in that second |
| walk_ms_avg / walk_ms_max | time spent in the walk per frame |
| visits_avg / visits_max | objects visited per frame |
| linked_avg | visited objects with field +0x258 set and flag 0x200 clear (get a hash lookup) |
| flagged_avg | visited objects with flag 0x1000 (collected for the follow-up pass) |
| collected_avg | the game's own collected count (0x604708) |
| frames_at_1024_cap | frames where the collection list was full (1024) |

`CountVisits=1` adds a few instructions per visit, so walk times are slightly
inflated. For clean timing, run once more with `CountVisits=0` (visit columns read 0).

## Confidence
- Hook addresses and bytes: CONFIRMED against this exe.
- Field meanings (+0x258 link id, flag 0x200, flag 0x1000, +0x1F8 follower): MEDIUM, read from machine code.

## Census log (new in 1.1): `X3Perf-census.log`
Every `CensusEverySeconds` (default 10) X3Perf examines two consecutive frames in detail.
Those two frames are left out of the per-second timing because the census slows them down.

| Column | Meaning |
|---|---|
| visits, linked, flagged | as in the main log, for the census frame |
| idle_leaves | nodes with no link, no flag and no children: nothing to do at all |
| idle_with_children | nodes with nothing to do themselves, but with children to descend into |
| linked_not_game_object | link ids that are not in the game's object-id table |
| frame_same / _target_changed / _link_changed / _added / _removed | links compared with the frame before |
| since_last_* | the same, compared with the previous census (about 10 s earlier) |
| linked_by_game_class | the game-object class each link id belongs to (Ship, Dock, Missile, ...) |

`frame_same` close to `linked` means links almost never change between frames,
which is what makes caching them safe.
