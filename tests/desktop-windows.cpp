// Windows 10 x64 integration probe. No Explorer registration needed.
#include <windows.h>
#include "fixture-path.h"
#include <tlhelp32.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <cstdio>
#include <string>
#include "C/NsfwZip.h"
using Microsoft::WRL::ComPtr;
using std::wstring;
#define CHECK(condition) do { if (!(condition)) throw #condition; } while (0)

static void menus(const wstring &original, const wstring &app, const wchar_t *file) {
    const wstring paths[] = { original + L"\\7-zip.dll", app + L"\\NSFW-ZipShell.dll" };
    CLSID ids[2]{};
    CHECK(SUCCEEDED(CLSIDFromString(L"{23170F69-40C1-278A-1000-000100020000}", &ids[0])));
    CHECK(SUCCEEDED(CLSIDFromString(NSFWZIP_WIDE(NSFWZIP_CLSID), &ids[1])));
    ComPtr<IShellItem> item;
    ComPtr<IDataObject> data;
    CHECK(SUCCEEDED(SHCreateItemFromParsingName(file, nullptr, IID_PPV_ARGS(&item))));
    CHECK(SUCCEEDED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data))));
    HMENU menu = CreatePopupMenu();
    CHECK(menu);
    ComPtr<IContextMenu> ctx[2];
    for (int i = 0; i < 2; ++i) {
        HMODULE dll = LoadLibraryW(paths[i].c_str());
        CHECK(dll);
        auto get = reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(dll, "DllGetClassObject"));
        CHECK(get);
        ComPtr<IClassFactory> factory;
        CHECK(get(ids[1-i], IID_PPV_ARGS(&factory)) == CLASS_E_CLASSNOTAVAILABLE);
        CHECK(SUCCEEDED(get(ids[i], IID_PPV_ARGS(&factory))));
        ComPtr<IShellExtInit> ext;
        CHECK(SUCCEEDED(factory->CreateInstance(nullptr, IID_PPV_ARGS(&ext))));
        CHECK(SUCCEEDED(ext->Initialize(nullptr, data.Get(), nullptr)));
        CHECK(SUCCEEDED(ext.As(&ctx[i])));
        const int first = GetMenuItemCount(menu);
        HRESULT hr = ctx[i]->QueryContextMenu(menu, first, 1 + i * 1000, 999 + i * 1000, CMF_NORMAL);
        CHECK(SUCCEEDED(hr) && HRESULT_CODE(hr) && GetMenuItemCount(menu) > first);
        bool found = false;
        for (int j = first; j < GetMenuItemCount(menu); ++j) {
            wchar_t label[256]{};
            GetMenuStringW(menu, j, label, 256, MF_BYPOSITION);
            if (wcsstr(label, i ? L"NSFW-Zip" : L"7-Zip")) found = true;
        }
        // The original may be configured without a cascading menu.
        if (i) CHECK(found);
        bool hasVerb = false;
        for (unsigned j = 0; j < HRESULT_CODE(hr); ++j) {
            wchar_t verb[256]{};
            if (ctx[i]->GetCommandString(j, GCS_VERBW, nullptr, (LPSTR)verb, 256) == S_OK) {
                const bool own = wcsncmp(verb, L"NSFWZip", 7) == 0;
                if (!i) CHECK(!own);
                else if (own) hasVerb = true;
            }
        }
        if (i) CHECK(hasVerb);
        printf("PASS %s COM class, verbs, %u menu IDs (cascade %s)\n",
            i ? "NSFW-Zip" : "7-Zip", unsigned(HRESULT_CODE(hr)), found ? "yes" : "no");
    }
    DestroyMenu(menu);
}

