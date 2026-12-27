// Only the per-run copy created by tests/isolation.py may be launched.
// The marker binds a copy to its absolute path, so moving it invalidates it.
#pragma once
#include <string>
static bool IsTestCopy(const std::wstring &folder, const wchar_t *kind) {
    const std::wstring expected = folder + L"|" + kind;
    const std::wstring marker = folder + L"\\.test-profile";
    const HANDLE f = CreateFileW(marker.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (f == INVALID_HANDLE_VALUE) return false;
    std::wstring actual(expected.size()+1, L'\0');
    DWORD bytes = 0;
    const bool ok = ReadFile(f, &actual[0], DWORD(actual.size()*sizeof(wchar_t)), &bytes, nullptr)
        && bytes == expected.size()*sizeof(wchar_t);
    CloseHandle(f);
    return ok && actual.compare(0,expected.size(),expected)==0;
}
