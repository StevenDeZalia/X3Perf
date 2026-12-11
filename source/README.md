# X3Perf 1.17.2: where does a calm collision pass go? (profile)

Same code as 1.17.1 (trusted-order collision skipping) with the sampling profiler on
(Profile=1, one profile every 20 seconds in X3Perf-profile.log). 1.17.1 showed calm collision
passes take the same time with skipping on and off (0.81 ms) even though 98% of the pairs are
skipped; the profile shows where the on-mode time actually goes.

On load: "X 3 Perf 1 point 17 point 2 ready. ... Collision: on."
Test (stay put, calm only): ~60 s on, Ctrl+Shift+F12 twice -> ~60 s off, once more -> ~60 s on.
For normal play use 1.15.3 or 1.17.1 (profiler off).
