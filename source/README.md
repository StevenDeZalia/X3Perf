# X3Perf 1.17.3: trusted-order collision skipping with a faster pair test

The 1.17.2 profile showed why calm collision passes did not get faster: with skipping on, the
game's loop fell from 0.50 to 0.06 ms per frame, but X3Perf's own test of each pair took 0.42 ms
(~5 ns a pair). 1.17.3 keeps a compact 20-byte record per object and a tighter test (outer values
taken once, the object kind and "rejected by flags" precomputed). The rules are the 1.14 rules
(proven over billions of pairs) or slightly safer. Same safety checks and shadow passes as 1.17.

Ctrl+Shift+F12 cycles Collision: on -> shadow -> off. Profiler off.
On load: "X 3 Perf 1 point 17 point 3 ready. ... Collision: on."
Test (stay put): calm ~30 s on, ~30 s off (F12 twice), ~30 s on (F12 once); then x3perf.battle with
~30 s of off in the middle.
