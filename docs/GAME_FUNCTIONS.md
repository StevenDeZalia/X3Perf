# X3TC 3.4 (Steam): game functions and data in plain English

A reference to the parts of `X3TC.exe` that X3Perf has identified: what each function or data
address does, how it is called, how sure we are, and where the knowledge comes from. Use it to find
your way around the game's code in a disassembler, or to build on X3Perf's work.

- **Executable:** X3: Terran Conflict 3.4, Steam version, `X3TC.exe` SHA-256
  `17584e3947f388fe513670c70b24fcc35e6ce55f7e48eac38ef93c1c612426b4`, fixed base 0x00400000.
  Every address here is for that file only. Another build (for example GOG, if it differs) has other
  addresses.
- **Names are ours.** The executable has no symbols, so every name is X3Perf's, chosen to describe
  what the code does.
- **Contents:** facts only (addresses, calling conventions, behaviour). No decompiled or copied
  game code. For interoperability and modding; not affiliated with or endorsed by Egosoft.
- **Symbol file:** [x3tc-3.4-steam-symbols.txt](x3tc-3.4-steam-symbols.txt) has the same names as
  `name address` lines for Ghidra (*Script Manager > ImportSymbolsScript.py*), so the names appear
  on the code when you open the executable. Each name starts with `X3_`. The file has no header
  line, because the import script reads every line as a symbol; its origin and licence are stated
  here.
- **Licence:** MIT, like the rest of X3Perf ([LICENSE](../LICENSE)). If you use this, please credit
  X3Perf (https://github.com/StevenDeZalia/X3Perf).

**Confidence:** HIGH = confirmed by running code against it (shadow checks, hooks that work, logged
values), or plain from the code (a Windows API name, a format string). MEDIUM = clear from reading
the code, not yet tested. LOW = a first reading; treat as a guess.

**Sources:** *Hook* = X3Perf patches or wraps it, with its bytes checked at start-up (the signature
tables in `source/src`); *Shadow* = X3Perf's checks compared it with its own code over millions of
calls; *Decompile* = read from the Ghidra decompile (2026-12-08); *Map* = the frame map of
2026-12-22 (ARCHITECTURE.md, "The game's frame loop"); *Ext* = an outside project's notes (see
"External references" below): a hint until confirmed, never a source on its own.

**Calling conventions:** `stdcall` (arguments on the stack, callee removes them), `cdecl` (caller
removes them), `thiscall` (object in ECX); "node in ESI" means a register argument, as the game's
compiler often passes values in registers.

## 1. Program start and the frame loop

| Address | Name | How it is called | What it does | Confidence | Source | X3Perf |
|---|---|---|---|---|---|---|
| 0x4D3C90 | WinMain | Windows entry from the C runtime | Program entry; calls AppRun | MEDIUM | Decompile (call graph) | |
| 0x4035F0 | AppRun | one argument | Calls GameMain, then shuts down | MEDIUM | Decompile | |
| 0x403690 | GameMain | thiscall | Start-up (memory, settings, command-line switches such as `-noabout`, `-story`, `-tutorial`, `-galedit`; graphics, sound, script engine), then a loop over game modes, each run by GameModeLoop. X3-reconstruction (Ext) names the same address CL_GameMain | HIGH | Decompile | |
| 0x404800 | GameModeLoop | no arguments | Loads one game mode and runs **the frame loop** until the mode ends. Every per-frame stage below is a direct call from here (call sites in section 1.1) | HIGH | Decompile, Map | Planned: a timer per stage (P-1) |
| 0x402C60 | FatalExit | one argument (exit code) | Ends the program with an error code; does not return | MEDIUM | Decompile | |

### 1.1 Stages of one frame, in order

