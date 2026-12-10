# X3Perf 1.9.9: skip idle roots in the scene lists too

Game behaviour otherwise as 1.9.8 (Walk: Cached, Keys: Fast, profiler off).

1.9.8 stopped the walk driver from reading every idle node on the loose-node list in cached
frames (-0.6 ms; 16.95 h overnight, 0 safety failures). After the loose list, the driver walks
every scene's two root lists the same way. 1.9.9 replaces those loops too:
- Full frames: the same loops in C, in the game's order; each cached root notes which list and
  scene it came from.
- Cached frames: only the cached roots are visited, in order; idle roots are not read.
- If a visit has to fall back to full walking, the walk continues in full exactly where the
  game would be (rest of that list, the scene's second list, then the following scenes).

Hotkey (Fn Lock on): Ctrl+Shift+F2 cycles "Skip: all" (loose + scenes) -> "Skip: loose"
(= 1.9.8) -> "Skip: off" -> all. Log: skip_mode (2 / 1 / 0), loose_visits, scene_visits.

Build: `build.bat`. On load: "X 3 Perf 1 point 9 point 9 ready. ... Skip: all."

## Test (X01 home sector, standing still, no SETA, walk Cached)
"Skip: all" (as loaded) 4 min -> F2 "Skip: loose" 4 min -> F2 F2 "Skip: all" 4 min ->
F2 "Skip: loose" 4 min. (F2 twice from loose goes off -> all.) Then quit.
