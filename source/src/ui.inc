// X3Perf - src/ui.inc (part of X3Perf.cpp; included once, in order, by
// X3Perf.cpp). Game window title and the walk / maths mode switches. Not a
// standalone file: it relies on the declarations of the files included before
// it.

// v1.2: Ctrl+Shift+F9 cycles the allowed modes; switches only between frames
// v1.3: Ctrl+Shift+F10 toggles ORIGINAL <-> REPLACEMENT directly (A/B timing)
static bool g_hotkey2_down;
static BOOL CALLBACK FindGameWindow(HWND w, LPARAM) {
  DWORD pid = 0;
  GetWindowThreadProcessId(w, &pid);
  if (pid == GetCurrentProcessId() && IsWindowVisible(w) &&
      GetWindow(w, GW_OWNER) == NULL) {
    g_game_wnd = w;
    return FALSE;
  }
  return TRUE;
}
// v1.5: window title shows both walk mode and math path
static void UpdateTitle(void) {
  if (!g_game_wnd) {
    EnumWindows(FindGameWindow, 0);
    if (g_game_wnd)
      GetWindowTextA(g_game_wnd, g_base_title, sizeof(g_base_title));
  }
  if (!g_game_wnd) return;
  char t[400], math[40];
  if (g_math_path == kMathAuto)
    _snprintf_s(math, sizeof(math), _TRUNCATE, "AUTO-%s",
                kMathNames[g_math_active]);
  else
    _snprintf_s(math, sizeof(math), _TRUNCATE, "%s", kMathNames[g_math_path]);
  _snprintf_s(
      t, sizeof(t), _TRUNCATE, "%s [X3Perf: Walk %s | Math %s%s | Keys %s%s]",
      g_base_title, kModeNames[g_mode], math,
      g_math_compare_active ? " (compare)" : "",
      !g_key_ok     ? "off"
      : !g_key_fast ? "Original"
      : g_key_hint  ? (g_key_prefetch ? "Fast hint+prefetch" : "Fast hint")
                    : (g_key_prefetch ? "Fast prefetch" : "Fast slots"),
      g_key_ok && g_key_compare ? " (compare)" : "");
  SetWindowTextA(g_game_wnd, t);
}

static void SwitchMode(
    ULONGLONG now, int next)  // v1.3: walk mode, shared by both walk hotkeys
{
  FlushWindow(now);  // close the window under the old mode
  g_mode = next;
  Log(g_log, "# %.1f s: mode switched to %s\n", (now - g_start_tick) / 1000.0,
      kModeNames[g_mode]);
  UpdateTitle();
  char say[64];
  _snprintf_s(say, sizeof(say), _TRUNCATE, "Walk: %s", kWalkSpoken[g_mode]);
  Announce(say, g_mode);
}
static void SwitchMath(ULONGLONG now, int next) {
  FlushWindow(now);
  g_math_path = next;
  g_math_active = ResolvePath(next);
  Log(g_log, "# %.1f s: math path %s (running %s)\n",
      (now - g_start_tick) / 1000.0, kMathNames[g_math_path],
      kMathNames[g_math_active]);
  UpdateTitle();
  char say[64];
  MathSpoken(say, sizeof(say));
  Announce(say, 10);
}
