# Contributing

## Working principles

1. **Measure first.** No optimisation without a measurement showing the cost (profile, timer).
2. **Preserve the game's behaviour.** A fast path must give the game the same results (or, for the
   rotation maths, differences no larger than the game's own 1/65536 step, documented).
3. **Prove before switching on.** New paths run in Shadow / Compare mode against the game's code
   until the checks show zero disagreements over a large sample.
4. **Check before patching, fall back on doubt.** Byte signatures at start-up; runtime safety checks;
   any failure returns that feature to the game's code.
5. **One change per build.**
6. **Record failures** in docs/experiments/ and CHANGELOG.md.
7. **Label confidence** (CONFIRMED / HIGH / MEDIUM / LOW); say when an earlier explanation was wrong.
8. **Outside data is a reference** (other projects, CPU manuals) until confirmed on TC 3.4.
9. **Never modify a sealed version.**
10. **Never ship game files or saves.**

## Before you start

Read README.md, ARCHITECTURE.md and TESTING.md. Build a version per BUILD.md and run the standard
test once to see the logs.

## Making a change

1. Copy the previous version of the line of work to a new version number, without its built
   files, logs and SHA256SUMS.txt (RELEASING.md, "Release folders"; include `.clang-format`).
   Which one: normally the newest version, once its result is in; its README's plan names the
   build that follows a confirmed result (for example 1.19.31's "Confirm" names 1.19.32). Do not
   build on a version whose test is still running or failed. A player build starts from the
   "Base for further work" in README.md ("Status").
2. Change the version text in every place it appears (RELEASING.md, "Version text").
3. Make one change, in the component file it belongs to (`src\*.inc`, see the file map at the top
   of `X3Perf.cpp`). Describe it in the folder's README.md, with the plan and its confirm / reject
   conditions written before the build (TESTING.md), and in CHANGELOG.md (not in source comments);
   update `X3Perf.ini` comments and `HOTKEYS.txt` for any control. Both files are hashed by
   build.bat and do not change after the build. The copied `X3Perf.ini` holds the previous
   build's test settings (for example `WalkFallback=0` in the patch-shadow builds): decide which
   this build's test needs, and name in the README any that differ from the player build.
4. New hook sites: add a byte signature check and a named address constant with a comment.
5. New text buffers: cut text to fit (see the 1.18.1 crash).
6. Build, test (TESTING.md), seal and update the documents (RELEASING.md, "Sealing", "After
   sealing" and the release checklist).

## Code standards

See [STYLE_GUIDE.md](docs/STYLE_GUIDE.md).

## Testing requirements

See [TESTING.md](docs/TESTING.md). A change is complete when its safety checks read zero over the test and
its result is recorded.

## Review

One owner today. A reviewer checks: the signature checks, the fallback path, the shadow evidence,
and that the measurement supports the claim.

## Licence of contributions

X3Perf is under the MIT licence ([LICENSE](LICENSE)). By contributing, you agree that your
contribution is licensed under the same terms.

## Reporting issues

Include the version, `X3Perf.log` (its header lists settings, CPU and loaded modules), what you did
and when, and for crashes the Windows crash report (`Report.wer`).
