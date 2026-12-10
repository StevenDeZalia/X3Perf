# X3Perf 1.12: cheaper bookkeeping on full walks

Two battle profiles (1.11.1, 1.11.2) showed X3Perf's own "tree" table costing ~2.2 ms per frame
at the battle peak: every visited node (~58,000) went into a 2 MB table on every full walk, only
so that a short list of pending nodes could later ask "was I in the scene?". 1.12 checks just the
pending nodes (a small table plus an 8 KB filter). Game behaviour unchanged; when unsure, a
pending node is kept (which can only make the cache more careful).

Ctrl+Shift+F1 cycles Pending: new -> check -> old.
- new (default): the 1.12 check.
- check: the 1.11 table decides; the new check is compared. pend_unsafe must stay 0
  (pend_extra_kept > 0 is allowed: those are kept to be safe).
- old: exactly 1.11.
Also: the loaded modules are listed at the start of X3Perf.log and in X3Perf-profile.log, so
system DLL addresses in the profile can be named. Profiler stays on (as 1.11.2).

On load: "X 3 Perf 1 point 12 ready. ... Pending: new."
New log columns (end of line): pend_mode, pending, pend_pruned, pend_unsafe, pend_extra_kept.

Test (same as before: stay put, same view):
1. Load the pre-battle save, wait ~1 minute, run x3perf.battle once, ~2 minutes of battle.
2. Optional A/B: reload, Ctrl+Shift+F1 twice ("Pending: old"), same battle.
3. Optional check: Ctrl+Shift+F1 once from new ("Pending: check") during a battle.
