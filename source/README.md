# X3Perf 1.6: cached active-node list, measurement build

The game behaves exactly as with 1.5 (same walk modes, same math paths). 1.6 only measures
whether a cached list of the ~12,000 animating nodes would be safe and how much it would
save, before any version uses one. Design and research (incl. Ghidra 12.2): `DESIGN.md`.
History: top of `X3Perf.cpp` and `..\CHANGES.md`. Slerp*.cpp / Slerp.h / SlerpFast.inl /
X3PerfInject.cpp are unchanged from 1.5.

## Build
x86 Native Tools Command Prompt: `cd C:\X3Logs\X3Perf\1.6` then `build.bat`.
The build now also writes `SHA256SUMS.txt`.

## What you hear / see
On load: "X 3 Perf 1 point 6 ready. Walk: Replacement. Math: Auto, A V X. Census on."
Hotkeys as in 1.5 (Fn Lock on): Ctrl+Shift+F10 walk ORIGINAL <-> REPLACEMENT,
Ctrl+Shift+F11 math path, Ctrl+Shift+F8 math compare, Ctrl+Shift+F9 walk cycle.
The census only runs while the walk is in REPLACEMENT.

## Test plan
1. X01, 10 minutes at normal speed (fly around, dock, look at stations).
2. Same session, 10 minutes with SETA.
3. X10 (early game), 5 minutes normal + 5 minutes SETA.
4. If all is clean: a long run (e.g. overnight with SETA), like 1.3.1's.
Key numbers: `unexplained_changes` must stay 0; `cache_usable_frames` / `census_frames`
is how often a cache could be used; `projection_pass_ms_avg` vs `traversal_ms_avg` is the
projected saving.

## New log columns (X3Perf.log)
`census` (1 = active), `census_frames`, `cache_usable_frames` (cache would have been correct
and up to date), `rebuild_frames` (a change hook fired since the last walk: a full walk
would be needed), `same_frame_changes` (the list changed because of a hook that ran
during this very walk, e.g. a keyframe event), `unexplained_changes` (the list changed
and NO hook fired: a writer we have not found; details in X3Perf-cache.log),
`census_skipped`, `cache_size_avg`, `active_list_avg`, `change_hook_calls`,
`projection_frames`, `projection_pass_ms_avg`.

## X3Perf-cache.log
Every 60 s: per hook, total calls, calls during the walk, frames it forced a rebuild,
last caller address. Plus one line per uncovered change (first 200).
