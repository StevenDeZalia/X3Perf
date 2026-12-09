# X3Perf 1.8: profiling build (find where the per-node work goes)

Game behaviour as 1.7.6 (starts in CACHED). New: a sampling profiler. About 1,000 times a
second a helper thread briefly stops the game thread, notes the instruction it is at and
two return addresses (EBP chain), and whether the walk is running. Nothing is changed in
the game; the cost is a few microseconds per sample.

X3Perf-profile.log, every 60 s (cumulative): the 600 most frequent addresses for
instruction (eip), caller (ret1) and caller's caller (ret2), with samples for the whole
frame and for the walk only. These are mapped to game functions with the Ghidra output.

Build: `build.bat` (writes SHA256SUMS.txt). On load: "X 3 Perf 1 point 8 ready. Walk: Cached".

## Test
X01 home sector, standing still, no SETA:
1. 5 minutes in Cached (the case we want to speed up).
2. Optional: 3 minutes in Original (Ctrl+Shift+F7, then Ctrl+Shift+F10) for comparison.
Then quit; I'll read the profile.
Profile=0 in the ini switches the sampler off.
