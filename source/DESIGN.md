# X3Perf 1.7 design: use the cached active-node list (COMPARE first, then REPLACEMENT)

Status: DESIGN (no code yet), 2026-12-08. Builds on 1.6.1 (sealed). Background and the
hook research: `..\1.6\DESIGN.md`; measurements: `..\CHANGES.md` (1.6 / 1.6.1).
Target: X3TC.exe 3.4 Steam, SHA-256 17584e39...26b4.

## 1. Where we are

1.6.1 (X01, 835 s: home sector, SETA, two dockings, several gate jumps) showed:
- 0 unexplained changes: every change to the list of working nodes coincided with one
  of the 17 hooks.
- The list was unchanged from the previous frame in 99.5% of frames.
- Home sector: walk 4.63 ms = per-node work 2.39 + traversal 2.23. A prefetched pass over
  the cached list took 0.37 ms. Projected walk on cached frames: about 2.8 ms (-1.9 ms).
- Problem to solve: about 10 detach / re-attach calls per frame (0x48A730 then 0x48A640)
  mark the list dirty every frame although the list almost never changes.

1.7 makes the cache usable and then lets the game use it, in the same safe order as
1.2 -> 1.3: a COMPARE mode that proves it frame by frame, then REPLACEMENT.

## 2. Smarter change detection (the core of 1.7)

A hook call only matters if it can change **which** nodes do work or **their order**,
or free a node the cache points to. Rules, per hook (node register from disassembly):

| Hook | Node | Rule: mark dirty when... | Why |
|---|---|---|---|
| StartAnimA `0x48F1E0`, StartAnimB `0x48F3E0` | ESI | node is **not** in the cache | a cached node that restarts is already in place; the cached walk re-checks it |
| StopAnim `0x48F460` | ESI | never (count only) | can only remove work |
| KeyframeEvent `0x48F730` | stack | see section 3 | can flag another node |
| NodeCreateA/B/Ext, NodeClone | - | always | new nodes; 0x416310 writes a link right after creating one without a start-animation call |
| AttachToObjA `0x48A640`, AttachToParent `0x48A7C0`, AttachToObjB `0x48A840` | EAX | node is **relevant** | see below |
| DetachFromObj `0x48A730` | ECX | node is **relevant** | |
| DetachToLoose `0x48A890` | ESI | node is **relevant** | |
| NodeDestroy `0x488480` | stack | node is **relevant** | |
| NodeDestroyExt `0x489680` | EAX | node is **relevant** | |
| ObjectDestroy `0x48A390` | - | always (rare) | frees a scene object and all its nodes |

**Relevant** = the node is a cached node or an ancestor of one. When the cache is rebuilt,
every cached node and its ancestors (via the parent pointer `+0x18`) go into a small hash
set. Moving, detaching or destroying a node that is **not** relevant cannot change the
cached nodes' order (its subtree contains no cached node) and cannot free a cached node.
A node attached under a relevant parent adds only idle nodes (anything active in it would
already have marked the cache dirty through a start / create hook).

If the per-frame churn turns out to move relevant nodes, a second rule is measured in
COMPARE: "detached from object O and re-attached to the same O at the same position"
(same owner, same previous node in O's list) = no change.

Hook stubs become: count, then call a small C check (registers saved) that applies the
rule, then run the game's code unchanged.

## 3. Changes during the walk itself: resume a full walk from the current node

Two things change the list while the walk runs: an animation ending (only removes work:
harmless) and keyframe events. A "camera <name>" keyframe event (`0x48F730`) clears flag
`0x1000` on some nodes and sets it on a node T found by name among the current node's
siblings' subtrees (or the owning object's root nodes). In the original game, if T is
visited **later** in the same frame, it is added to the frame's camera list (`0x590A48`)
in this frame. A cached walk that does not contain T would add it one frame late.

Rule: if any dirtying hook fires while a cached walk is running, the cached walk stops
right after the current node's own work and **resumes as a full walk from that point**.
The 1.2 iterative walker keeps an explicit stack (node, next child); the stack for "just
finished node N" is rebuilt from N's parent chain (`+0x18`) up to the root being walked,
each level pointing at the next sibling. From there the walk is exactly the original
traversal, so everything after N, including T, is visited as in the original game. The
next frame is a full walk (the cache is dirty).

