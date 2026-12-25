# Releasing

## Versioning

MAJOR.MINOR.PATCH, all 1.x so far (research builds).

- **MINOR** (1.17, 1.18): a new feature or a new approach.
- **PATCH** (1.18.1, 1.18.2): one small change, a settings-only variant (for example the weekend
  build), or a measurement addition.
- A build that is made but never run keeps its number and says so in CHANGELOG.md (for example 1.9.3).

## One change per build

Each version differs from the previous one in one thing, so its test results have one cause. Even a
settings change gets its own version.

## Release folders

Every version lives in `C:\X3Logs\X3Perf\<version>\` with:

- sources (`X3Perf.cpp`, `src\*.inc`, `Slerp*`, `X3PerfInject.cpp`), `build.bat`, `X3Perf.ini`,
  `.clang-format` (a copy of the project's; build.bat lists it)
- `README.md`, a new one for each version (the copied one belongs to the previous version): title
  "X3Perf <version>: <what it is>"; "Built from <previous>. One change: ..."; why; settings in
  this folder's X3Perf.ini that differ from the player build; "Plan (written before the test)"
  with goal, hypothesis, confirm / stop / reject conditions, how long a run must be, and where
  the runs happen (in this folder until sealed, or sealed after the short check with the long run
  in a run folder; TESTING.md); and
  "Check on the laptop": the exact commands (build.bat, compare.bat with the expected verdict, the
  game test) and the pass conditions. All written before the build. It has no "Result" line to
  fill in later: results go in the seal line and CHANGELOG.md
- `HOTKEYS.txt`: the shortcuts of that build, with press counts
- built files (`X3Perf.dll`, `X3PerfInject.exe`) and `SHA256SUMS.txt`, both written by build.bat
- the logs of its test runs

A new folder starts as a copy of the previous version's folder without its built files
(`*.dll`, `*.exe`), logs (`*.log`, `*.csv`) and `SHA256SUMS.txt` (CONTRIBUTING.md, "Making a
change"). If the previous folder lacks `.clang-format`, copy it from `C:\X3Logs\X3Perf`.

### Version text

Every build names itself in several places; all are changed together, before the build:

| File | Where |
|---|---|
| `build.bat` | the first comment line, the `verify.bat` hint and the two header lines of SHA256SUMS.txt |
| `X3Perf.cpp` | the "Version ..." paragraph of the header and "Runtime text says ..." |
| `src\install.inc` | every "# X3Perf <version> ... session" log header (one per log file) |
| `src\driver.inc` | the spoken "ready" line ("1 point 19 point 31"); keep it short (speech buffer, KNOWN_ISSUES F-1) |
| `src\sysinfo.inc` | "# system summary (v<version>)" |
| `HOTKEYS.txt` | the title line and the paragraph naming this build and its spoken name |
| `README.md` | written new for each version (above); its title line is the commit message push-to-github.ps1 uses |
| `X3Perf.ini` | comments that name the builds changing a setting in their own folder (for example "1.19.25, ... and 1.19.31: WalkFallback=0 in this folder only"): add this version if it keeps that setting, or restore the default and leave the comment as it was |

`v<version>` notes beside code ("// v1.19.31: ...", "(v1.19.24)" in a log line) record when a
feature came in and are not changed. Check with a search for the previous version's number and
spoken name: only those notes should remain.

## Sealing

After testing:

0. Run `verify.bat <version>`: every file listed at build time must print OK (the README and
   HOTKEYS.txt included). Check that the list has every file build.bat names: a listed file that
   is missing is skipped without a message (KNOWN_ISSUES KI-7).
1. Append to `SHA256SUMS.txt` one seal line, then the SHA-256 of each final log and of any file
   added after the build. The seal line is a short record of the result, so the folder explains
   itself: `# Sealed YYYY-MM-DD after testing: <what the version is>. <each run: machine, start
   time, length, peak objects>. <the deciding numbers>. <safety totals>. <verdict; what comes
   next>. <files added after the build, if any.> SHA-256 of the logs:` (for example 1.19.30's). The logs are every
   `X3Perf*.log` (and `*.csv`, if any) in the folder after the last run. Each line has the same
   form as build.bat's: the lower-case SHA-256, two spaces, the file name
   (`certutil -hashfile X3Perf.log SHA256` prints the hash), Windows line endings. Then run
   `verify.bat <version>` again: all OK, logs included.
2. Record the result in CHANGELOG.md, ending with "Sealed YYYY-MM-DD". The row
   (`| 1.19.31 | \`C:\X3Logs\X3Perf\1.19.31\` | 2026-12-24 | <what it does> |`, newest at the
   bottom of the table) is added when the version is built, with
   "Status: built, test pending" (or the run in progress) at the end of the last column; at
   sealing that becomes "Status: **<result, conditions, confidence>** Sealed YYYY-MM-DD". Scratch
   folders get no row.
