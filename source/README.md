# X3Perf 1.3.1: where does the walk's time go?

1.3 showed REPLACEMENT is correct but not faster (5.446 vs 5.438 ms/frame on X01).
1.3.1 measures why: in REPLACEMENT it times the game's own per-node work (the
animation step for the ~12,300 active nodes) separately from the traversal.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.3.1` then `build.bat`.

## Hotkeys (laptop: turn on Fn Lock with Fn+Esc first)
- **Ctrl+Shift+F10**: toggle ORIGINAL <-> REPLACEMENT
- **Ctrl+Shift+F9**: cycle ORIGINAL -> COMPARE -> REPLACEMENT

## Mode cues (new)
- Sound: one **low** beep = ORIGINAL, one **high** beep = REPLACEMENT, **two** mid beeps = COMPARE.
  You also hear the current mode's beep once when X3Perf starts.
- Window title gets `[X3Perf: MODE]` (visible in the taskbar / Alt-Tab, or on screen if windowed).

## New log columns
| Column | Meaning |
|---|---|
| pernode_work_ms_avg | REPLACEMENT only: time in the game's per-node work per frame |
| traversal_ms_avg | REPLACEMENT only: walk time minus per-node work (tree walking + idle checks) |

## Test
X01, SETA off, camera still: inject, wait 60 s, Ctrl+Shift+F10 (high beep), 2 minutes, done.
