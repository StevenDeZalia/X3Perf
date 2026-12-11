# X3Perf 1.18: naming the DLL time in the profile

Same as 1.17.3 (trusted-order collision skipping, Collision: on) with the profiler on (30 s windows)
and, at start, the export tables of ntdll, kernelbase, kernel32, d3dx9_37, d3d9, user32, win32u and
the C runtime written to X3Perf-exports.log. 1.17.2's calm profile put 0.80 ms per frame in ntdll
(one spot 0.41 ms) and 0.35 ms in d3dx9_37 (1.3 ms in battle); with the export tables those
addresses get names (which ntdll / D3DX functions), and the profile's return addresses show which
game code calls them.

On load: "X 3 Perf 1 point 18 ready. ... Collision: on."
Test (stay put): ~1 minute calm, then x3perf.battle ~2 minutes. No mode switching needed.
