# X3Perf 1.9.2: does the key hint still help once the data is prefetched?

Game behaviour as 1.9.1 (starts in CACHED, Keys: Fast = hint + prefetch, profiler on).

1.9.1 showed that loading each node's animation key data ahead saves about 0.27 ms per frame
(-7% of the walk). Fast also includes 1.9's hint (reuse last frame's key instead of the game's
binary search). On its own the hint gave nothing; with the data already loaded it may or may
not help. 1.9.2 adds one hotkey to find out:

- Ctrl+Shift+F4: hint on/off ("Hint on" / "Hint off"); the prefetch stays on.
- Ctrl+Shift+F6: Keys Fast <-> Original, as in 1.9.1.

Also new: the log's last column, live_nodes, is the engine's own count of scene nodes (read
only). A steady rise would point at a node leak like the one documented for Albion Prelude
(see ..\RELATED.md).

Build: `build.bat` (writes SHA256SUMS.txt).
On load: "X 3 Perf 1 point 9 point 2 ready. Walk: Cached. ... Keys: Fast. Hint on."

## Test (X01 home sector, standing still, no SETA; walk Cached, keys Fast throughout)
1. 5 minutes as loaded (hint on).
2. Ctrl+Shift+F4 ("Hint off"): 5 minutes.
3. Ctrl+Shift+F4 ("Hint on"): 5 minutes.
4. Ctrl+Shift+F4 ("Hint off"): 5 minutes.
Then quit (or leave it running longer: live_nodes over time is useful for the leak check).
