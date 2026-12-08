# X3Perf 1.2 design: faster universe walk, exact-equivalent

Status: DESIGN (no code yet). Target: X3TC.exe 3.4 Steam, SHA-256 17584e39...26b4.

## 1. What the walk actually is (from 1.0/1.1 measurements + disassembly)

`0x48FDF0` (once per frame, from the main loop at `0x404AEE`) walks a tree of
nodes and calls `0x48FB50` on each, post-order (children first, then the node).
For each node, `0x48FB50`:

1. Recurses into the child list at `+0x0C` (sentinel-terminated: stop at the
   node whose `+0x00` is 0; the sentinel itself is not visited).
2. **Idle check.** If link `+0x258` is 0, or flag `0x200` is set in `+0x1F4`, the
   node does nothing except step 6. *No writes happen on this path.*
3. **Link lookup.** `+0x258` is looked up in the id hash at `[0x60464C]+0x80`
   (MEDIUM: a node's animation / cut-scene data). Index `+0x25C` selects one of
   that data's path records (0x58 bytes each, array at data`+0x50`).
4. **Animation step.** Reads the global clock `[[0x603064]+0x718]`, stores it in
   node `+0x1E4` (previous value used as "last time"), then for the elapsed
   window: fires timed events (`0x49FD10`, a script-event dispatch: explains the
   script value-copy and ID-lookup costs under SETA) and keyframe triggers
   (`0x48F730`). Clears flag `0x4000`. If flag `0x1` set and `0x200` clear,
   calls `0x48E4C0` (MEDIUM: pose / transform update).
5. (Everything in 3-4 only for linked nodes.)
6. **Collect.** If flag `0x1000`, appends the node to the array at `0x590A48`
   (max 1024, count `0x604708`); the driver then copies positions to followers.

Measured on the 7430 (1.1 census):

| | X01 late | X10 early |
|---|---|---|
| nodes per frame | ~53,800 | ~6,800 |
| idle leaves (step 2, no children) | 74% | 79% |
| idle with children | 3% | 7% |
| linked (steps 3-4 run) | 23% | 13% |
| flagged 0x1000 | 0 | 0 |
| link targets changed between frames | 0 | 0 |
| cost per node | ~105 ns (memory latency) | ~125 ns |

Consequences:
- Linked nodes do real, time-dependent work every frame (step 4 writes `+0x1E4`
  and fires events). That work must still run, in the same order.
- Idle nodes do nothing observable. Skipping them is exact, *if* the decision
  is made at the same moment the original makes it.
- The cost is memory latency per node, so fewer instructions alone won't help
  much; overlapping memory fetches will.

## 2. Plan: two steps

### 1.2 (this design): same traversal, cheaper per node. Low risk.
- Replace the recursive `0x48FB50` with an iterative walker in X3Perf that
  follows exactly the same pointers in exactly the same order (see 3.1).
- For each node, at its post-order moment, read flags/link *live* and:
  - idle → skip (no call at all);
  - otherwise → run the game's own per-node code via a "self-only" entry
    (see 3.2). The game logic for linked nodes is unchanged; only the
    traversal and idle checks are ours.
- Software prefetch: while descending into a child's subtree, prefetch the next
  sibling's three cache lines (+0x00, +0x1C0, +0x240), so memory fetches overlap.
- Expected gain: modest, roughly 1.3-2x on the walk (estimate). Still touches
  every node, which is why 1.3 exists.

### 1.3 (later): skip idle subtrees entirely. Needs research first.
- Keep a cached list of active nodes, updated only when the tree or a node's
  link/flags change. Requires finding every place the game creates, deletes,
  re-parents or re-flags nodes (first scan: ~61 code sites write an offset
  0x258 and ~25 write 0x1F4; not all are these nodes). Expected gain: most of
  the walk's cost. Not started until 1.2 is validated.

## 3. Mechanics

### 3.1 Iterative walker (equivalent to the original recursion)
Original order, per node `n`:
```
c = [n+0x0C]                 ; read once on entry
while [c] != 0:              ; c is a real child
    visit(c)
    c = [c]                  ; next sibling read AFTER visit(c) returns (live)
self(n)
```
The walker keeps an explicit stack of (node, current child). It reads `[c]`
after the child's subtree finishes, exactly like the original, so if per-node
work changes the tree mid-walk, both versions see the same live pointers.
Stack limit 4096 levels; deeper subtrees fall back to the original recursive
function for that subtree (logged).

### 3.2 Self-only entry
A small thunk reproduces `0x48FB50`'s prologue byte-for-byte (SEH frame push,
`sub esp,20h`, register pushes, `mov ebp,ecx`) and then jumps to `0x48FB84`,
the instruction right after the child loop. The original epilogue returns to
the walker. So the per-node logic, its SEH frame, and its calls are the game's
own code, untouched.

### 3.3 Modes (X3Perf.ini `Mode=`, hotkey to switch at runtime)
- **ORIGINAL**: hooks time the walk only (like 1.0 with CountVisits=0).
- **COMPARE**: each frame, before the original walk runs, a *dry* pass of the
  new walker records which nodes it would treat as active (pre-order, no calls).
  Then the original walk runs unchanged, with the visit hook recording the
  active nodes it sees. The two sequences are compared; any difference is
  logged with the node address and both decisions. Game behaviour = original.
  (We cannot run both walks for real: step 4 has side effects and would run
  twice.)
- **REPLACEMENT**: the new walker runs instead of the original. Enabled only
  after COMPARE has run clean across several saves and sessions.
- Hotkey Ctrl+Shift+F9 switches ORIGINAL ⇄ REPLACEMENT in the same session for
  A/B timing (only if `AllowReplacement=1` in the ini). Every switch is logged.

### 3.4 Validation plan
1. COMPARE, 10 min each: X01, X10, a busy sector, SETA on. Required: 0 mismatches.
2. REPLACEMENT vs ORIGINAL A/B on X01: walk ms/frame, visits, linked count
   identical, FPS.
3. Behavioural check: 30 min REPLACEMENT under SETA; save; reload in vanilla
   game; no errors, ships/stations/animations look normal. (Full state-hash
   regression, Priority 18, is still to be built.)
4. Record results, including failures, in CHANGES.md.

## 4. Risks and how they're handled
| Risk | Handling |
|---|---|
| Per-node work changes the tree mid-walk | live pointer reads in the same order; COMPARE flags any divergence |
| Thunk prologue wrong | prologue bytes checked against the signature at load; COMPARE exercises it indirectly; REPLACEMENT off by default |
| Very deep trees | depth limit with fallback to original code |
| Build mismatch | existing signature check; nothing patched on mismatch |
| Unknown callers of 0x48FB50 | only 4 call sites exist (3 in the driver, 1 recursive); verified in disassembly |

## 5. Confidence
- Traversal structure, idle path having no writes, call sites: HIGH (machine code).
- Meaning of link/animation fields and events: MEDIUM.
- Gain estimate: LOW until measured.