| Order | Call site | Function | Name | What it does | Confidence |
|---|---|---|---|---|---|
| 1 | 0x404A9C | 0x4F4090 | SteamTick | Calls `SteamAPI_RunCallbacks`; achievement / stats state | HIGH |
| 2 | 0x404AAA | 0x4D1C70 | PauseTiming | Timing while the game is paused (mode flag bit 0 only); reads the performance counter. X3-reconstruction (Ext) has this address as the game-clock update (S_UpdateGameClocks), which waits, spinning, until a whole millisecond has passed; to check against the code before the name changes | MEDIUM |
| 3 | 0x404ACC | 0x4B1370 | TimerUpdate | Reads the performance counter and walks a list; ~0.5 ms per calm frame in the 1.17.2 profile (ROADMAP R-2) | MEDIUM |
| 4 | 0x404AD1 | 0x4D2D90 | PumpMessages | Windows message loop (`PeekMessage`, `DispatchMessage`); the window procedure runs from here | HIGH |
| 5 | 0x404AD6 | 0x49A820 | SoundUpdate | Sound: loads and plays .wav samples | MEDIUM |
| 6 | 0x404ADB | 0x49FE00 | ScriptEngineTick | Runs the script engine for this frame (game logic, ship AI): calls KcInterpreter | HIGH |
| 7 | 0x404AE0 | 0x4989E0 | EventCallbacks | Walks a list of entries and calls their handlers through function pointers | LOW |
| 8 | 0x404AEE | 0x48FDF0 | SceneWalkDriver | The scene / animation walk (section 2) | HIGH |
| 9 | 0x404AF3 | 0x43AF40 | UniverseUpdate | Object updates, including the collision pass (section 3); about 800 functions reachable from it | MEDIUM |
| 10 | 0x404B0B | 0x45C130 | ListItemUpdate | Called for each entry of type 1 in a world list (`[0x604640]+8`) | LOW |
| 11 | 0x404B2E | 0x4D3440 | ReadKeyboard | Reads keyboard state; input then goes to the scripts as events (ScriptSendEvent) | MEDIUM |
| 11 | 0x404D97 | 0x405260 | MenuFrame | The frame path for menu modes instead of stage 11 above | MEDIUM |
| 12 | 0x404F16 | 0x417D90 | RenderPart1 | Large rendering-side function (scene and camera work) | LOW |
| 13 | 0x404F1B | 0x41E5D0 | RenderHud | Draws the interface and HUD (number formatting such as "%1.3f K") | LOW-MEDIUM |
| 14 | 0x404F20 | 0x4728C0 | RenderLists | Builds draw lists; contains the transform pass (0x4729B9-0x4729EC); calls 0x47C000-0x47D1C0 | MEDIUM |
| 15 | 0x404F3D | 0x4975B0 | AutoDetail | Automatic detail control: lowers the detail level (GameState +0x748, 0-100) in steps of 5 while the frame rate stays low, raises it again when fast | HIGH |
| 16 | 0x404F5E | 0x4E37F0 | EndFrame | End of the frame: draws the fps overlay when enabled, calls PresentWrapper | HIGH |

Before the loop starts, 0x404A44-0x404A71 call stages 3-7 twice (mode loading). A save, when
requested (AppState +0x4A0 bit 2), runs SaveGame 0x405510 inside the loop.

### 1.2 Other frame-related functions

| Address | Name | How it is called | What it does | Confidence | Source | X3Perf |
|---|---|---|---|---|---|---|
| 0x4DA500 | PresentWrapper | no arguments; one caller 0x4E3817 | Presents the finished frame through Direct3D 9 | HIGH | Hook | Timed (frame interval) |
| 0x4F3410 | SaveScreenshot | | Saves `x3screen%05d` screenshots | HIGH | Decompile | |
| 0x405510 | SaveGame | four arguments | Writes a save game (called after the "BeforeSave" script event) | MEDIUM | Decompile | |
| 0x4A2D30 | KcInterpreter | thiscall (engine object in ECX), one argument | The script engine's virtual machine: a switch over 0xB1 (177) instructions. Runs the KC game logic and MSCI scripts | HIGH | Decompile (ROADMAP R-8) | |
| 0x49FC00 | ScriptSendEvent | variable arguments | Passes a named event to the scripts ("InputMouseDelta", "MouseInput", "BeforeSave", ...) | MEDIUM | Decompile | |

## 2. Scene graph and animation

The game keeps a scene graph of nodes (about 54,000 in the benchmark save's home sector; about
12,000 animate). Each frame the walk driver visits the root lists and every node below them.

