# X3Perf 1.11.2: which game functions take the battle frame? (fuller profile)

Same as 1.11.1, but each profile lists up to 5,000 addresses (was 600), so almost all samples
are counted; first window start time fixed. As 1.11.1: 1.11 (Create: on, frame timing on) with the sampling profiler from 1.8 switched on.
It pauses the game thread about 1,000 times a second, notes where it is (and the two callers
above), and writes X3Perf-profile.log: one profile per 30-second window ("# window a-b s"),
so calm and battle stretches can be compared using the times in X3Perf.log.
Frame times are slightly higher than 1.11 because of the sampling.

Build: build.bat. On load: "X 3 Perf 1 point 11 point 2 ready. ... Frame timing on."

Test: load the pre-battle save, fly ~1 minute calm, run x3perf.battle once, ~2 minutes of fight.
