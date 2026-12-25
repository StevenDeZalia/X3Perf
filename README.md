# X3Perf

Performance patches for **X3: Terran Conflict 3.4 (Steam)**, loaded into the running game as a DLL.
The game's EXE and data files are never modified on disk. Every patch first checks the exact bytes
it replaces and stays off if they don't match. Every faster path was checked against the game's own
code, over billions of calls, before it was switched on.

Not affiliated with or endorsed by Egosoft. X3: Terran Conflict is Egosoft's game; this repository
contains none of its files.

## About this project

X3Perf is a personal project, and the first one of this size I have taken on. It is built the way
I have always worked: every change goes into its own numbered version folder on my own computer,
is tested there and sealed with its logs, and only then is copied here. That is still how it is
built today, so this repository is a published copy of the work rather than the place where it
happens, and its history arrives in batches. I only started documenting the project properly once
it showed real gains on both a low-power laptop and a high-end desktop, and I am still learning how
to run a public project well. Please be patient with it. Feedback on the code, the documents or how
the project is organised is very welcome as a GitHub issue.

## Where to start

- **Playing:** download the zip from the [Releases page](https://github.com/StevenDeZalia/X3Perf/releases), then
  [USAGE.md](USAGE.md) (settings, shortcuts, logs) and
  [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) (what it runs on).
- **Building or changing it:** [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md),
  [docs/BUILD.md](docs/BUILD.md) and [CONTRIBUTING.md](CONTRIBUTING.md).
- **Reviewing the work:** [docs/ROADMAP.md](docs/ROADMAP.md) (every idea with its hypothesis, test
  and result), [docs/PERFORMANCE.md](docs/PERFORMANCE.md) and [CHANGELOG.md](CHANGELOG.md).

## Performance at a glance

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/fps-dark.png">
  <img alt="Frame rate with the game's own code vs X3Perf on two computers. Laptop (Core i7-1265U, Iris Xe, 1600x900): calm flight 79 to 100 fps (+26%), big battles (1,000+ objects) 46 to 52 fps (+13%), very big battles (1,200+ objects) 43 to 50 fps (+15%), the battle figures with the walk fallback. Desktop (Core i9-13900KS, RTX 3090 Ti, 2560x1440): calm flight 144 to 197 fps (+37%), big battles 76 to 89 fps (+18%), very big battles 67 to 78 fps (+16%), the battle figures with the walk fallback" src="docs/images/fps-light.png">
</picture>

What each feature saved, milestone by milestone: [docs/PERFORMANCE.md](docs/PERFORMANCE.md#what-each-milestone-saved).

## Status

Research and testing builds, developed on a laptop and also measured on a desktop (see [COMPATIBILITY.md](docs/COMPATIBILITY.md)). A
ready-to-run player build is on the [Releases page](https://github.com/StevenDeZalia/X3Perf/releases).

| | Version | Date | Notes |
|---|---|---|---|
| **For players** | 1.19.27 | 2026-12-22 | The code of 1.19.24 with player settings; download from [Releases](https://github.com/StevenDeZalia/X3Perf/releases) |
| **Base for further work** | 1.19.24 | 2026-12-18 | 1.19.22 plus the walk fallback (on by default since 2026-12-21) |
| **Latest measurement build** | 1.19.31 | 2026-12-24 | Patched-cache builder in shadow (confirmed), not a base |
| **Longest test** | 1.18.2 | 2026-12-11 | 65.7-hour unattended battle run, 0 safety failures |

Do not use 1.19.6 or 1.19.7 as a base (link-time code generation, rejected; decision 0008).

### Current work: cache rebuilds in big battles ([ROADMAP.md](docs/ROADMAP.md), R-6)

- **The problem:** in battle, most frames (57-84% at 800+ objects) rebuild the cached walk with a
  full walk, which costs about 3 ms per frame.
- **Step 1b, done:** the walk fallback (1.19.24) uses the game's own walk while most frames
  rebuild. Battle frames 6.6-10% faster at 1,000+ objects; calm unchanged.
- **Step 2, being measured:** update the cache instead of rebuilding it.
  - 1.19.25: re-walking only the changed roots always gives the right nodes, in about 0.18 ms.
  - 1.19.26: with the root lists read too, 99.75% of battle rebuild frames were predicted exactly
    overnight, at about 1.4 ms.
  - 1.19.29: the same order predicted without reading the lists: 99.69% exact over a 16-hour run,
    at about 0.23 ms. Confirmed.
  - 1.19.30: is a live patched frame safe and worth it? About 2.9 ms instead of 7.8 ms per rebuild
    frame at 800+ objects, and the roots it would miss are one kind that can be detected. Confirmed.
  - 1.19.31: the code that builds the next cache without a full walk, run in shadow for 11 hours
    against the full rebuild: always complete where it matters, about 3.4 ms instead of 8.3 ms per
    rebuild frame at 800+ objects. Confirmed.
  - Next, 1.19.32: patched frames live, checked against the full walk. Expected to make battle
    frames both faster and more even (the slowest frames are where X3Perf is weakest today; see
    [PERFORMANCE.md](docs/PERFORMANCE.md#smoothness-the-slowest-frames-rough-from-existing-logs-2026-12-24)).

### Recent versions

| Version | Date | What | Result |
|---|---|---|---|
| 1.19.31 | 2026-12-24 | Patched-cache builder in shadow (measurement) | Confirmed overnight: patched walk 41% of the full walk, 0 mismatches where safety depends on it |
| 1.19.30 | 2026-12-24 | Patch shadow: roots missed, walk time by kind (measurement) | Confirmed: patched frame estimated at 37% of the full walk (saving 4.9 ms per rebuild frame) |
| 1.19.29 | 2026-12-23 | Root order without reading the lists (measurement) | Confirmed overnight: 99.69% exact at 800+ objects, about 0.23 ms |
| 1.19.28 | 2026-12-23 | Game settings in X3Perf.log | Kept: testers' logs now show the launcher and in-game settings |
| 1.19.27 | 2026-12-22 | Player build (1.19.24 code, player settings, quick start) | First download on GitHub Releases; 0 safety failures |
| 1.19.26 | 2026-12-22 | Patch shadow with the root lists (measurement) | 99.75% exact at 800+ objects overnight |
| 1.19.25 | 2026-12-21 | Patch shadow (measurement) | Nodes always right; 39.7% exact overall (root lists not read) |
| 1.19.24 | 2026-12-18 | Walk fallback | Kept: battle frames 6.6-10% faster at 1,000+ objects |
| 1.19.23 | 2026-12-17 | Whole-mod A/B (measurement) | +26% frame rate calm, +5 to +7% in battles |
| 1.19.22 | 2026-12-17 | System summary at the top of X3Perf.log | Kept; base until 1.19.24 |
| 1.19.19 | 2026-12-17 | Why the cache rebuilds (measurement) | New objects, destroys and list sorts cause 99.8% of rebuilds |
| 1.19.15 | 2026-12-16 | Preshader skip on by default | Battle frames about 1.9% faster |
| 1.19.11 | 2026-12-15 | D3DX lookup cache | Kept |

Full history: [CHANGELOG.md](CHANGELOG.md).

## What it does

| Area | Change | Measured effect (7430 laptop, home sector of a late-game save) |
|---|---|---|
| Scene / animation walk | Cached list of the nodes that actually animate; idle roots skipped; keyframe-search hints and prefetch | Walk ~4.95 -> ~2.5 ms per frame (about -48%) |
| Rotation maths | SSE2 / AVX+FMA version of the game's x87 rotation interpolation, chosen by CPU | -12.8% walk time; results within 1/65536 of the game's |
| Collision / proximity pass | Pairs the game would certainly reject are skipped, using an order the game was shown never to change mid-pass | Pass -33% calm, -45 to -50% in battle; frame -5 to -9% in big battles |
| Controller polling | "No controller" answered for 1 s instead of asking Windows every frame | ~0.2 ms per frame |
| Measurement | Frame timing, sampling profiler, collision and shot counters, logs | (tools) |

Overall, measured in one matched 18-hour run (overnight-1.19.23) against the game's own code: about
+26% frame rate calm (79 -> 100 fps) and +5 to +7% in battles (52 -> 56 fps at 600+ objects). In big
battles the gain was mostly the collision pass, because the cached walk cost a little more than the
game's walk there. 1.19.24's walk fallback (overnight-1.19.24, 67 h) fixes that: battle frames a
further 6.6-10% faster at 1,000+ objects, calm unchanged (ROADMAP.md C-6). Details: [PERFORMANCE.md](docs/PERFORMANCE.md).

## Principles

- **Measure first.** No change without a measurement showing the cost.
- **Preserve the game's behaviour.** Faster must not mean different.
- **Prove before switching on.** New paths run in shadow / compare mode against the game's code first.
- **Check before patching, fall back on doubt.** Signature checks at start-up; periodic safety checks
  while running; any failure returns that feature to the game's own code.
- **One change per build; every tested build sealed** with its logs and checksums.

Details: [CONTRIBUTING.md](CONTRIBUTING.md).

## Requirements

- X3: Terran Conflict 3.4, Steam version (X3TC.exe SHA-256
  `17584e3947f388fe513670c70b24fcc35e6ce55f7e48eac38ef93c1c612426b4`).
- Windows: tested only on Windows 11. It uses ordinary Windows functions, so Windows 10 and older
  versions may work, but they have not been tested.
- Any x86 CPU (SSE2 / AVX paths are used only when the CPU and Windows support them).
- To build: Visual Studio (MSVC), x86 Native Tools Command Prompt. See [BUILD.md](docs/BUILD.md).

## Installation

Download the latest zip from the [Releases page](https://github.com/StevenDeZalia/X3Perf/releases)
and unzip it anywhere (its `QUICKSTART.txt` has the details), or build a version folder yourself
(see [BUILD.md](docs/BUILD.md)). Then:

1. Start the game from Steam as usual and load a save.
2. Run `X3PerfInject.exe` from the unzipped (or version) folder. It finds the running game and loads `X3Perf.dll`
   from the same folder. Nothing on disk is changed.
3. A voice announces "X 3 Perf ... ready" with the active settings. Logs appear in that folder.

Closing the game removes X3Perf. Saves made with it load normally in an unmodified game (checked
2026-12-08).

## Quick start

Default settings are the tested ones. Keyboard shortcuts (Ctrl+Shift+function keys) switch each
feature between its fast path and the game's own code. See [USAGE.md](USAGE.md) and the
`HOTKEYS.txt` in each version folder.

## Support

X3Perf is a personal research project, and support is best-effort. Questions and problem reports
are welcome as GitHub issues, but there is no promise of a reply, a fix or a schedule, and X3Perf
comes with no warranty (see [LICENSE](LICENSE)). A good report gives the version, `X3Perf.log`
from the version folder, what you did and when, and for a crash the Windows crash report; see
[CONTRIBUTING.md](CONTRIBUTING.md#reporting-issues).

## Documentation

| Document | What it covers |
|---|---|
| [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) | How it is built: hooks, addresses, safety checks |
| [docs/GAME_FUNCTIONS.md](docs/GAME_FUNCTIONS.md) | The game's functions and data in plain English (addresses, what they do, confidence), with a symbol file for Ghidra |
| [docs/STYLE_GUIDE.md](docs/STYLE_GUIDE.md) | Development standards |
| [docs/BUILD.md](docs/BUILD.md) | Building from source |
| [USAGE.md](USAGE.md) | Settings, shortcuts, logs |
| [docs/TESTING.md](docs/TESTING.md) | How changes are tested |
| [docs/PERFORMANCE.md](docs/PERFORMANCE.md) | Measured results |
| [docs/COMPATIBILITY.md](docs/COMPATIBILITY.md) | What it runs on |
| [CHANGELOG.md](CHANGELOG.md) | Version history (1.19 on; earlier versions in [docs/changelog-1.0-1.18.md](docs/changelog-1.0-1.18.md)) |
| [docs/RELEASING.md](docs/RELEASING.md) | Version folders, sealing, checksums |
| [docs/KNOWN_ISSUES.md](docs/KNOWN_ISSUES.md) | Open problems |
| [docs/ROADMAP.md](docs/ROADMAP.md) | Goals, hypotheses, tests and results; what is next |
| [CONTRIBUTING.md](CONTRIBUTING.md) | How to work on it |
| [docs/decisions/](docs/decisions/) | Why the main design choices were made |
| [docs/experiments/](docs/experiments/) | What was tried and did not work |
| [scripts/](scripts/) | In-game test scripts |

## Licence

MIT licence: see [LICENSE](LICENSE). You may use, copy, change and share X3Perf, including in
other projects, as long as the copyright notice and licence text stay with it. The licence covers
X3Perf's own code and documents only; X3: Terran Conflict and its files belong to Egosoft.

## Acknowledgements

- [RELATED.md](docs/RELATED.md): other projects on the same engine (x3-modern, x3kc, X3 Engine Reconstruction, X3 Engine Rewrite). Used as references
  and cross-checks only; nothing from them is treated as fact until confirmed on TC 3.4.
- Ghidra (NSA) for disassembly; Windows Performance Recorder for early traces.