| Address | Name | How it is called | What it does | Confidence | Source | X3Perf |
|---|---|---|---|---|---|---|
| 0x48FDF0 | SceneWalkDriver | no arguments | The per-frame walk: first the loose-node list (manager +0x28; loop at 0x48FE07), then each scene's root lists at +8 and +0x1C (0x48FE1A-0x48FE5A), visiting every node | HIGH | Hook, Shadow | Replaced by the cached walk (C-1) |
| 0x48FB50 | SceneVisit | thiscall, node in ECX | Visits one node: its children first, then its own work at 0x48FB84 (post-order); contains a per-millisecond event loop (top 0x48FC60, increment 0x48FD45, exit 0x48FD52) | HIGH | Hook, Shadow | Called by the cached walk |
| 0x48E4C0 | ScenePose | node is the first stack argument | Computes a node's pose for the current time: keyframe search, rotation interpolation; handles looping, stopping and animation events | HIGH | Shadow | |
| 0x497390 | KeySearch | | Binary search for the keyframe pair around a time; called from ScenePose at 0x48E5D4, 0x48E798 and 0x48E9A0 | HIGH | Hook, Shadow | Hinted search (last frame's index first) |
| 0x4F2240 | QuatSlerp16 | | Quaternion interpolation (slerp) on x87, with 16.16 fixed-point results | HIGH | Hook, Shadow | SSE2 / AVX versions (C-2) |
| 0x48F170 | StartAnimById | node in EAX | Starts an animation on a node by id | MEDIUM | Decompile | |
| 0x48F1E0 | StartAnimA | node in ESI; ECX, EDX and 3 stack arguments, callee removes them | Starts an animation on a node | HIGH | Hook | Change hook |
| 0x48F3E0 | StartAnimB | node in ESI; EAX, EDI; returns AL | Starts an animation on a node (second form) | HIGH | Hook | Change hook |
| 0x48F460 | StopAnim | node in ESI | Stops a node's animation | HIGH | Hook | Change hook |
| 0x48F4C0 | AnimRemaining | node in EDI | Time left in a node's animation | MEDIUM | Decompile | |
| 0x48F350 | FireEvents | node is the first stack argument | Fires a node's animation events | MEDIUM | Decompile | |
| 0x48F730 | KeyframeEvent | node is the first stack argument | Handles an event attached to a keyframe | HIGH | Hook | Change hook |
| 0x487980 | FindChildByName | | Finds a child node by name | MEDIUM | Decompile | |
| 0x4875B0 | NodeCreateA | returns the new node (EBX at its success return 0x4876DE) | Creates a scene node (0x270 bytes) | HIGH | Hook | Change hook |
| 0x488E40 | NodeCreateB | returns the new node (EDI at 0x488F15) | Creates a scene node (0x270 bytes), second form | HIGH | Hook | Change hook |
| 0x489510 | NodeCreateExt | returns the new node (EDI at 0x48965C) | Creates an extended node (0x790 bytes) | HIGH | Hook | Change hook |
| 0x47A690 | NodeClone | | Copies a node | HIGH | Hook | Change hook |
| 0x48A640 | AttachToObjA | node in EAX | Attaches a node to an object | HIGH | Hook | Change hook |
| 0x48A7C0 | AttachToParent | node in EAX | Attaches a node under a parent node | HIGH | Hook | Change hook |
| 0x48A840 | AttachToObjB | node in EAX | Attaches a node to an object (second form) | HIGH | Hook | Change hook |
| 0x48A730 | DetachFromObj | node in ECX | Detaches a node from its object | HIGH | Hook | Change hook |
| 0x48A890 | DetachToLoose | node in ESI | Detaches a node into the loose-node list | HIGH | Hook | Change hook |
| 0x488480 | NodeDestroy | node is the first stack argument | Destroys a node | HIGH | Hook | Change hook |
| 0x489680 | NodeDestroyExt | node in EAX | Destroys an extended node | HIGH | Hook | Change hook |
| 0x48A390 | ObjectDestroy | | Destroys an object and its nodes | HIGH | Hook | Change hook |
| 0x416310 | SetLinkDirect | | Sets a node's animation link (+0x258) and path index (+0x25C) directly | HIGH | Hook | Counted |
| 0x47D250 | RootListSort | cdecl, one argument (the list) | Sorts an object's root list; found with hardware data breakpoints (1.7.3) | HIGH | Hook | Wrapped: records the order change |

## 3. Collision and proximity

| Address | Name | How it is called | What it does | Confidence | Source | X3Perf |
|---|---|---|---|---|---|---|
| 0x45DC90 | CollisionPass | stdcall, one argument (the world object); called once per frame from 0x43AF6F | Tests pairs of objects in 32 object lists for closeness and collision | HIGH | Hook, Shadow | Wrapped and timed; trusted-order skipping (C-3) |
| 0x45DE54 | CollisionPairStart | code location (EBX = outer object, ESI = inner object) | Start of each pair in the pass's loop | HIGH | Hook, Shadow | Skips pairs the game would reject |
| 0x45E9D0 | CollisionPairNext | code location | Moves to the next pair | HIGH | Hook | |
| 0x45E9E1 | CollisionLoopEnd | code location | End of the pair loop | HIGH | Hook | |
| 0x45D250 | CollisionGenericAccept | code location | The generic accept path of the pair test | HIGH | Hook | Counted |

Reject rules and object fields: ARCHITECTURE.md, "Collision / proximity pass".

## 4. Graphics, input and system

| Address | Name | How it is called | What it does | Confidence | Source | X3Perf |
|---|---|---|---|---|---|---|
| 0x4B9330 | GetTexMatrixParam | | Helper that asks D3DX for the effect parameter "g_TexMatrix" (`GetParameterByName`) on every draw | HIGH | Decompile, Hook (D3DX side) | Answer cached (R-1) |
| 0x4C0370 | MeshDraw | | Draws a mesh; asks D3DX for its technique by name (`GetTechniqueByName`) | HIGH | Decompile | |
| 0x4FB456 | XInputGetStateThunk | `jmp [0x532304]` | Calls `XInputGetState` (XINPUT1_3 ordinal 2); called from 0x4CE458, 0x4D420B and 0x4D5DE4 (in practice once per frame from 0x4D5DE4) | HIGH | Hook | "No controller" answered for 1 s (C-4) |
| 0x5304D0 | SehHandler | | The game's structured-exception handler (C runtime) | HIGH | Hook (copied into X3Perf's SEH frames) | |

