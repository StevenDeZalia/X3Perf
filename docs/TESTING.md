# Testing

## Principles

- Measure before changing anything; every fast path keeps the game's own path one keypress away.
- One change per build, so any difference has one cause.
- Before a test, the result that would confirm or reject the idea is written down: in the version
  folder's README ("Plan (written before the test)": goal, hypothesis, the confirm / reject
  conditions, and how long a run must be to decide) and in [ROADMAP.md](ROADMAP.md); afterwards the
  result goes beside it (ROADMAP, CHANGELOG.md and the seal line, not the README; see RELEASING.md).
- A new fast path runs in Shadow / Compare mode against the game's code before it is switched on,
  until its checks show zero disagreements over a large sample (typically hundreds of millions to
  billions of checked calls or pairs).
- Same conditions every run: same save, same spot, same view, no flying, no SETA unless stated.
- Every result is reported with its conditions, sample size and a confidence label.

## Test environment

| Item | Value |
|---|---|
| Machine | Dell Latitude 7430 (Intel 12th-gen hybrid, 2 P-cores + 8 E-cores, 12 threads; Intel Iris Xe graphics; game at 1600x900). Second machine for confirmation runs: a desktop (Core i9-13900KS, RTX 3090 Ti, game at 2560x1440); its results are compared within the desktop only |
| Power | Plugged in, Windows "Best performance" (in "Balanced", up to 44% of battle frames ran on E-cores) |
| Game | X3TC 3.4 Steam, script editor enabled ("modified"); the GOG release for GOG test builds (desktop) |
| Launcher | Automatic Quality Control **off** (it changes detail during a run); other settings as the player uses them. X3Perf.log records them at injection and on change ("game settings" line, from 1.19.28), so check that line rather than relying on memory |
| Saves | X01 (late game, home sector: ~54,000 scene nodes, ~450 collision objects) and X10 (early game) are read-only benchmark saves; slot 9 is for test saves; slots 11-13 are the game's autosaves; never overwrite X01 |

## Standard test procedure

Before a session: the laptop plugged in and in "Best performance", the x3perf scripts installed
in the game (scripts/README.md), the game restarted after any change to scripts or X3Perf.ini.
The standard procedure below is the short check every build gets first; the longer run its plan
calls for follows (Long-running tests, below).

1. Build the version (BUILD.md).
   For a change that should not alter instructions, or to see what did change, run
   `C:\X3Logs\X3Perf\compare.bat <previous> <new>` first (Behaviour-neutral changes, below).
2. Start the game, load X01, stand still in the home sector with a fixed view.
3. Run the injector from the version folder; wait for the "ready" announcement (it names the
   version, for example "1 point 19 point 31 ready").
4. Run `x3perf.3mindelay.battle` from the script editor: about 3 minutes of calm, then the battle
   (5 armed Titans against 2 Xenon K and 1 Xenon J, 20 km above the player) follow by themselves.
   Stay put and leave the view alone; let it play out (3-4 minutes). (Older builds: about 1 minute
   calm, then `x3perf.battle` by hand.)
5. For A/B: switch the feature with its shortcut during the session (or `ColABSeconds` for automatic
   switching), giving each mode comparable time.
6. Exit the game normally; the logs are final once the game has closed. Note any time the
   computer was used during the run (alt-tab), so those seconds can be left out. Logs are
   analysed, then the version is sealed (RELEASING.md).

A behaviour-neutral build (below) skips steps 2-6.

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
- Seconds when the game was not in front (alt-tab, the laptop in use) show as gaps in the
  per-second log and are left out of every comparison. Rankings and headline numbers come from
  overnight runs, not short checks.
- Slowest frames are reported beside averages (PERFORMANCE.md, "Smoothness"): until the log keeps a
  frame-time histogram (ROADMAP.md S-5), the slowest frame of each second, averaged, matched by
  object count, stands in for 1% lows.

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

Read the verdict on the `.text` line of each file, not the last line: the summary says "Machine
code (.text) differs." whenever any section changes size, even when `.text` reads SAME
INSTRUCTIONS (KNOWN_ISSUES KI-8; seen 2026-12-24 with 1.19.30 vs a build whose shorter version text
made `.rdata` 64 bytes smaller). `.rdata` and `.reloc` changing size or bytes is expected when text
or data changes.

