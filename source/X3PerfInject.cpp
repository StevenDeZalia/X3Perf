// X3PerfInject.exe - loads X3Perf.dll into an already running X3TC.exe.
//
// Start the game from Steam as usual, then run this. Attaching to the running
// game avoids Steam relaunching the exe. It never modifies any file.
// Build as 32-bit (x86) so LoadLibraryW resolves in the 32-bit game.

#if !defined(_M_IX86)
#error X3PerfInject must be built as 32-bit x86 (use the "x86 Native Tools Command Prompt").
#endif

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <wchar.h>
#include <stdlib.h>
#include <string.h>

static DWORD FindProcess(const wchar_t* name) {
  DWORD pid = 0;
  HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (snap == INVALID_HANDLE_VALUE) return 0;
  PROCESSENTRY32W pe;
  pe.dwSize = sizeof(pe);
  if (Process32FirstW(snap, &pe)) {
    do {
      if (_wcsicmp(pe.szExeFile, name) == 0) {
        if (pid) {
          wprintf(L"More than one %s is running; close the extras first.\n",
                  name);
          pid = 0;
          break;
        }
        pid = pe.th32ProcessID;
      }
    } while (Process32NextW(snap, &pe));
  }
  CloseHandle(snap);
  return pid;
}

static bool AlreadyLoaded(DWORD pid, const wchar_t* dll_name) {
  HANDLE snap =
      CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
  if (snap == INVALID_HANDLE_VALUE) return false;
  MODULEENTRY32W me;
  me.dwSize = sizeof(me);
  bool found = false;
  if (Module32FirstW(snap, &me)) {
    do {
      if (_wcsicmp(me.szModule, dll_name) == 0) {
        found = true;
        break;
      }
    } while (Module32NextW(snap, &me));
  }
  CloseHandle(snap);
  return found;
}

int wmain() {
  wchar_t dll[MAX_PATH];
  GetModuleFileNameW(NULL, dll, MAX_PATH);
  wchar_t* slash = wcsrchr(dll, L'\\');
  if (!slash) return 1;
  wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - dll), L"X3Perf.dll");
  if (GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES) {
    wprintf(L"X3Perf.dll not found next to this program: %s\n", dll);
    return 1;
  }

  DWORD pid = FindProcess(L"X3TC.exe");
  if (!pid) {
    wprintf(
        L"X3TC.exe is not running. Start the game first, then run this "
        L"again.\n");
    return 1;
  }
  if (AlreadyLoaded(pid, L"X3Perf.dll")) {
    wprintf(L"X3Perf is already loaded in this game session.\n");
    return 0;
  }

  HANDLE proc =
      OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION |
                      PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ,
                  FALSE, pid);
  if (!proc) {
    wprintf(L"Could not open X3TC.exe (error %lu).\n", GetLastError());
    return 1;
  }

  // A tiny loader stub runs inside the game: it calls LoadLibraryW and records
  // both the module handle and GetLastError, so a failure can be explained.
  // Layout of the remote block: [0] HMODULE, [4] error, [8] path, then code.
  HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
  DWORD p_load = reinterpret_cast<DWORD>(GetProcAddress(k32, "LoadLibraryW"));
  DWORD p_err = reinterpret_cast<DWORD>(GetProcAddress(k32, "GetLastError"));
  SIZE_T path_bytes = (wcslen(dll) + 1) * sizeof(wchar_t);
  SIZE_T code_off = (8 + path_bytes + 15) & ~(SIZE_T)15;
  BYTE stub[] = {
      0x56,                       // push esi
      0x8B, 0x74, 0x24, 0x08,     // mov esi,[esp+8]   (block address)
      0x8D, 0x46, 0x08,           // lea eax,[esi+8]   (path)
      0x50,                       // push eax
      0xB8, 0,    0,    0,    0,  // mov eax,LoadLibraryW
      0xFF, 0xD0,                 // call eax
      0x89, 0x06,                 // mov [esi],eax
      0xB8, 0,    0,    0,    0,  // mov eax,GetLastError
      0xFF, 0xD0,                 // call eax
      0x89, 0x46, 0x04,           // mov [esi+4],eax
      0x5E,                       // pop esi
      0x33, 0xC0,                 // xor eax,eax
      0xC2, 0x04, 0x00            // ret 4
  };
  memcpy(stub + 10, &p_load, 4);
  memcpy(stub + 19, &p_err, 4);

  SIZE_T total = code_off + sizeof(stub);
  BYTE* local = static_cast<BYTE*>(calloc(1, total));
  memcpy(local + 8, dll, path_bytes);
  memcpy(local + code_off, stub, sizeof(stub));

  BYTE* remote = static_cast<BYTE*>(VirtualAllocEx(
      proc, NULL, total, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
  if (!remote || !WriteProcessMemory(proc, remote, local, total, NULL)) {
    wprintf(L"Could not write into X3TC.exe (error %lu).\n", GetLastError());
    free(local);
    CloseHandle(proc);
    return 1;
  }
  free(local);

  HANDLE th = CreateRemoteThread(
      proc, NULL, 0,
      reinterpret_cast<LPTHREAD_START_ROUTINE>(remote + code_off), remote, 0,
      NULL);
  if (!th) {
    wprintf(L"Could not start the loader thread (error %lu).\n",
            GetLastError());
    CloseHandle(proc);
    return 1;
  }

  DWORD wait = WaitForSingleObject(th, 15000);
  CloseHandle(th);
  DWORD res[2] = {0, 0};
  ReadProcessMemory(proc, remote, res, sizeof(res), NULL);
  if (wait == WAIT_OBJECT_0) VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
  CloseHandle(proc);

  if (wait != WAIT_OBJECT_0) {
    wprintf(
        L"The loader thread did not finish within 15 s (game busy or "
        L"frozen?).\n");
    return 1;
  }
  if (!res[0]) {
    const wchar_t* why = L"";
    switch (res[1]) {
      case 2:
      case 3:
      case 126:
        why = L"(file or a dependency not found)";
        break;
      case 5:
        why = L"(access denied - antivirus or folder permissions?)";
        break;
      case 193:
        why = L"(not a valid 32-bit DLL)";
        break;
      case 1114:
        why = L"(the DLL's startup code failed)";
        break;
      case 225:
      case 1260:
      case 4551:
        why = L"(blocked by Windows security policy or antivirus)";
        break;
    }
    wprintf(L"LoadLibrary failed inside the game: error %lu %s\n", res[1], why);
    return 1;
  }
  wprintf(
      L"X3Perf.dll loaded into X3TC.exe (pid %lu). Check X3Perf.log next to "
      L"the DLL.\n",
      pid);
  return 0;
}
