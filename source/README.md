# X3Perf 1.9.1: prefetch the animation key data

Game behaviour as 1.9 (starts in CACHED, profiler on).

1.9 showed that skipping the game's keyframe search (exact: 0 mismatches in 858 million
lookups) did not make the walk faster: the search was just the first code to read each
node's animation keys, so the wait for memory moved to the next reader.

1.9.1 loads that data ahead of time, the way 1.7.6 did for the nodes themselves. Each cached
node's slot now also remembers its animation path record and where the last key of each of
its 6 channels is. While the cached walk works on one node, it asks the CPU to start
loading those, plus the two keys in use for each channel, for the node 6 places ahead.
Prefetching only loads memory early; it never changes any result.

Hotkeys (Fn Lock on):
- Ctrl+Shift+F6: "Keys: Fast" (hint + prefetch) <-> "Keys: Original" (the game's search,
  no prefetch).
- Ctrl+Shift+F5: key compare on/off (not needed for this test; off by default).

Build: `build.bat` (writes SHA256SUMS.txt).
On load: "X 3 Perf 1 point 9 point 1 ready. Walk: Cached. ... Keys: Fast."

## Test (X01 home sector, standing still, no SETA; walk stays Cached)
1. 5 minutes as loaded (Keys: Fast).
2. Ctrl+Shift+F6 ("Keys: Original"): 5 minutes.
3. Ctrl+Shift+F6 ("Keys: Fast"): 5 minutes.
4. Ctrl+Shift+F6 ("Keys: Original"): 5 minutes.
Then quit. Alternating twice separates a real difference from the drift seen in 1.9.
