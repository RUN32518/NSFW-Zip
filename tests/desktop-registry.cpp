// Exercise the actual File Manager objects and DLL without touching live associations.
#include "CPP/7zip/UI/FileManager/StdAfx.h"
#include "CPP/7zip/UI/FileManager/RegistryAssociations.h"
#include "CPP/7zip/UI/FileManager/RegistryUtils.h"
#include "CPP/7zip/UI/Explorer/RegistryContextMenu.h"
#include "C/NsfwZip.h"
#include <cstdio>
#include <string>
#define CHECK(condition) do { if (!(condition)) throw #condition; } while (0)

struct PrivateRegistry {
    HKEY roots[3] = {HKEY_CLASSES_ROOT, HKEY_LOCAL_MACHINE, HKEY_CURRENT_USER};
    HKEY keys[3]{};
    std::wstring location;
    unsigned mapped = 0;
    bool created = false;
    void start() {
        location = L"Software\\NSFWZip-Test-" + std::to_wstring(GetCurrentProcessId())
            + L"-" + std::to_wstring(GetTickCount());
        DWORD disposition = 0;
        HKEY parent{};
        CHECK(!RegCreateKeyExW(HKEY_CURRENT_USER, location.c_str(), 0, nullptr, 0,
            KEY_ALL_ACCESS, nullptr, &parent, &disposition));
        RegCloseKey(parent);
        CHECK(disposition == REG_CREATED_NEW_KEY);
        created = true;
        for (unsigned i = 0; i < 3; ++i) {
            const auto path = location + L"\\" + std::to_wstring(i);
            CHECK(!RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0,
                KEY_ALL_ACCESS, nullptr, &keys[i], nullptr));
            CHECK(!RegOverridePredefKey(roots[i], keys[i]));
            ++mapped;
        }
    }
    ~PrivateRegistry() {
        while (mapped) RegOverridePredefKey(roots[--mapped], nullptr);
        for (auto key : keys) if (key) RegCloseKey(key);
        if (created && RegDeleteTreeW(HKEY_CURRENT_USER, location.c_str()))
            std::fprintf(stderr, "Test registry cleanup failed\n");
    }
};

static std::wstring read(HKEY key, const wchar_t *path, const wchar_t *name = nullptr) {
    wchar_t buf[1024]{};
    DWORD size = sizeof(buf);
    const auto rc = RegGetValueW(key, path, name, RRF_RT_REG_SZ, nullptr, buf, &size);
    if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) return L"";
    CHECK(!rc);
    return buf;
}
static void put(HKEY key, const wchar_t *path, const wchar_t *value) {
    CHECK(!RegSetKeyValueW(key, path, nullptr, REG_SZ, value,
        DWORD((wcslen(value) + 1) * sizeof(wchar_t))));
}

static void associations(HKEY root) {
    using namespace NRegistryAssoc;
    const auto ext = L"Software\\Classes\\.zip";
    const auto other = L"Software\\Classes\\.zip\\OpenWithProgids";
    const auto command = L"Software\\Classes\\" NSFWZIP_WIDE(NSFWZIP_HANDLER) L".zip\\shell\\open\\command";
    put(root, ext, L"7-Zip.zip");
    put(root, other, L"keep");
    auto enable = [root]() {
        CHECK(!AddShellExtensionInfo(root, L"zip", L"zip Archive", L"NSFW-Zip.exe", L"7z.dll", 1));
    };
    enable();
    enable();
    CHECK(read(root, ext) == L"" NSFWZIP_WIDE(NSFWZIP_HANDLER) L".zip");
    CHECK(read(root, command) == L"NSFW-Zip.exe");
    CHECK(!DeleteShellExtensionInfo(root, L"zip"));
    CHECK(read(root, ext) == L"7-Zip.zip");
    CHECK(read(root, command).empty());
    enable();
    put(root, ext, L"Other.zip");
    CHECK(!DeleteShellExtensionInfo(root, L"zip"));
    CHECK(read(root, ext) == L"Other.zip");
    CHECK(read(root, other) == L"keep");
}

int wmain(int argc, wchar_t **argv) try {
    CHECK(argc == 2);
    const HMODULE dll = LoadLibraryW(argv[1]);
    CHECK(dll);
    using Register = HRESULT (WINAPI *)();
    auto add = reinterpret_cast<Register>(GetProcAddress(dll, "DllRegisterServer"));
    auto remove = reinterpret_cast<Register>(GetProcAddress(dll, "DllUnregisterServer"));
    CHECK(add && remove);
    PrivateRegistry isolated;
    isolated.start();
    put(HKEY_CURRENT_USER, L"Software\\7-Zip", L"keep");
    SaveRegLang(L"zh-cn");
    UString lang;
    ReadRegLang(lang);
    CHECK(lang == L"zh-cn");
#ifdef NSFWZIP_PORTABLE
    CHECK(read(HKEY_CURRENT_USER, L"Software\\NSFW-Zip", L"Lang").empty());
#else
    CHECK(read(HKEY_CURRENT_USER, L"Software\\NSFW-Zip", L"Lang") == L"zh-cn");
#endif
    CHECK(read(HKEY_CURRENT_USER, L"Software\\7-Zip", L"Lang").empty());
    associations(HKEY_CURRENT_USER);
    associations(HKEY_LOCAL_MACHINE);
    puts("PASS user preferences, user/machine ProgIDs, previous default and OpenWith");
    const auto original = L"*\\shellex\\ContextMenuHandlers\\7-Zip";
    const auto current = L"Software\\Classes\\*\\shellex\\ContextMenuHandlers\\" NSFWZIP_WIDE(NSFWZIP_HANDLER);
    const auto approved = L"Software\\Microsoft\\Windows\\CurrentVersion\\Shell Extensions\\Approved";
    const auto id = NSFWZIP_WIDE(NSFWZIP_CLSID);
    put(HKEY_CURRENT_USER,L"Software\\Classes\\*\\shellex\\ContextMenuHandlers\\7-Zip",L"7-Zip");
    put(HKEY_CLASSES_ROOT, original, L"original");
    CHECK(add() == S_OK);
    CHECK(CheckContextMenuHandler(argv[1]));
    CHECK(read(HKEY_CURRENT_USER, current) == id);
    CHECK(!read(HKEY_CURRENT_USER, approved, id).empty());
    CHECK(SetContextMenuHandler(false, L"wrong.dll") == ERROR_NOT_OWNER);
    CHECK(CheckContextMenuHandler(argv[1]));
    CHECK(remove() == S_OK);
    CHECK(!CheckContextMenuHandler(argv[1]));
    CHECK(read(HKEY_CURRENT_USER, current).empty());
    CHECK(read(HKEY_CURRENT_USER, approved, id).empty());
    CHECK(read(HKEY_CLASSES_ROOT, original) == L"original");
    CHECK(read(HKEY_CURRENT_USER,L"Software\\Classes\\*\\shellex\\ContextMenuHandlers\\7-Zip")==L"7-Zip");
    puts("PASS isolated COM registration, ownership check, removal and original handler");
    return 0;
} catch (const char *reason) {
    std::fprintf(stderr, "FAIL: %s\n", reason);
    return 1;
}
