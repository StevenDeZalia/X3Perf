# X3Perf 1.8.1: cheaper root check in the cached walk

Game behaviour as 1.8 / 1.7.6 (starts in CACHED, profiler on).

The 1.8 profile showed 17.8% of the cached walk was X3Perf's own lookup of every root the
game visits in the 2.3 MB relevant-node table (most roots are idle, and almost every lookup
missed the CPU cache). 1.8.1:
- the next expected cached root is recognised by a direct compare, with no lookup;
- any other root is checked first in a 128 KB bit filter (fits in L2); only a filter hit
  does the full lookup.
The answers are identical to 1.8, so nothing the game sees changes. The cache log has a new
line "root check (v1.8.1)" with the counts (filter skips, hits, false hits).

Build: `build.bat` (writes SHA256SUMS.txt). On load: "X 3 Perf 1 point 8 point 1 ready. Walk: Cached".

## Test (same as the 1.7.6 / 1.8 A/B)
X01 home sector, standing still, no SETA:
1. 5 minutes in Cached.
2. 3 minutes in Original (Ctrl+Shift+F7, then Ctrl+Shift+F10).
3. Back to Cached (Ctrl+Shift+F7) for 3 minutes.
Then quit. Compare: 1.8 Cached walk ~3.8 ms (1.7.6: 3.77-3.96 ms).
