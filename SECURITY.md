# Security policy

## Supported versions

Security fixes go into the current player build on
[GitHub Releases](https://github.com/StevenDeZalia/X3Perf/releases) (1.19.27 as of 2026-12-24) and
the next release. The numbered research builds in the repository's history are not maintained.

| Version | Supported |
|---|---|
| Latest release on GitHub Releases | Yes |
| Older releases and research builds | No: update to the latest release |

## Reporting a vulnerability

Please report security problems privately, not in a public issue:

- Use **Report a vulnerability** on the repository's
  [Security tab](https://github.com/StevenDeZalia/X3Perf/security) (GitHub's private vulnerability
  reporting).
- Include the X3Perf version, what you found, how to reproduce it, and what an attacker could do with
  it. `X3Perf.log` from the run helps (it lists settings, CPU, Windows version and loaded modules, but
  no names or serial numbers).

This is a one-person hobby project, so everything here is best effort, with no guarantees:

- an acknowledgement within 7 days;
- an assessment within 30 days, and a fix in a new release as soon as practical for confirmed
  problems;
- please allow up to 90 days before you disclose a problem publicly, or less if a fix is released
  sooner.

Reporters are credited in the release notes unless they ask not to be.

Problems in the game itself (X3: Terran Conflict) belong to Egosoft, not to this project.

## What X3Perf does on your computer

So you can judge the risk, and so a report can show where X3Perf goes beyond this:

- **X3PerfInject.exe** finds the running `X3TC.exe` and loads `X3Perf.dll` from its own folder into
  that process (Windows' standard DLL-loading call, started in the game). It needs no administrator
  rights and touches no other process.
- **X3Perf.dll** changes code and data only inside the game's own memory, at addresses it checks byte
  by byte first; if a check fails, that feature stays off.
- **No network access.** Neither file opens a network connection or downloads anything. The
  `Get updates.url` file in a release is a plain link you open yourself.
- **Files written:** only X3Perf's own log files, in the DLL's folder (names set in `X3Perf.ini`). It
  reads the Windows version from the registry; it writes nothing to the registry and changes no game
  files or saves.
- Some antivirus programs flag any DLL injector. If yours does, check the download against the
  SHA-256 values in the release notes before you allow it.

## Safe downloads

Download X3Perf only from this repository's Releases page, and compare the zip's SHA-256 with the one
in the release notes (`certutil -hashfile X3Perf-<version>.zip SHA256` in a Command Prompt). Copies
from anywhere else may have been changed. The source is public, so you can also build the files
yourself (docs/BUILD.md).
