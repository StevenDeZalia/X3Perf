# X3Perf 1.11: where does a battle frame go?

Game behaviour as 1.10, with "Create: on" now the start setting (PartialCreate=2).
Walk: Cached, Keys: Fast, Skip: all, profiler off.

1.10 battles showed the scene walk is only a small part of a slow frame (about 10 ms of a 250 ms
frame at 4 fps). 1.11 measures the rest, every second, in X3Perf.log (new columns at the end):

- presents, frame_ms_avg, frame_ms_max: frames shown and the time between them.
- present_ms_avg, present_ms_max: time inside the game's Present call (0x4DA500). Long times here
  mean the game is waiting for the graphics chip (or for vsync).
- main_cpu_ms: CPU time the game's main thread used in the window (window_ms long).
  Near window_ms = that one core is fully busy. main_cpu_ms_coarse is Windows' coarser count
  (cross-check). process_cpu_ms: all threads together (process - main = other threads).
- ecore_frames, hybrid: on CPUs with performance and efficiency cores, how many frames ran
  with the game thread on an efficiency (E) core.

Reading a slow battle second:
- main_cpu_ms ~ window_ms and present short -> one CPU core is the limit (game logic).
- present_ms long -> the graphics chip is the limit.
- neither -> the game thread is waiting on something else.
Note: some graphics drivers spin while waiting inside Present, which also counts as CPU time;
that is why the Present time is measured separately.

Build: `build.bat`. On load: "X 3 Perf 1 point 11 ready. ... Create: on. Frame timing on."
If the bytes at 0x4DA500 differ, frame timing is switched off and the log says so.

## Test
1. Load, check the spoken line says "Frame timing on". Fly a minute (normal frames).
2. Battle: reload the pre-battle save, run x3perf.battle once, let it fight ~2 minutes.
3. Optional: the same battle at a lower resolution (GPU check), or with Ctrl+Shift+F4 -> off.