static wstring caption(HWND w) {
    wchar_t buf[4096]{};
    GetWindowTextW(w, buf, 4096);
    return buf;
}
struct Window {
    PROCESS_INFORMATION pi{};
    HWND main{};
    struct Search {
        DWORD pid;
        const wchar_t *cls;
        HWND result;
    };
    HWND find(const wchar_t *cls) const {
        Search s{pi.dwProcessId, cls};
        EnumWindows([](HWND h, LPARAM l) -> BOOL {
            auto &s = *reinterpret_cast<Search *>(l);
            DWORD pid;
            GetWindowThreadProcessId(h, &pid);
            wchar_t name[256]{};
            if (s.pid == pid && GetClassNameW(h, name, 256) && !wcscmp(name, s.cls)) {
                s.result = h;
                return FALSE;
            }
            return TRUE;
        }, (LPARAM)&s);
        return s.result;
    }
    void open(const wstring &exe, const wchar_t *cls, const wstring &file) {
        STARTUPINFOW startup{sizeof(startup)};
        startup.dwFlags = STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        wstring cmd = L"\"" + exe + L"\"";
        if (!file.empty()) cmd += L" \"" + file + L"\"";
        CHECK(CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0,
            nullptr, nullptr, &startup, &pi));
        for (int n = 0; n < 150; ++n) {
            main = find(cls);
            if (main && GetMenu(main) && caption(main).find(file) != wstring::npos) return;
            CHECK(WaitForSingleObject(pi.hProcess, 80) == WAIT_TIMEOUT);
        }
        throw "Window or archive title missing";
    }
    bool loadedEngine(const wstring &folder) const {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, pi.dwProcessId);
        CHECK(snap != INVALID_HANDLE_VALUE);
        MODULEENTRY32W entry{sizeof(entry)};
        bool found = false;
        for (BOOL more = Module32FirstW(snap, &entry); more; more = Module32NextW(snap, &entry))
            if (!_wcsicmp(entry.szExePath, (folder + L"\\7z.dll").c_str())) found = true;
        CloseHandle(snap);
        return found;
    }
    void about(bool chinese) {
        CHECK(PostMessageW(main, WM_COMMAND, 961, 0)); // IDM_ABOUT
        HWND dlg = nullptr;
        for (int n = 0; n < 100; ++n) {
            dlg = find(L"#32770");
            if (dlg && GetDlgItem(dlg, 101) && !caption(dlg).empty()) break;
            Sleep(40);
        }
        CHECK(dlg);
        wchar_t version[256]{}, base[256]{};
        SendDlgItemMessageW(dlg, 101, WM_GETTEXT, 256, (LPARAM)version);
        SendDlgItemMessageW(dlg, 102, WM_GETTEXT, 256, (LPARAM)base);
        const auto title = caption(dlg);
        PostMessageW(dlg, WM_COMMAND, IDOK, 0);
        CHECK(title.find(chinese ? L"\x5173\x4E8E NSFW-Zip" : L"About NSFW-Zip") != wstring::npos);
        CHECK(wcsstr(version, NSFWZIP_WIDE(NSFWZIP_NAME " " NSFWZIP_VERSION)) && wcsstr(version, L"x64"));
        CHECK(wcsstr(base, L"7-Zip 26.06"));
        printf("PASS %s About, desktop version, x64 and upstream attribution\n", chinese ? "zh-cn" : "en");
    }
    ~Window() {
        if (!pi.hProcess) return;
        if (main) PostMessageW(main, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(pi.hProcess, 4000) != WAIT_OBJECT_0) {
            // Only the process created by this test.
            TerminateProcess(pi.hProcess, 1);
            WaitForSingleObject(pi.hProcess, 2000);
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
};

int wmain(int argc, wchar_t **argv) try {
    CHECK(argc == 5);
    CHECK(IsTestCopy(argv[1], L"upstream") && IsTestCopy(argv[2], L"portable"));
    CHECK(SUCCEEDED(OleInitialize(nullptr)));
    const wstring original(argv[1]), app(argv[2]), file(argv[3]);
    const bool chinese = !wcscmp(argv[4], L"zh-cn");
    if (chinese) menus(original, app, argv[3]);
    {
        Window a,b;
        a.open(original + L"\\7zFM.exe", L"7-Zip::FM", L"");
        b.open(app + L"\\NSFW-Zip.exe", L"NSFW-Zip::FM", file);
        CHECK(IsWindow(a.main) && IsWindow(b.main));
        CHECK(b.loadedEngine(app) && !b.loadedEngine(original));
        puts("PASS file manager loaded only its own 7z.dll");
        CHECK(caption(b.main).find(L" - NSFW-Zip") != wstring::npos);
        HICON big{}, smallIcon{};
        CHECK(ExtractIconExW((app + L"\\NSFW-Zip.exe").c_str(), 0, &big, &smallIcon, 1) > 0);
        CHECK(big && smallIcon);
        DestroyIcon(big);
        DestroyIcon(smallIcon);
        b.about(chinese);
        puts("PASS simultaneous original and fork windows, archive path, large/small icons");
    }
    OleUninitialize();
    return 0;
} catch (const char *reason) {
    std::fprintf(stderr, "FAIL: %s\n", reason);
    return 1;
}
