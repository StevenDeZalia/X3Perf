# X3Perf 1.19.1 (stage 2): formatting and names

The second stage of the style pass (see STYLE_GUIDE.md). No behaviour change:
- All sources formatted with clang-format, Google style, 80 columns (`.clang-format` in this
  folder; include order kept). Inline assembly, the byte-signature tables and the assembly macros
  are excluded (`// clang-format off` / `on`) because assembly is line-sensitive and the tables are
  aligned by hand.
- Google names: globals `g_snake_case` (474), constants `kName` (45, e.g. `kAddrDriver`,
  `kSigVisit`), enumerators `kName` (35, e.g. `kModeCached`, `kMathAvx`). Macros keep ALL_CAPS
  for now (stage 3 turns them into constants). Local variables and struct members: later stage.
- Runtime text now says 1.19.1 ("1 point 19 point 1"); same length as before, so no data moves.

Checked before handing over: with comments removed, the source equals 1.19 token for token
after applying the renames (34,864 tokens); syntax check clean.

Check on the laptop (no game test needed):
1. Run build.bat in this folder.
2. From C:\X3Logs\X3Perf run:  compare.bat 1.19 1.19.1
   Expected: .text IDENTICAL or "SAME INSTRUCTIONS ..., different order"; .rdata differs in a few
   more bytes than before (the version text).
