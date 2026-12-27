// Load the unregistered DLL directly, and test the archive selection in memory.
#include <windows.h>
#include "fixture-path.h"
#include <shlobj.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
using Microsoft::WRL::ComPtr;

static void Check(HRESULT hr, const char *step) {
    if (FAILED(hr)) {
        std::fprintf(stderr, "%s failed: 0x%08lx\n", step, hr);
        std::exit(1);
    }
}

static void TestMenu(const std::wstring &folder, const wchar_t *archive) {
    const auto dll = LoadLibraryW((folder + L"\\7-zip.dll").c_str());
    if (!dll) Check(HRESULT_FROM_WIN32(GetLastError()), "LoadLibrary");
    auto factoryFn = reinterpret_cast<decltype(&DllGetClassObject)>(
        GetProcAddress(dll, "DllGetClassObject"));
    if (!factoryFn) Check(E_NOINTERFACE, "DllGetClassObject");
    {
        CLSID clsid{};
        Check(CLSIDFromString(L"{23170F69-40C1-278A-1000-000100020000}", &clsid), "CLSID");
        ComPtr<IClassFactory> factory;
        Check(factoryFn(clsid, IID_PPV_ARGS(&factory)), "Class factory");
        ComPtr<IShellExtInit> ext;
        Check(factory->CreateInstance(nullptr, IID_PPV_ARGS(&ext)), "IShellExtInit");
        ComPtr<IShellItem> item;
        Check(SHCreateItemFromParsingName(archive, nullptr, IID_PPV_ARGS(&item)), "Shell item");
        ComPtr<IDataObject> data;
        Check(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data)), "Selection");
        Check(ext->Initialize(nullptr, data.Get(), nullptr), "Initialize");
        ComPtr<IContextMenu> context;
        Check(ext.As(&context), "IContextMenu");
        HMENU menu = CreatePopupMenu();
        if (!menu) Check(E_FAIL, "CreatePopupMenu");
        HRESULT result = context->QueryContextMenu(menu, 0, 1, 32767, CMF_NORMAL);
        Check(result, "QueryContextMenu");
        int count = GetMenuItemCount(menu);
        DestroyMenu(menu);
        if (!HRESULT_CODE(result) || count <= 0) Check(E_FAIL, "Empty context menu");
        std::printf("PASS 7-zip.dll: %u command IDs, %d top-level entries (no registration)\n",
            static_cast<unsigned>(HRESULT_CODE(result)), count);
    }
    FreeLibrary(dll);
}

struct WindowProbe {
    DWORD pid;
    const wchar_t *archive;
    HWND window;
};

static BOOL CALLBACK FindArchive(HWND window, LPARAM arg) {
    auto &probe = *reinterpret_cast<WindowProbe *>(arg);
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == probe.pid) {
        wchar_t title[2048]{};
        GetWindowTextW(window, title, ARRAYSIZE(title));
        if (wcsstr(title, probe.archive)) {
            probe.window = window;
            return FALSE;
        }
    }
    return TRUE;
}

static void TestFileManager(const std::wstring &folder, const wchar_t *archive) {
    const std::wstring exe = folder + L"\\7zFM.exe";
    std::wstring args = L"\"" + exe + L"\" \"" + archive + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), &args[0], nullptr, nullptr, FALSE, 0, nullptr,
                        folder.c_str(), &si, &pi))
        Check(HRESULT_FROM_WIN32(GetLastError()), "Launch 7zFM");
    CloseHandle(pi.hThread);
    WindowProbe probe{pi.dwProcessId, archive, nullptr};
    for (int i = 0; i < 150 && !probe.window; ++i) {
        if (WaitForSingleObject(pi.hProcess, 100) != WAIT_TIMEOUT) break;
        EnumWindows(FindArchive, reinterpret_cast<LPARAM>(&probe));
    }
    if (probe.window) PostMessageW(probe.window, WM_CLOSE, 0, 0);
    DWORD code = 1;
    if (!probe.window || WaitForSingleObject(pi.hProcess, 5000) != WAIT_OBJECT_0)
        TerminateProcess(pi.hProcess, 1); // Only the temporary process created above.
    else
        GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    if (code != 0) Check(E_FAIL, "7zFM archive title or clean exit");
    std::puts("PASS 7zFM.exe: archive path in window title, clean exit");
}

int wmain(int argc, wchar_t **argv) {
    if (argc != 3 || !IsTestCopy(argv[1], L"upstream")) return 2;
    Check(OleInitialize(nullptr), "OleInitialize");
    TestMenu(argv[1], argv[2]);
    OleUninitialize();
    TestFileManager(argv[1], argv[2]);
    return 0;
}
