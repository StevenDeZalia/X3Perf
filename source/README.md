# X3Perf 1.18.1: the controller check

Same as 1.18 (trusted-order collision skipping on, profiler on, export map) plus a wrapper around
the game's XInputGetState calls. 1.18's profile: with no controller connected, each call makes
XInput scan the registry and devices (~0.15-0.2 ms per frame in calm), and while the game was in
the background its loop spun on that same call. Every call is now counted and timed in
X3Perf-input.log, one line per second.

Starts in SHADOW: every call still goes to XInput; the log shows how many calls a "not connected"
cache would have answered and whether it would ever have been wrong. ON: after XInput says "not
connected" for a slot, that slot answers "not connected" itself for 1 s (XInputRetryMs), then asks
XInput again. Ctrl+Shift+Insert cycles Shadow -> On -> Off.

On load: "X 3 Perf 1 point 18 point 1 ready. ... Collision: on. Controller: shadow."
Test (stay put, calm): ~1 minute in Shadow, Ctrl+Shift+Insert once (On) ~1 minute, once more
(Off) ~1 minute. Optional: with Controller on, alt-tab out for ~30 seconds and back.
