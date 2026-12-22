# Architectural decision records

One file per significant decision: `NNNN-short-title.md`, numbered in order (template:
`0000-template.md`). A reversed decision is marked **Superseded by NNNN**, not deleted.
Records 0001-0007 were written on 2026-12-14 from the project history.

| No. | Title | Status | Date |
|---|---|---|---|
| [0001](0001-in-memory-patching.md) | Patch in memory from an injected DLL, with byte-signature checks | Accepted | 2026-12-07 |
| [0002](0002-sealed-version-folders.md) | One folder per version, sealed with logs and checksums | Accepted | 2026-12-08 |
| [0003](0003-cached-walk.md) | Cached active-node walk with periodic safety walks | Accepted | 2026-12-08 |
| [0004](0004-fast-rotation-maths.md) | Fast rotation maths with differences up to 1/65536 | Accepted | 2026-12-08 |
| [0005](0005-trusted-order-collision.md) | Trusted-order collision skipping | Accepted | 2026-12-11 |
| [0006](0006-controller-cache.md) | Remember "no controller" for one second | Accepted | 2026-12-11 |
| [0007](0007-no-cpp-exceptions.md) | No C++ exceptions; SEH only around game-memory reads | Accepted | 2026-12-14 |
| [0008](0008-one-compilation-unit.md) | One compilation unit, no link-time code generation (performance exception to Google style) | Accepted | 2026-12-14 |
| [0009](0009-walk-fallback.md) | Use the game's own walk while most frames rebuild the cache | Accepted | 2026-12-21 |
