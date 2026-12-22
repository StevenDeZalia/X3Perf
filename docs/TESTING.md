# Testing

## Principles

- Measure before changing anything; every fast path keeps the game's own path one keypress away.
- One change per build, so any difference has one cause.
- Before a test, the result that would confirm or reject the idea is written in
  [ROADMAP.md](ROADMAP.md); afterwards the result goes beside it.
- A new fast path runs in Shadow / Compare mode against the game's code before it is switched on,
  until its checks show zero disagreements over a large sample (typically hundreds of millions to
  billions of checked calls or pairs).
- Same conditions every run: same save, same spot, same view, no flying, no SETA unless stated.
- Every result is reported with its conditions, sample size and a confidence label.

## Test environment

| Item | Value |
|---|---|
| Machine | Dell Latitude 7430 (Intel 12th-gen hybrid, 2 P-cores + 8 E-cores, 12 threads; Intel Iris Xe graphics) |
| Power | Plugged in, Windows "Best performance" (in "Balanced", up to 44% of battle frames ran on E-cores) |
| Game | X3TC 3.4 Steam, script editor enabled ("modified") |
| Saves | X01 (late game, home sector: ~54,000 scene nodes, ~450 collision objects) and X10 (early game) are read-only benchmark saves; slot 9 is for test saves; slots 11-13 are the game's autosaves; never overwrite X01 |

## Standard test procedure

1. Build the version (BUILD.md).
2. Start the game, load X01, stand still in the home sector with a fixed view.
3. Run the injector from the version folder; wait for the "ready" announcement.
4. Calm: about 1 minute.
5. Battle: run `x3perf.battle` from the script editor (5 armed Titans against 2 Xenon K and 1 Xenon J,
   20 km above the player). Stay put; let it play out (3-4 minutes).
6. For A/B: switch the feature with its shortcut during the session (or `ColABSeconds` for automatic
   switching), giving each mode comparable time.
7. Exit the game; logs are analysed, then the version is sealed (RELEASING.md).

## Comparison method

- A/B within one session (switching the feature), never across sessions alone.
- Collision results are matched by object count (100-object bins), because battles differ run to run.
- Frame rate drifts a few fps even standing still, so walk / pass times in milliseconds are the
  primary measure; fps is secondary.
- Profiles are a guide, not a measure (the sampler wakes on a 1 ms timer and can over-weight code).
- Comparing two builds (when the feature cannot be switched within one session): run them in
  alternating order, back to back in one sitting (A, B, B, A), with the battle started at a fixed
  time after injecting (a timer). Battle timings of the same build differed up to 14% between
  morning and afternoon sessions on 2026-12-14, so results from different sittings are not compared.
- Build-setting changes (optimisation flags, link-time code generation) change machine code like
  source changes do, and are tested the same way (1.19.6).

## Safety and correctness checks

| Check | Pass condition | Log |
|---|---|---|
| Cache safety walks | `safety_failures` = 0 (any failure turns the cache off) | X3Perf.log |
| Cache compare | 0 UNCOVERED, 0 stack / parent mismatches | X3Perf.log, X3Perf-cache.log |
| Collision shadow | `model_unsafe`, `snap_unsafe`, refresh unsafe = 0; order differences only tail additions | X3Perf.log |
| Pending check | `pend_unsafe` = 0 | X3Perf.log |
| Key hints | 0 key mismatches in KeyCompare | X3Perf-cache.log |
| Maths | Differences never more than 1 unit (1/65536) | X3Perf-compare.log |
| Controller | `would_be_wrong` = 0, `failed_call_wrote_state` = 0 | X3Perf-input.log |
| Stability | No crash; no unexplained gaps in the per-second log | X3Perf.log |
| Save health | A save made under X3Perf loads and plays in an unmodified game | Manual |

## Behaviour-neutral changes

Comment, formatting, renaming or file-layout changes are checked with `compare.bat <old> <new>`
instead of a game test: the machine code must be the same instructions (addresses normalised).
It runs from any prompt (it finds `dumpbin` through Visual Studio's `vswhere`). Its verdicts:
- byte-identical, or "SAME INSTRUCTIONS, different order" (1.19: two `std::sort` copies moved):
  no game test needed;
- "SAME INSTRUCTIONS; some global variables are at different addresses" (1.19.1: renaming globals
  moved 34 of 931): logic unchanged, but run a short back-to-back A/B against the previous build
  (copied out of its sealed folder) before sealing;
- "instructions DIFFER": test like any other change.

## Pass / fail criteria for a release

All safety checks at zero over the test; no crash; the measured effect matches the expectation or
the difference is explained; results recorded in CHANGELOG.md.

## Long-running and unattended tests

| Test | Script | Duration | Checked afterwards |
|---|---|---|---|
| Overnight | `x3perf.battleloop-16hour` (battle every 10 min, survivors removed after 5 min, 96 rounds) | 16 h | Safety counters, on/off by object count, drift |
| Weekend | `x3perf.battleloop-72hour` (432 rounds) | up to 72 h | Same |

Laptop plugged in, "Best performance", sleep disabled. `ColABSeconds=210` gives the automatic A/B.

## Test assets

In-game MSCI scripts with sources in [scripts/](../scripts/) (see its README). New script files appear
in the game only after a full game restart.

## After a test

Logs are analysed (safety totals, matched comparisons, anomalies), the result goes into
CHANGELOG.md, and the version folder is sealed with the final logs' checksums.