3. Never modify a sealed folder again. Corrections go into a new version. An open (unsealed) folder
   does not change either once built: README.md and HOTKEYS.txt are in SHA256SUMS.txt, so they are
   final before the build (the plan is written before the build, the result goes into the seal
   line and CHANGELOG.md). A file added after the build (for example a QUICKSTART.txt) is hashed
   in the seal block and named on the seal line. (2026-12-24: a result written into
   1.19.28-GOG's README after its build was taken out again before sealing.)
4. A version is sealed whatever its result: confirmed, rejected or stopped. A rejected idea also
   gets an experiment record (docs/experiments, from its template) and its ROADMAP status; a crash
   or a problem players could meet goes into docs/KNOWN_ISSUES.md.
5. Never run a sealed build from its own folder: its logs would grow and stop matching the seal. For
   an A/B, copy the folder (for example to `C:\X3Logs\X3Perf\ab-<date>\<version>`) and inject from
   the copy. (Lesson of 2026-12-14: an A/B run from the sealed 1.18.3 folder appended to its logs; the
   A/B part was moved to `ab-2026-12-14` and the sealed logs restored and re-verified.)

`verify.bat <version>` (in `C:\X3Logs\X3Perf`) checks every listed file and prints OK / CHANGED /
MISSING. `compare.bat <old> <new>` compares two builds' machine code (used for behaviour-neutral
releases, see TESTING.md). Versions 1.0-1.4 predate the "Sealed" line: their lists include their final logs.

**Run folders** (`overnight-<version>`, `ab-<date>`, `<version>-GOG-Overnight`, ...; their README
and checksum list: TESTING.md, "Run folders") are copies, never sealed: before the run they get their own README and a SHA256SUMS.txt of the copied
files; after it, the results in that README and a `# Closed YYYY-MM-DD` block with the SHA-256 of
each log and of the README with results (the README's pre-run hash then no longer matches, as
expected).

**A build that fails before its test** (does not compile, or crashes or stays off at injection
before any measurement) is fixed in the same folder, the one exception to Sealing point 3: correct the source, build again (build.bat
rewrites SHA256SUMS.txt) and say so in its CHANGELOG row and, if it was a crash, in
KNOWN_ISSUES.md "Fixed" ("same version, before testing", as 1.18.1, 1.18.3 and 1.19.5). Once a test
has run, every fix is a new version.

**Seal in order.** push-to-github.ps1 publishes every numbered folder up to the newest sealed
one, and an older folder without a seal line goes up as it is ("no seal line" in its commit). Seal
each numbered folder (or, for a build never run, add a seal line saying so) before a newer one is
pushed.

**Scratch folders** (a dry run of these steps, a throwaway test build) get a name with letters,
for example `x.x.x`, so the push script never takes them, and are deleted afterwards.

**Variant builds** for another executable (for example `1.19.28-GOG`) are versions like any other
(one change, tested, sealed), made from a copy of the Steam build with the owner's address-port
tools (not published) and named `<version>-<variant>`; they are not published by the push script, which only takes folders
named with digits and dots; they stay local until merged into a build for both (ROADMAP.md S-11).

## Publishing (repository)

Repository: https://github.com/StevenDeZalia/X3Perf. Published from the laptop with
`C:\X3Logs\push-to-github.bat` (runs `push-to-github.ps1`; both kept outside the project folder and
not uploaded), after each seal, like the flash-drive backup. The repository is built in its own folder, `C:\X3Logs\X3Perf-github`; the
version folders are only read.

