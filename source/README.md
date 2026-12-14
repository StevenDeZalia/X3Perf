# X3Perf 1.18.3: shot counter

1.18.2 + a shot counter. Collision list 0 is empty in calm and fills only while ships fight, so it
is most likely the shots in flight. Once per collision pass X3Perf reads it and compares it with the
previous pass: new objects = shots fired, objects gone = shots ended (hit or out of range), plus how
long each lived and what type the new objects are (to confirm they are shots). Measurement only.
X3Perf-shots.log: one line per second during fighting, one summary line per battle.

Settings: collision skipping on (no automatic switching), controller check On, profiler off.
On load: "X 3 Perf 1 point 18 point 3 ready. ... Collision: on. Controller: on."
Test (stay put): ~1 minute calm, then x3perf.battle; wait until the fight is over (~3-4 minutes).
