# X3Perf 1.9.8: skip the idle loose-node list in cached frames

Game behaviour otherwise as 1.9.7 (Walk: Cached, Keys: Fast, prefetch distance 6, profiler off).

The 1.9.6 profile showed a cost we had not been counting: before the scenes, the walk driver
goes through the engine's list of "loose" nodes (nodes not in any scene), reading every node
to find the next one, only to call the visit, which in a cached frame finds almost all of them
idle. That loop held about as many profile samples as all the walk's real work.

1.9.8 replaces that loop. Full frames walk the list exactly as the game does (and note which
cached roots come from it). Cached frames visit only the loose roots that have cached work,
in the same order, and do not touch the idle ones. If anything changes, the existing change
hooks already make that frame a full one; if a visit has to fall back to full walking, the
list walk continues in full after that node.

Hotkey (Fn Lock on): Ctrl+Shift+F2 "Loose: Skip" <-> "Loose: Walk" (prefetch distance is
fixed at 6 again; it made no difference). Log: loose_skip, loose_visits (per second).

Build: `build.bat`. On load: "X 3 Perf 1 point 9 point 8 ready. ... Loose: Skip."

## Test (X01 home sector, standing still, no SETA, walk Cached)
Skip (as loaded) 4 min -> Ctrl+Shift+F2 Walk 4 min -> Skip 4 min -> Walk 4 min. Then quit.
