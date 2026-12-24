# X3Perf MSCI scripts (X3: Terran Conflict 3.4)

Source (`.txt`, written for the x3kc compiler) and compiled script (`.xml`) for every script made for
the X3Perf tests. To use one in the game: copy the `.xml` into
`C:\Program Files (x86)\Steam\steamapps\common\X3 Terran Conflict\scripts\`, restart the game
completely (it reads the scripts folder only at start), load the save, open the script editor.
The game must be "modified" (script editor enabled). Positions are in metres.

Licence: these scripts are part of X3Perf, MIT licence, Copyright (c) 2026 Steven DeZalia (see
[LICENSE](../LICENSE)). Each script starts with three comment lines saying so, with the project's
address; please keep them in copies and in scripts based on these (added 2026-12-22; the comments
change nothing the scripts do: decompiled, every script is its earlier version plus those three
lines). Rebuild a script from its source with x3kc: `x3kc msci new msci_db.json <name>.txt -o <name>.xml --scripts .`

Tool credit: the scripts are compiled with **x3kc** by Dmitry Budik (DIMOSUS), MIT licence,
https://github.com/DIMOSUS/x3kc (KC decompiler and compiler, MSCI tools). Thank you.

| Script | What it does |
|---|---|
| `x3perf.lib.arm` | Library (argument: Ship). Fills every shield bay with the best shield that fits and charges it, then fills every turret / gun slot from a preference list (PPC, Ion Cannon, flak, ...). Returns the number of weapons fitted. |
| `x3perf.arm.titan` | Arms your current ship with `x3perf.lib.arm`; logbook line with turrets, weapons and shield bays. |
| `x3perf.battle` | One test battle: 5 armed Titans (yours) against 2 Xenon K and 1 Xenon J, 20 km above your ship (clear of stations / asteroids). Save before running: every run adds ships. |
| `x3perf.3mindelay.battle` | `x3perf.battle` after a 3-minute wait (game time), with a logbook line at the start (2026-12-16). Run it right after injecting X3Perf and leave the view alone: the 3 minutes of calm and the battle follow by themselves. Under SETA the wait passes faster in real time. Made from `x3perf.battle.txt` with three lines added; compiled with x3kc `msci new` (which rebuilds `x3perf.battle.xml` byte for byte). |
| `x3perf.battleloop-16hour` | Overnight battle loop: the same battle every 10 minutes, survivors removed (no explosion) after 5 minutes, then 5 quiet minutes; 96 rounds = 16 hours. Logbook line at the start and end of each round. Run only one copy at a time. |
| `x3perf.battleloop-72hour` | Weekend battle loop (2026-12-11): identical to `x3perf.battleloop-16hour` except 432 rounds = 72 hours and the logbook says "of 432". Made by editing the 16-hour script's round count, name and text (no other change). |
| `x3perf.battleloop` | The same 96-round loop under its first name (kept; identical behaviour). |
| `x3perf.battle-as-16hour-loop.xml` | The 16-hour loop compiled under the name `x3perf.battle` (was installed in the game folder 2026-12-10 16:15 to 2026-12-11; the single battle was put back on 2026-12-11). |
| `x3perft.wait`, `x3perft.lessequal`, `x3perft.array`, `x3perft.destruct` | Load tests used on 2026-12-10 while looking for why new scripts did not appear (it was a missing full game restart). Can be deleted from the game folder. Each only writes "... ok" to the logbook; nothing is changed. |
| `x3perf.census` | Made in an earlier session; it exists only inside the save game (no source here). |

Note: on 2026-12-11 `x3perf.battle.xml` in the game folder was restored to the single battle
(same file as `x3perf.battle.xml` here). The overnight loop is `x3perf.battleloop-16hour`.
