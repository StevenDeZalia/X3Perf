# X3Perf 1.18.2: weekend build

No code change from 1.18.1. Settings for an unattended weekend run with the 72-hour battle loop:
- Controller check On (1.18.1: never wrong in Shadow; ~0.2 ms per frame saved).
- Collision switches On <-> Off by itself every 210 s (ColABSeconds=210), for a long on/off
  comparison of trusted-order skipping (1.17.3) matched by object count.
- Profiler off.

On load: "X 3 Perf 1 point 18 point 2 ready. ... Collision: on. Controller: on."
Run: load the save, inject, start x3perf.battleloop-72hour from the script editor, leave it.