The game's D3DX calls go to Microsoft's `d3dx9_37.dll`; its functions are named from Microsoft's
public symbols, not listed here (ROADMAP R-1 and `source/src/d3dx_*.inc`).

## 5. Global data

| Address | Name | What it holds | Confidence | Source |
|---|---|---|---|---|
| 0x57FDA0 | AppState (pointer) | Application state: +0x4D8 current game mode, +0x4DC / +0x4E0 mode arguments, +0x4E4-0x4EC next mode, +0x4A0 flags (bit 0 paused, bit 2 save requested), +0x418 script context, +0x4F0-0x4FC fps-statistics overlay | MEDIUM | Decompile |
| 0x603064 | GameState (pointer) | Game state: +0x718 game time in milliseconds (used by the walk and ScenePose), +0x724 frame counter (one per loop), +0x728 frame rate used by the fps overlay, +0x748 detail level 0-100 (AutoDetail), +0x108 / +0xFC flags | MEDIUM (+0x718 HIGH) | Decompile, Shadow |
| 0x60306C | InputState (pointer) | Keyboard and mouse state: +0x414 / +0x416 mouse deltas, +0x418 wheel, +0x438 / +0x43C buttons | MEDIUM | Decompile |
| 0x603288 | SteamState (pointer) | Steam interface state used by SteamTick | MEDIUM | Decompile |
| 0x604640 | World (pointer) | +8: a list of entries updated by ListItemUpdate (type field at entry +0x48) | LOW | Decompile |
| 0x60464C | SceneManager (pointer) | The scene graph: +0x0C node registry (live node count at registry +0x0C), +0x18 linked list of scenes (each with root lists at +8 and +0x1C), +0x28 loose-node list, +0x80 animation table (indexed by node +0x258), +0x24 flags | HIGH | Hook, Shadow |
| 0x604708 | SceneWalkList | Read by the walk driver when it moves from the loose list to the scene lists (0x48FE14); exact role not yet known | LOW | Hook |
| 0x604C34 | PresentState | Read at the start of PresentWrapper (Direct3D device side) | LOW | Hook |
| 0x532304 | Import: XInputGetState | Import table slot for XINPUT1_3 ordinal 2 | HIGH | Hook |
| 0x564AF0 | (float constant) | Constant read by the pose maths before the slerp | MEDIUM | Hook |

