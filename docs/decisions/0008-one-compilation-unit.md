# 0008: One compilation unit, no link-time code generation

- **Status:** Accepted
- **Date:** 2026-12-14
- **Version:** 1.19.5 (tested in 1.19.6 and 1.19.7, both rejected)

## Context

Google's style guide expects each component as a separately compiled `.cc` file with its own `.h`.
Since 1.19.4, X3Perf's main DLL is split into 21 component files (`src\*.inc`) that `X3Perf.cpp`
includes in order, so the compiler still sees one file. Compiled separately, a small function in
one file could no longer be inlined into its caller in another, which costs time in hot code (cached
walk, key hints, collision scan). Link-time code generation (`/GL` + `/LTCG`) restores
cross-file inlining.

## Options considered

- Separate compilation with link-time code generation.
- Separate compilation without it, with the hot code kept together in one file.
- Separate compilation with link-time code generation for every file except the collision code.
- Keep one compilation unit (an exception to Google style).

## Decision

Keep one compilation unit and no link-time code generation; the main DLL stays as in 1.19.5.
Performance comes before full style compliance.

Evidence: 1.19.6 (LTCG on 1.19.5, still one file) and 1.19.7 (plus the collision state grouped into
one struct) were each tested in a 4-run A/B against 1.19.5 (alternating, back to back). Standing
still: no difference. Battles at 1,000 objects: collision pass +6.4% / +6.0%, frame +2.4% / +4.3%
(the pass mark was 2%). Map-file builds showed the collision loop itself unchanged and the cause not
found; grouping the data (1.19.7) did not remove it. Experiments E-12, E-13.

## Consequences

- The code keeps today's speed; 1.19.5 is the base for all further work.
- Files in `src\` depend on the ones before them and are not compiled on their own; ARCHITECTURE.md
  ("Source layout") and the FILE MAP in `X3Perf.cpp` say so.
- Revisit only with a reason to (for example a much larger code base); a split must show the same
  instructions in the hot functions (map-file compare) or pass an A/B like 1.19.6's.
