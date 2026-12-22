# Experiments that did not work

Approaches tried and not kept (or kept with no gain), so nobody repeats them blindly. Full numbers
are in [CHANGELOG.md](../../CHANGELOG.md) under the version and in its "Failed experiments" section.

| No. | What was tried | Version | Outcome | Lesson |
|---|---|---|---|---|
| E-1 | Exact replacement walker skipping idle nodes, with sibling prefetch | 1.2 / 1.3 | Correct (161,916 frames, 0 mismatches) but no faster: 5.446 vs 5.438 ms | Fewer instructions is not less time when the walk is memory-bound; the traversal had to go (led to the cache, 0003) |
| E-2 | First cached walk (1.7.5) | 1.7.5 | Correct but slower (4.96 vs 4.69 ms) | Per-root lookups into a 2.3 MB table missed the CPU cache; fixed with prefetch (1.7.6) and a bit filter (1.8.1) |
| E-3 | Keyframe-search hints alone | 1.9 | 99.4% of searches avoided, identical results, no measurable gain | The search waited on memory; the hint only paid off once the key data was prefetched (1.9.1) |
| E-4 | Millisecond event loop shortcut | 1.9.4 | Exact, negligible gain (~25 steps per frame) | Measure how often code runs before optimising it; kept (harmless; may matter in cutscenes) |
| E-5 | Prefetch distance 3 / 6 / 10 / 16 | 1.9.7 | No difference | The cost was the number of lines requested per node, not their timing |
| E-6 | Keeping the game thread on P-cores ("Best performance") | 1.11 | E-core share 44% -> 4%, same work per frame at matched load | Where the thread runs mattered less than the work it does |
| E-7 | Profile-based gain projection for 1.12 | 1.12 | Projected ~2 ms, measured ~0.7 ms | Profile samples included work the change did not remove; project from what is removed |
| E-8 | Shadow pair filter's first measurements | 1.14 / 1.14.1 | 415 / 1,600 false "stale" reports | Measuring artefacts: log the first cases in full before changing the design |
| E-9 | Collision skipping by following live pointers | 1.15 - 1.15.3 | Calm slower than the game; battles -5 to -16% | Dependent pointer loads were the floor; trusting a proven order (0005) removed them |
| E-10 | Hand-off cost blamed for 1.17's flat calm result | 1.17 / 1.17.1 | Hand-offs made cheaper, calm still flat | The explanation was wrong: the profile (1.17.2) showed X3Perf's own scan cost; compact records fixed it (1.17.3) |
| E-11 | 1.18.1 first build | 1.18.1 | Crashed the game at injection (c0000409) | Longer spoken text overflowed a 200-character buffer; every growing text buffer needs truncation, not just a size. The Windows crash report named the module and offset directly |
| E-12 | Link-time code generation (`/GL` + `/LTCG`), to keep cross-file inlining for separate compilation | 1.19.6 | Standing still unchanged; battles at 1,000 objects collision +6.4%, frame +2.4% (4-run A/B) | Build settings change machine code; test them like code. Kept one compilation unit (0008) |
| E-13 | Skip-pass globals grouped in one aligned struct, to undo LTCG's scattered data layout | 1.19.7 | Battles still slower (collision +6.0%, frame +4.3% at 1,000 objects) | The scattered data was not the main cost; the cause is still unknown. Same-build sessions varied up to 14% in battle, so only alternating back-to-back blocks are trusted |
| E-14 | Skipping the preshader runs of CEffect::EvaluateAssignment (state / parameter expressions), measured first | 1.19.17 | 11.0 million runs, not one with all inputs unchanged (stamp test) and none without inputs; all from CastAssignment; only 0.023 ms per frame calm, 0.06 ms in battle | Measure what is skippable and what it costs before building a skip: here both were too small (ROADMAP R-1 step 4, X-8) |
| E-15 | Skipping repeated SetMatrix / SetVector values so fewer preshader runs see changed inputs, measured first | 1.19.18 | 69% of 83.4 million sets repeated the stored value, but only ~6 preshader runs per frame had repeats as their only change: 0.009 ms per frame calm, 0.007 ms in battle | A common pattern is not a costly one: measure the work it actually causes. Most input restamps come from inside D3DX (ROADMAP R-1 step 3, X-9) |

Template for a detailed write-up: [0000-template.md](0000-template.md).