- `source/` holds one version's files. Each version is one commit replacing `source/` with that
  version's files, dated by its seal date and tagged `v<version>`, so the history shows what every
  version changed (1.0 first). A folder newer than the newest sealed version waits until it is
  sealed.
- The top level holds the project documents, `docs/` and `scripts/` as they are now (one commit
  after the versions, updated on later runs).
- Left out: built files (DLL / EXE; to be attached to GitHub releases with their SHA-256), logs,
  map files, game files and saves, and the session logs and transcripts (`docs/sessions`, kept
  on the laptop and the flash drive only).
- `.gitattributes` stores every file byte-for-byte (`* -text`) so each `SHA256SUMS.txt` still
  matches after a clone.
- The script never force-pushes; if GitHub has commits the local copy lacks, it stops.

## Release downloads (GitHub Releases)

Not every version is a release: a player build is a version of its own (one change: its settings),
built from the current base, tested and sealed like any other (first: 1.19.27). After sealing:

1. The release files are made from the sealed folder, in `C:\X3Logs\releases\<version>\` (outside
   the project folder, so they are never committed):
   - `X3Perf-<version>.zip`: one folder `X3Perf-<version>` with `X3Perf.dll`, `X3PerfInject.exe`,
     `X3Perf.ini`, `HOTKEYS.txt`, `QUICKSTART.txt` (links back to the repository and its Releases
     page), `Get updates.url`, `LICENSE` and a `SHA256SUMS.txt` of those files (they match the
     sealed list).
   - `X3Perf-test-environment.zip` (optional, only when it changes): the benchmark saves and the
     x3perf test scripts with a README and checksums. The saves are not under the MIT licence.
   - `RELEASE-NOTES-<version>.md`: the text of the GitHub release, with the SHA-256 of each zip and
     of the DLL and EXE.
2. `push-to-github.bat` uploads the version (commit and tag `v<version>`).
3. On GitHub: Releases > Draft a new release > choose the tag `v<version>`, title
   "X3Perf <version>", paste the release notes, attach the zips, Publish.

## After sealing

1. Update the documents that report results, in this order:
   - CHANGELOG.md: the version's row (result, conditions, confidence, "Sealed YYYY-MM-DD");
   - docs/ROADMAP.md: the item's Result and Status, and the next step;
   - README.md: "Status" (latest builds), "Current work" (what was learned, what is next) and
     "Recent versions";
   - USAGE.md when a setting, default, shortcut or log file changes in the base or player build;
   - where the numbers change them: docs/PERFORMANCE.md (and the charts, `docs/images/make-charts.py`),
     docs/COMPATIBILITY.md, docs/KNOWN_ISSUES.md, docs/ARCHITECTURE.md (a design that is now
     built), a decision record (docs/decisions) or experiment record (docs/experiments).
   - Run folders used for the version: their results and `# Closed` block (above).
2. Back up: run `C:\X3Logs\sync-to-D.bat` with the flash drive in. It copies new and changed files
   only and appends to `C:\X3Logs\sync-to-D.log`; exit code 0-7 means success, 8 or more failure.
3. Publish with `push-to-github.bat` (above) when the change is ready to be public.

## Release checklist

Before the build:
- [ ] New folder copied from the previous version (no built files, logs or SHA256SUMS.txt;
      `.clang-format` present)
- [ ] One change from the previous version, described in its README (with the plan, written now),
      a CHANGELOG.md row ("Status: built, test pending") and the ROADMAP item's Test (written now)
- [ ] Version text changed in every place (above); X3Perf.ini comments and HOTKEYS.txt updated for
      any changed setting or control

Build and test:
- [ ] Builds cleanly; SHA256SUMS.txt written with every listed file
- [ ] `compare.bat <previous> <version>` gives the expected verdict
- [ ] Tested per TESTING.md (from a run folder if the folder is sealed); safety checks at zero

Seal and after:
- [ ] `verify.bat` all OK; seal block appended; `verify.bat` all OK again
- [ ] Results recorded with conditions and confidence (CHANGELOG, ROADMAP, README; others as
      needed)
- [ ] Backed up with sync-to-D.bat (exit code 0-7)
- [ ] Pushed with push-to-github.bat when ready