This rule is general: it also covers any other change made during a walk.

## 4. Cached walk structure

- The driver `0x48FDF0` still runs and calls the visit once per root, in its own order:
  loose nodes (`mgr+0x28`), then for each scene object the lists at `+0x8` and `+0x1C`.
  The cache stores, per root call, the root pointer and its range of cached nodes
  (post-order, as recorded during the full walk that built it).
- Cached frame: for each root call, check the root is the expected one; then for each
  cached node of that range (with prefetch a few entries ahead): if it is still active,
  run the game's own per-node work (`CallSelf`, as in 1.2-1.6).
- A root that does not match what the cache expects: full walk for that root, cache dirty.
  (Should never happen without a hook; counted.)
- Depth fallback (tree deeper than 4,096) as before: full walk, cache dirty.

## 5. Modes and safety

Walk modes: ORIGINAL / COMPARE / REPLACEMENT (unchanged, from 1.2) plus:

- **CACHE-COMPARE**: the game runs the proven full REPLACEMENT walk every frame. In
  parallel 1.7 keeps the cache with the section 2 rules and checks, every frame:
  1. clean frame: the nodes that did work are covered by the cache in order (as 1.6.1);
  2. on a frame where a hook fired during the walk: the stack rebuilt from the parent
     chain at that moment equals the real walker's stack (validates section 3);
  3. relevant / not relevant counts per hook (shows whether the churn is harmless).
  Any failure is logged in detail. Expected: 0 over long runs.
- **CACHED**: the cached walk of section 4. Locked until CACHE-COMPARE passes
  (`AllowCache=1` in the ini, like 1.3's AllowReplacement).
  Safety net: every N seconds (default 2) a full dry walk checks the cache; any
  mismatch logs, switches the cache off for the session and announces "Cache off".
- Hotkeys and voice as before; a new hotkey toggles REPLACEMENT <-> CACHED for A/B.

## 6. Logs

1.6.1 columns plus: `cached_frames`, `full_frames`, `resumes`, `root_mismatches`,
`relevant_hook_calls`, `irrelevant_hook_calls`, `stack_checks`, `stack_mismatches`,
`safety_checks`, `safety_failures`. `X3Perf-cache.log`: per-hook relevant / not relevant
counts every 60 s and details of any failure.

## 7. Research still needed (small)

- R5. Confirm the node argument location for each hook (register / stack) against the
  call sites (Ghidra shows most of them; StartAnim ESI, attach EAX, detach ECX,
  DetachToLoose ESI, destroy stack / EAX).
- R6. Confirm the parent pointer `+0x18` is always set for nodes in a child list and 0
  for root-level nodes (CACHE-COMPARE check 2 verifies this at run time too).
- R4 (from 1.6). What reads the camera list `0x590A48`. Not needed for correctness now
  (section 3 keeps it exact), only for understanding.

## 8. Risks

| Risk | Handling |
|---|---|
| A relevance rule misses a real change | CACHE-COMPARE must show 0 uncovered frames over long runs (normal, SETA, docking, jumps, X01 and X10) before CACHED is unlocked |
| Resume rebuilds the wrong stack | CACHE-COMPARE check 2 against the real walker's stack |
| Cached node freed | destroy of a relevant node or any object marks dirty before the next walk; 1.6.1 saw no frees outside the hooked functions |
| Hook check cost | ~1,500 hook calls/s in the home sector, each a hash lookup: negligible |
| Something unforeseen in CACHED | safety check every 2 s, automatic switch-off, voice announcement |

## 9. Confidence and expected gain

- Rules in section 2: MEDIUM-HIGH (follow from the code; proven only by CACHE-COMPARE).
- Resume in section 3: HIGH for the idea (it is the original traversal), checked at run time.
- Gain: home sector walk about 4.6 -> 2.8 ms per frame if the churn is harmless
  (MEDIUM: projection measured with a read-only pass; the per-node work may also get a
  little faster from prefetching). Quiet sectors gain little (walk already ~0.3 ms).