A version-text change alone already moves data: text of another length shifts the strings after
it, and every instruction that uses them changes address. Dry run x.x.x (2026-12-24, 1.19.31 with
only the version text changed): .text 3,253 bytes different, .rdata 8,226, verdict "SAME
INSTRUCTIONS (69768); some global variables are at different addresses". Earlier builds with
version text of the same length (1.19.1, 1.19.4) kept .text identical. So for a behaviour-neutral
release, either keep the new version text the same length as the old, or expect this verdict and
run the short A/B.

## Pass / fail criteria for a release

All safety checks at zero over the test; no crash; the measured effect matches the expectation or
the difference is explained; results recorded in CHANGELOG.md.

## Long-running and unattended tests

| Test | Script | Duration | Checked afterwards |
|---|---|---|---|
| Overnight | `x3perf.battleloop-16hour` (battle every 10 min, survivors removed after 5 min, 96 rounds) | 16 h | Safety counters, on/off by object count, drift |
| Weekend | `x3perf.battleloop-72hour` (432 rounds) | up to 72 h | Same |

Laptop plugged in, "Best performance", sleep disabled. Automatic A/B switches every 210 s:
`ColABSeconds=210` (collision), `AllABSeconds=210` (all features, 1.19.23), `WalkFallbackAB=210`
(walk fallback, 1.19.24 on); the ini is read at injection, so restart the game after editing it.

**Is a shorter run enough?** A long run may be cut short (for example to one hour) only by rules
written before the run (in the run folder's README): a minimum sample (for example 10,000 compared
rebuild frames at 800+ objects), enough cases of any rare event to judge (for example 10 lines of
it), and no result within 20% of its limit. Otherwise the run continues. Rare events and drift over
a long session are only covered by a long run, so a cut-short run is followed by a long run of the
next build that depends on it.

**Where a version's runs happen** (decided in its plan, before the build):
- in its own folder while it is unsealed (1.19.31): the short check and the long run both write
  there, every session appended with its own header line, and all of it becomes the seal logs;
  nothing else is run from that folder; or
- seal after the short check, then run the long run in a run folder (1.19.30 and
  overnight-1.19.30).

**Checks during a run.** The logs can be read while the game runs (copies taken from the folder)
to see whether a run can stop early; it stops early only by the rules written before it. To stop
a long run, exit the game normally (the battle loop script ends with it); no further session goes
into that folder.

**Run folders.** A long or repeated run never uses a sealed folder: copy the sealed files to
`overnight-<version>` (or `overnight-<version>-desktop`, `<version>-GOG-Overnight`, `ab-<date>`),
replace the README with one describing the run, and write a SHA256SUMS.txt of the copied files
before starting.
- Copied: at least X3Perf.dll, X3PerfInject.exe, X3Perf.ini and HOTKEYS.txt (the sources too, if
  wanted); never the logs or the sealed SHA256SUMS.txt.
- The README: title (the run, the version, the start date); "Not a release. A copy of the sealed
  <version>" and which files are identical to its list; the settings (the copied X3Perf.ini, or
  what was changed for the run and why); "What it decides (written before the run)": the
  confirm / reject conditions and, if it may be cut short, the rules for that; the procedure (save,
  script, what to listen for, what to send back).
- SHA256SUMS.txt: a first line `# <folder> - copy of sealed <version> (...). Written YYYY-MM-DD
  before the run.`, then one line per copied file and the README, in build.bat's form.
- Afterwards: the results go into that README (with the times, length, sample sizes and the
  verdict), and a block `# Closed YYYY-MM-DD after the run: <length>, <verdict> (README results).`
  with the SHA-256 of each log and of the README with results is appended (RELEASING.md).

**Second machine (desktop).** The run folder is copied to the desktop (by the flash drive) at the
same path under `C:\X3Logs\X3Perf`, run there by the same procedure, and its logs copied back into
the laptop's folder before closing it. Desktop numbers are compared only with desktop numbers.

## Test assets

In-game MSCI scripts with sources in [scripts/](../scripts/) (see its README). New script files appear
in the game only after a full game restart.

## After a test

Logs are analysed (safety totals, matched comparisons, anomalies), the result goes into
CHANGELOG.md, and the version folder is sealed with the final logs' checksums.
