# X3Perf 1.13: measuring the collision pass and D3DX use

Game behaviour as 1.12 (Create: on, Pending: new). Measurement only. Profiler on.

1. The game's largest battle-growing function, 0x45DC90, looks like a pairwise collision /
   proximity test (each object against the objects of the lists its class pairs with: radius sum,
   per-axis distance, then a float distance). 1.13 times it per frame, counts how many object
   pairs it looks at, and samples the object count of each of its 32 lists. If pairs grow with
   the square of the object count, a sorted / grid broad phase could cut it a lot (later).
2. D3DX: counts calls to each of the game's 22 d3dx9_37.dll imports (per second).
3. Profiler: for samples outside X3TC.exe (D3DX, driver, ntdll), the game code that called in.

Logs:
- X3Perf.log new columns: collide_on, collide_calls, collide_ms_per_frame, collide_ms_max_call,
  collide_pairs_per_frame, collide_objects_avg, collide_objects_max.
- X3Perf-collide.log: every 10 s the largest object count of each of the 32 lists, and D3DX
  calls per second by function.
- X3Perf-profile.log: new table "xcall".

On load: "X 3 Perf 1 point 13 ready. ... Collision timing on."

Test (stay put, same view): load the pre-battle save, wait ~1 minute, run x3perf.battle once,
~2 minutes of battle. For normal play set Profile=0 in X3Perf.ini.
