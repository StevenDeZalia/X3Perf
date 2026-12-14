# X3Perf 1.19.3 (stage 4): macros to typed constants

The fourth stage of the style pass (see STYLE_GUIDE.md). No behaviour change intended:
- 23 constant macros became `constexpr` constants with the same types as the old literals
  (plain numbers stay `int`, the `1u << n` sizes stay `unsigned`, game addresses are `DWORD`):
  `MAX_DEPTH` -> `kMaxDepth`, `ADDR_COLLIDE` -> `kAddrCollide`, `COLSNAP_SIZE` -> `kColSnapSize`, ...
- `RD(a)` (read game memory) became the inline function `GameDword(a)`, still a volatile read;
  `KT(a, i)` became `KeyTime(a, i)`.
- Kept as macros on purpose: `WIN32_LEAN_AND_MEAN`, `KEY_STUB` and `CHG_STUB` (they generate
  naked assembly stubs, which templates cannot).
- Runtime text says 1.19.3 (same length as before).

Checked before handing over: outside the 25 rewritten definitions, the source equals 1.19.2 token
for token after the renames (34,715 tokens); syntax check clean. This is the first stage where
identical machine code is likely but not guaranteed by construction (inline functions instead of
macros), so the compare result decides.

Check on the laptop:
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  .\compare.bat 1.19.2 1.19.3
   Expected: .text IDENTICAL or "SAME INSTRUCTIONS ...". If instructions differ I'll look at exactly
   which ones before anything else.
