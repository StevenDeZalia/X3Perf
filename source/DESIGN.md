# X3Perf 1.6 design: cached active-node list (measurement build first)

Status: DESIGN (no code yet). Updated 2026-12-08 with Ghidra 12.2 results (section 3). Builds on 1.5 (frozen; all its walk and math modes stay available).
Target: X3TC.exe 3.4 Steam, SHA-256 17584e39...26b4.

## 1. Goal and expected gain

Every frame the game walks the whole 3D scene / animation tree (~54,000 nodes on X01)
to find the ~12,300 nodes that are animating. 1.3.1 measured the walk on X01 as
per-node animation work 3.05 ms + traversal 2.43 ms. 1.5 cut the animation work with
faster rotation math (walk now ~4.3 ms/frame with Auto). The traversal is mostly spent
reaching the ~77% of nodes that do nothing.

Idea: keep a list of the nodes that can do work, in the exact order the game would
visit them, and walk that list instead of the tree. Rebuild it (by doing the normal
full walk) only on frames where something relevant has changed.

Expected gain (LOW-MEDIUM until measured):
- Traversal of idle nodes: ~1.5-1.9 ms/frame on X01 removed on cached frames.
- A flat list lets us prefetch nodes several entries ahead (impossible in the tree,
  where the next node's address is only known after loading the current one). That may
  also shrink the per-node work, which is largely memory waiting.
- Rough target: walk 4.3 ms -> 2.5 ms or less on X01. Bigger saves walk more.

**1.6 changes nothing in the game.** It measures whether the cache is safe and how often
it would need rebuilding, the same way 1.1 and 1.4 came before 1.2 and 1.5.
A later version (1.7) would use the cache, with COMPARE / REPLACEMENT as in 1.2/1.3.

## 2. What the walk does per node (from disassembly; HIGH)

Visit `0x48FB50` (post-order: all children first, then the node itself):

1. If link (`+0x258`) != 0 and flag `0x200` (stopped) is clear, and the link is found in
   the animation hash (`[0x60464C]+0x80`) and the path index (`+0x25C`) is valid:
   advance the animation clock (`+0x1E0/+0x1E4`, from global time `[0x603064]+0x718`),
   fire keyframe events (`0x49FD10`, `0x48F730`), clear flag `0x4000`, and if flag `0x1`
   is set and `0x200` clear, compute the pose (`0x48E4C0`, which calls the slerp).
2. Always: if flag `0x1000` is set, append the node to a global list at `0x590A48`
   (count `0x604708`, max 1,024; reset to 0 by the driver `0x48FDF0` each frame).

A node with link == 0 (or flag `0x200`) and without flag `0x1000` has **no effect at all**
when visited. Skipping it is exactly equivalent, provided the remaining nodes are visited
in the same order. Candidate set:

    candidate = (link != 0 and not (flags & 0x200)) or (flags & 0x1000)

The hash lookup stays in the per-node work, so an animation being added to or removed
from the hash needs no cache rebuild.

## 3. What can change the candidate list (research so far)

| Change | Known writers | Confidence |
|---|---|---|
| Animation started: sets link and path index, clears `0x200`, sets `0x1` | `0x48F1E0` (6 callers), `0x48F3E0` (37 callers) | HIGH |
| Animation stopped: sets `0x200` | `0x48F460` (12 callers); end-of-animation path at `0x48F110` inside the pose code, which runs **during the walk** | HIGH |
| Event flag `0x1000` set / cleared | `0x48F730` (keyframe event handler; called from the walk itself and from `0x48F350`): clears `0x1000` on siblings with the same link, then sets it on a node found by name (`0x487980`), which can be a currently idle node | HIGH (code), MEDIUM (meaning) |
| Script commands start / stop animations | KC script dispatcher `0x4943A0` (opcodes 0x98 start, 0x9A stop, 0x9B time left): goes through `0x48F3E0` / `0x48F460`, so already covered | HIGH (Ghidra) |
| Link / path index written directly (node set-up or copy) | `0x416310`, `0x47A690` (node clone, copies link); others possible | MEDIUM: to confirm whether these touch nodes already in the tree |
| Node created | `0x4875B0`, `0x488E40` (0x270-byte node), `0x489510` (0x790-byte extended node), `0x47A690` (clone). New nodes go on the manager's loose-node list (`mgr+0x28`), which the walk also visits | HIGH (Ghidra) |
| Node attached / moved | `0x48A7C0` (under a parent node: child list `+0xC`), `0x48A640` (into a scene object's list at `obj+0x8`), `0x48A840` (into `obj+0x1C`) | HIGH (Ghidra) |
| Node detached (back to the loose list `mgr+0x28`) | `0x48A730` (recursive, from an object), `0x48A890` | HIGH (Ghidra) |
| Node / object destroyed (unlinked, then freed) | `0x488480` (node, recursive), `0x489680` (extended node), `0x48A390` (scene object, 0x58 bytes, destroys its nodes) | HIGH (Ghidra) |

Structure confirmed with Ghidra (2026-12-08): node size 0x270 (0x790 for an extended node);
`+0x0` next, `+0x4` prev, `+0xC..+0x14` child list (head, tail sentinel, tail-pred),
`+0x18` parent node, `+0x1C` owning scene object. Scene manager `[0x60464C]`: `+0x18` list
of scene objects (each with node lists at `+0x8` and `+0x1C`), `+0x28` list of loose nodes.
These are exactly the roots the driver `0x48FDF0` walks. Every list change seen so far
goes through the generic doubly-linked unlink / add-tail written inline in the functions
above, so hooking those functions (not the list code) catches them.
Two findings shape the design:
- **Changes happen during the walk itself** (animation end sets `0x200`; keyframe events
  set `0x1000` on other nodes). A cache must handle changes caused by its own walk.
- **`0x48F730` can flag an idle node, and in vanilla that node is still appended to the
  `0x590A48` list in the same frame if the walk reaches it later.** A cached walk would
  miss that append. 1.6 measures how often this happens; 1.7 needs an exact rule for it
  (see section 6).

How often the tree changes (from the 1.5 logs, X01, normal speed): the average node count
per second was unchanged in 90.6% of seconds; the active count changed in ~18% of seconds
(REPLACEMENT samples). So most frames would use the cache. (MEDIUM: per-second averages
can hide an add and a remove that cancel out; 1.6 measures this per frame.)

## 4. What 1.6 does (measurement only)

All three parts are on by default, cost a little time each frame, and are excluded from
the walk timing where they would distort it. Walk ORIGINAL / REPLACEMENT and all math
paths from 1.5 remain.

### 4.1 Per-frame candidate census
During the walk (using the 1.2 replacement walker in its exact ORIGINAL-equivalent mode,
already validated: 0 mismatches over 161,916 COMPARE frames and 17.6 h REPLACEMENT),
record the candidate list for the frame (node pointers in visit order, link, flags).
Compare with the previous frame:
- unchanged / changed; if changed: nodes added, removed, re-ordered; link or flag changes
- node count change (tree add/remove)
- number of `0x48F730` events that flagged a node outside the previous candidate list,
  and whether that node was visited later in the same frame (the "same-frame append" case)

### 4.2 Change hooks (event counting)
Detours (signature-checked, same method as 1.2-1.5) on the known writers:
`0x48F1E0`, `0x48F3E0`, `0x48F460`, `0x48F730`, the end-of-animation path, and the
tree insert/remove functions once identified (section 5). Each hook only counts the call
(with its caller address) and sets a "dirty" flag, then runs the original unchanged.

### 4.3 Shadow cache
Simulate the 1.7 rule without using it: keep a cached list; if a hook set "dirty", replace
the cache with this frame's actual list; otherwise check cache == actual list.
- A mismatch with no hook fired is an **unexplained change**: logged with the node,
  its link/flags before and after, its parent, and the frame. These point to writers we
  have not found yet.
- Logged per 10 s: frames, % of frames the cache would have been used, rebuilds,
  unexplained changes (must be 0), same-frame-append events.
- Projection: on cached frames, time a read-only pass over the cached list (reads link
  and flags with prefetch, does no work) vs. the measured traversal, to estimate the
  real saving before writing 1.7.

### 4.4 Writer discovery (optional, off by default: `WriterTrace=1`)
If unexplained changes appear, find their source with CPU data breakpoints: set the
debug registers (DR0-DR3) on the link/flag fields of a few sampled candidate nodes and on
their parents' child-list header; a vectored exception handler records the writing
instruction's address and return address, then continues. Sampled nodes rotate every few
seconds. Set only on the game thread (suspend, set context, resume); cleared on unload.
Risk: low, but it is a new technique for this project, so it ships disabled.

## 5. Research before coding (static, offline)

- R1. Tree insert/remove: DONE with Ghidra (section 3). Remaining: the ~30 other inline
  unlinks elsewhere in the EXE (e.g. `0x4145A0`, `0x416310`, `0x417D90`, `0x445D60`) use the
  same list code; check whether any of them operate on scene nodes.
- R2. Roots: DONE (section 3): `mgr+0x28` loose nodes, `mgr+0x18` objects with lists at
  `+0x8` and `+0x1C`; changed only by R1's functions so far.
- R3. Whether the wholesale writers (`0x416310` etc.) ever touch nodes that are already
  in the tree.
- R4. What reads the `0x590A48` list after the walk (to know how much its order matters).

## 6. Plan for 1.7 (for context; decided after 1.6 data)

- Use the cache when not dirty; full walk (which also rebuilds the cache) when dirty.
  Dirty is checked at the start of the walk, so any change made earlier in the frame
  (including unlinking a node before freeing it) forces a full walk before a stale
  pointer could be used.
- Changes made by the walk itself mark the cache dirty for the next frame. That is
  correct, because a vanilla walk also sees them only from that point on.
- Same-frame append (section 3): store each node's visit position when rebuilding; if
  `0x48F730` flags a non-cached node whose position is after the current one, append it
  where the vanilla walk would have. Alternatively finish that frame with a full walk.
  Chosen by how often 1.6 sees it.
- Safety net: a full COMPARE walk every N seconds; any mismatch logs and switches the
  cache off for the session. COMPARE mode first, then REPLACEMENT, as in 1.2/1.3.

## 7. Logs and build

- `X3Perf.log`: 1.5 columns plus `cache_use_pct, rebuilds, unexplained, same_frame_appends,
  hook_calls, census_ms`.
- `X3Perf-cache.log`: details of every unexplained change (first 200) and per-hook caller
  addresses.
- From 1.6, `build.bat` writes `SHA256SUMS.txt` after a successful build (certutil).

## 8. Risks

| Risk | Handling |
|---|---|
| A writer we have not found changes the list | 1.6 detects it as "unexplained" with details; 1.7 is not built until long runs show 0 |
| Node freed while cached | Every free found goes through `0x488480` / `0x489680` / `0x48A390`, which unlink first; 1.6 hooks them and must show every removal is explained |
| Same-frame `0x1000` append missed | Measured in 1.6; exact rule or full-walk fallback in 1.7 |
| Census cost distorts timing | Census time measured separately and excluded |
| Data breakpoints conflict with something | Off by default; game thread only; cleared on unload |
| Build mismatch | Signature checks as in all previous versions |

## 9. Confidence

- Idle nodes have no effect when visited: HIGH (machine code).
- Known start/stop/event writers: HIGH for the code, MEDIUM for their exact role.
- Complete list of writers: UNKNOWN until 1.6 shows 0 unexplained changes over long runs
  (normal speed and SETA, X01 and X10).
- Gain: LOW-MEDIUM until 1.6's projection is measured.