A list ends at the node whose link is 0; list headers are `{Head, 0, TailPred}` with the end
marker at header + 4.

## 6. Structures

### 6.1 Scene node (0x264 bytes used; allocated 0x270, extended nodes 0x790)

| Offset | Field | Meaning | Confidence |
|---|---|---|---|
| +0x000 | next | Next node in the sibling list | HIGH |
| +0x004 | prev | Previous node in the sibling list | MEDIUM |
| +0x00C | childHead | First child | HIGH |
| +0x010 | childTail | Child list end marker (0) | MEDIUM |
| +0x014 | childTailPred | Last child | MEDIUM |
| +0x018 | parent | Parent node (used to rebuild the path up to the root) | HIGH |
| +0x1E0 | animStart | Animation start time | HIGH |
| +0x1E4 | animNow | Game time at the last visit | HIGH |
| +0x1E8 | animPos | Animation position | MEDIUM |
| +0x1EC | animEnd | Animation end / length | MEDIUM |
| +0x1F0 | eventTarget | Keyframe event target | LOW |
| +0x1F4 | flags | 0x1 pose, 0x200 stopped, 0x1000 event list; 0x10, 0x2000, 0x4000 and 0x8000 are used by ScenePose, meaning not yet known | HIGH (0x1, 0x200), MEDIUM (0x1000), LOW (others) |
| +0x250 | soundSlot | Index into a callback table (sound) | LOW |
| +0x254 | soundHandle | Argument for that callback | LOW |
| +0x258 | link | Animation id ("cut"), key into SceneManager +0x80; 0 = no animation | HIGH |
| +0x25C | pathIndex | Index into the animation's paths (0x58 bytes each) | HIGH |
| +0x260 | pathData | Copied from path +0x38 | MEDIUM |

A node does animation work in a frame when it has a link and is not stopped (flag 0x200), or when
it is forced active; this rule is what X3Perf's cached walk relies on, and its safety checks have
confirmed it over billions of visits (ARCHITECTURE.md, "Scene / animation walk").

### 6.2 Collision object (fields used by the pass)

| Offset | Meaning | Confidence |
|---|---|---|
| +0x40 / +0x44 | Flags | HIGH |
| +0x48 | Type | HIGH |
| +0x4A | Subtype | HIGH |
| +0x50 | The 32 object lists (each 0xC bytes) of the world object passed to CollisionPass | HIGH |
| +0x70 | Pointer to the position (+0x30 / +0x34 / +0x38 = x / y / z) | HIGH |
| +0xA4 | Radius | HIGH |

## External references

Other projects that document the same executable (more in [RELATED.md](RELATED.md)). Their findings are hints for this document:
an entry changes only when X3Perf confirms it against the game's code or a running check, and the
row then says which project pointed the way. Nothing is copied from them.

- **X3 Engine Reconstruction** by pakompom and contributors (MIT licence for their own code):
  https://github.com/pakompom/X3-reconstruction. A reverse-engineered C++20 engine for Terran
  Conflict, Albion Prelude and Farnham's Legacy. Its "TC" addresses are for this same executable:
  of five spot-checked addresses, four (0x41F1D0, 0x435B90, 0x43AE50, 0x4E9E80) are function starts
  in X3TC.exe 3.4 Steam and one (0x4251A0) is the instruction inside a function that its comment
  describes (2026-12-23). Agreements so far: 0x403690 (GameMain);
  the settings bits that X3Perf 1.19.28 decodes from the launcher code (VideoD3DFlags bit 0
  antialiasing and bit 23 Automatic Quality Control; VideoD3DFlags2 bits 7 glow, 8 environment
  mapping off, 9 anisotropic filtering, 10 low-quality bump maps, 11 ship colour variations off,
  12 dynamic lights off, 13 vertex size optimisation off, 14 manual codec control off, shown in the
  launcher as "Use Alternative Video Playback"; VideoFlags bit 27 window). To check: 0x4D1C70 (see
  its row).

## Adding to this document

Each new finding goes in with its address, a descriptive name, the calling convention, what it
does, a confidence label and the source, and in the symbol file as `name address`. A name is
changed only when the code shows the old one was wrong (note the old name in the row).
