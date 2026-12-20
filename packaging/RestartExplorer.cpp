// Invoked by the installer finish page only. The lab build can only probe.
#define WIN32_LEAN_AND_MEAN
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <restartmanager.h>
#include <wchar.h>
#pragma comment(lib, "Rstrtmgr.lib")
#pragma comment(lib, "User32.lib")

static DWORD ShellPid()
{
  DWORD pid = 0;
  HWND shell = GetShellWindow();
  if (shell) GetWindowThreadProcessId(shell, &pid);
  return pid;
}

struct Session
{
  DWORD id = 0;
  bool active = false;
  ~Session() { if (active) RmEndSession(id); }
};

struct Process
{
  HANDLE handle;
  ~Process() { if (handle) CloseHandle(handle); }
};

#ifndef NSFWZIP_SETUP_LAB
static bool WaitForShell(DWORD previous)
{
  for (unsigned i = 0; i < 50; ++i) {
    const DWORD pid = ShellPid();
    if (pid && pid != previous) return true;
    Sleep(100);
  }
  return false;
}

// Never force a busy Explorer to exit. Even on a partial shutdown, ask
// Restart Manager to restore any application it closed.
static int Restart(DWORD session, HANDLE original, DWORD pid, const wchar_t *path)
{
  const DWORD status = RmShutdown(session, 0, nullptr);
  RmRestart(session, 0, nullptr);
  if (status && WaitForSingleObject(original, 0) != WAIT_OBJECT_0) return 8;
  if (WaitForShell(pid)) return 0;

  // A process which did not register for restart may need a fresh shell.
  // Only launch when the old process exited and the desktop is still absent.
  if (WaitForSingleObject(original, 0) != WAIT_OBJECT_0 || ShellPid()) return 9;
  STARTUPINFOW startup = {};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION pi = {};
  if (!CreateProcessW(path, nullptr, nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                      &startup, &pi)) return 10;
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  return WaitForShell(pid) ? 0 : 11;
}
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR args, int)
{
  const bool check = !wcscmp(args, L"--check");
#ifdef NSFWZIP_SETUP_LAB
  if (!check) return 1;
#else
  if (!check && wcscmp(args, L"--restart")) return 1;
#endif
  RM_UNIQUE_PROCESS shell = {};
  shell.dwProcessId = ShellPid();
  if (!shell.dwProcessId) return 2;
  Process original{OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE,
                               FALSE, shell.dwProcessId)};
  FILETIME exitTime, kernel, user;
  if (!original.handle || !GetProcessTimes(original.handle, &shell.ProcessStartTime,
                                          &exitTime, &kernel, &user)) return 3;
  wchar_t expected[MAX_PATH], path[MAX_PATH];
  DWORD size = ARRAYSIZE(path);
  UINT length = GetWindowsDirectoryW(expected, ARRAYSIZE(expected));
  if (!length || length >= ARRAYSIZE(expected) - 13 ||
      wcscat_s(expected, L"\\explorer.exe") ||
      !QueryFullProcessImageNameW(original.handle, 0, path, &size) ||
      _wcsicmp(expected, path)) return 4;

  Session session;
  wchar_t key[CCH_RM_SESSION_KEY + 1] = {};
  if (RmStartSession(&session.id, 0, key)) return 5;
  session.active = true;
  if (RmRegisterResources(session.id, 0, nullptr, 1, &shell, 0, nullptr)) return 6;
  RM_PROCESS_INFO info = {};
  UINT needed = 0, count = 1;
  DWORD reasons = 0;
  if (RmGetList(session.id, &needed, &count, &info, &reasons) || count != 1 ||
      reasons || info.Process.dwProcessId != shell.dwProcessId ||
      CompareFileTime(&info.Process.ProcessStartTime, &shell.ProcessStartTime) ||
      ShellPid() != shell.dwProcessId) return 7;
#ifdef NSFWZIP_SETUP_LAB
  return 0;
#else
  return check ? 0 : Restart(session.id, original.handle, shell.dwProcessId, expected);
#endif
}
