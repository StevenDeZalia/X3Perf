# X3Perf 1.9.3: consolidated build (normal play and long runs)

Same code as 1.9.2; defaults for everyday use:
- Walk: Cached (the cached node list with the safety net: every 120th frame a checked
  full walk; any failure switches the cache off for the session and says "Cache off").
- Keys: Fast = key hint + key data prefetch (1.9.1 / 1.9.2: about -0.45 ms together).
- Rotation maths: Auto (AVX on this CPU).
- Profiler: off (Profile=0).

Results so far (X01 home sector, standing still): walk 4.95 ms unmodified -> ~3.4 ms;
about 85 -> 96 fps.

Hotkeys (Fn Lock on), all as before:
- Ctrl+Shift+F7 Cached <-> Replacement; Ctrl+Shift+F10 Original <-> Replacement; F9 cycles.
- Ctrl+Shift+F6 Keys Fast <-> Original; Ctrl+Shift+F4 hint on/off; Ctrl+Shift+F5 key compare.
- Ctrl+Shift+F11 maths path; Ctrl+Shift+F8 maths compare.

Build: `build.bat` (writes SHA256SUMS.txt).
On load: "X 3 Perf 1 point 9 point 3 ready. Walk: Cached. ... Keys: Fast. Hint on."

## Overnight run
X01, home sector, SETA on, as the 1.7.6 overnight. The log's last column (live_nodes) shows
whether the engine's node count creeps up over hours.
