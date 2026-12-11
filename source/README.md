# X3Perf 1.15.3: collision skipping only when it pays

Everyday build. Same as 1.15.2 (cache, partial create, pending check, collision pair skipping with
prefetch and every-64th-pass shadow checks) with one change: a collision pass skips pairs only when
it has at least ColSkipMinObjects objects (500). The overnight A/B showed skipping costs ~0.05 ms in
calm passes (~440 objects) and saves 0.1-0.7 ms in battle passes (600-1,600 objects).

Automatic on/off switching is off (ColABSeconds=0). Ctrl+Shift+F12 still cycles
Collision: on -> shadow -> off. Profiler and D3DX counters off.

On load: "X 3 Perf 1 point 15 point 3 ready. ... Collision: on."
