// Test builds only. Route even direct Win32 registration calls to file-backed
// keys. No RegOverridePredefKey and no access to the user's Classes tree.
#pragma once
#include <windows.h>

namespace RegistryLab {
struct Profile {
    HKEY file{}, user{}, machine{}, classes{};
    Profile() {
        wchar_t path[MAX_PATH];
        const auto n = GetModuleFileNameW(nullptr, path, MAX_PATH);
        if (!n || n >= MAX_PATH) ExitProcess(101);
        auto end = wcsrchr(path, L'\\');
        if (!end || end-path > MAX_PATH-24) ExitProcess(101);
        lstrcpyW(end, L"\\ProbeSettings.dat");
        typedef LONG (WINAPI *Load)(LPCWSTR,PHKEY,REGSAM,DWORD,DWORD);
#pragma warning(suppress:4191)
        auto load = reinterpret_cast<Load>(GetProcAddress(GetModuleHandleW(L"advapi32.dll"), "RegLoadAppKeyW"));
        if (!load || load(path, &file, KEY_ALL_ACCESS, 0, 0) ||
            RegCreateKeyExW(file, L"ProbeUser", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &user, nullptr) ||
            RegCreateKeyExW(file, L"ProbeMachine", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &machine, nullptr) ||
            RegCreateKeyExW(file, L"ProbeClasses", 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &classes, nullptr))
            ExitProcess(102);
    }
    ~Profile() {
        RegCloseKey(user);
        RegCloseKey(machine);
        RegCloseKey(classes);
        RegCloseKey(file);
    }
};
inline Profile &Get() {
    static Profile profile;
    return profile;
}
}
#undef HKEY_CURRENT_USER
#undef HKEY_LOCAL_MACHINE
#undef HKEY_CLASSES_ROOT
#define HKEY_CURRENT_USER RegistryLab::Get().user
#define HKEY_LOCAL_MACHINE RegistryLab::Get().machine
#define HKEY_CLASSES_ROOT RegistryLab::Get().classes
