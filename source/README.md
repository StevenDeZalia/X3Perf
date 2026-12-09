# X3Perf 1.9: keyframe search hints

Game behaviour as 1.8.1 (starts in CACHED, profiler on), plus a faster keyframe search.

ScenePose (the per-node animation code) calls the game's keyframe search (0x497390) three
times per animated node per frame. It binary-searches the node's key list for the key just
before the current time; each step touches a different 80-byte key, so each step tends to
miss the CPU cache. In the 1.8 profile this was 15.8% of the cached walk.

1.9 redirects those three calls. In CACHED frames each cached node has a small hint slot
(kept in the same order as the cached list) holding last frame's key index for each
channel. The hint, or the next key, is used only if it passes the test that defines the
correct answer (key time <= now < next key time); otherwise the game's own search runs.
Non-cached frames always use the game's search.

The game's keys should always be in time order; if they are, the answer is identical.
KeyCompare checks that by running both searches and counting any difference
(KEY-MISMATCH lines in X3Perf-cache.log; the game gets its own answer while compare is on).

Hotkeys (Fn Lock on): Ctrl+Shift+F6 key search Hint <-> Original,
Ctrl+Shift+F5 key compare on/off. Other keys as before.

Build: `build.bat` (writes SHA256SUMS.txt).
On load: "X 3 Perf 1 point 9 ready. Walk: Cached. ... Keys: Hint, compare on."

## Test (X01 home sector, standing still, no SETA)
1. 4 minutes as loaded (Hint + compare): correctness check.
2. Ctrl+Shift+F5 ("Key compare off"): 5 minutes Hint.
3. Ctrl+Shift+F6 ("Keys: Original"): 5 minutes.
4. Ctrl+Shift+F6 ("Keys: Hint"): 5 minutes.
Then quit. Walk stays Cached throughout.
