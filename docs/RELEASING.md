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

- sources (`X3Perf.cpp`, `Slerp*`, `X3PerfInject.cpp`), `build.bat`, `X3Perf.ini`
- `README.md`: what changed and how to test it
- `HOTKEYS.txt`: the shortcuts of that build, with press counts
- built files (`X3Perf.dll`, `X3PerfInject.exe`) and `SHA256SUMS.txt`, both written by build.bat
- the logs of its test runs

## Sealing

After testing:

1. Append to `SHA256SUMS.txt`:
   `# Sealed YYYY-MM-DD after testing: final logs added below.` followed by the SHA-256 of each final
   log, and of any file added after the build (noted on the same line).
2. Record the result in CHANGELOG.md, ending with "Sealed YYYY-MM-DD".
3. Never modify a sealed folder again. Corrections go into a new version. Open (unsealed) folders may
   still receive documentation files such as `HOTKEYS.txt`.
4. Never run a sealed build from its own folder: its logs would grow and stop matching the seal. For
   an A/B, copy the folder (for example to `C:\X3Logs\X3Perf\ab-<date>\<version>`) and inject from
   the copy. (Lesson of 2026-12-14: an A/B run from the sealed 1.18.3 folder appended to its logs; the
   A/B part was moved to `ab-2026-12-14` and the sealed logs restored and re-verified.)

`verify.bat <version>` (in `C:\X3Logs\X3Perf`) checks every listed file and prints OK / CHANGED /
MISSING. `compare.bat <old> <new>` compares two builds' machine code (used for behaviour-neutral
releases, see TESTING.md). Versions 1.0-1.4 predate the "Sealed" line: their lists include their final logs.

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

## Release checklist

- [ ] One change from the previous version, described in its README and CHANGELOG.md
- [ ] Builds cleanly; SHA256SUMS.txt written
- [ ] HOTKEYS.txt updated for any changed control
- [ ] Tested per TESTING.md; safety checks at zero
- [ ] Results recorded with conditions and confidence
- [ ] Sealed
