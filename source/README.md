# X3Perf 1.9.4: millisecond event loop shortcut

1.9.3 (Cached walk, Keys: Fast) plus one exact change in the game's per-node work.

For an animated node whose animation track carries notes, the game loops over every game
millisecond since the node's last update, only to act on every 33rd one (i % 33 == 1: a
script "CutEvent" frame call if the node has a script object). At ~95 fps that is ~11 steps
per such node per frame; under SETA (10x) about 110. 1.9.4 jumps straight to the next
millisecond the game acts on. Same calls, same order, same values (checked offline against
the game's loop for every start from -200 to 399 and every length up to 300: identical).

Hotkey (Fn Lock on): Ctrl+Shift+F3 "Loop: Fast" <-> "Loop: Original" (Original = the game's own
increment). Other hotkeys as 1.9.3. Log: last three columns ms_loop (1 Fast, 0 Original),
ms_steps (loop increments taken per second), ms_skipped (milliseconds skipped per second).

Build: `build.bat` (writes SHA256SUMS.txt).
On load: "X 3 Perf 1 point 9 point 4 ready. Walk: Cached. ... Keys: Fast. Hint on. Loop: Fast."

## Test (X01 home sector; walk Cached, keys Fast throughout)
1. 5 minutes standing still, no SETA (Loop: Fast).
2. Ctrl+Shift+F3 ("Loop: Original"): 5 minutes.
3. SETA on: 3 minutes, then Ctrl+Shift+F3 ("Loop: Fast"): 3 minutes.
4. SETA off. Then this build can stay running overnight (SETA on, as before).
