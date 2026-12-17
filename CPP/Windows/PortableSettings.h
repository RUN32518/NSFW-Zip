// Portable build only. Never replace a process-wide predefined registry key:
// the shell DLL may be hosted by Explorer alongside other applications.
#pragma once
#ifdef NSFWZIP_PORTABLE
#include "../../C/NsfwZip.h"
namespace NPortable {
inline bool ConfigFile(wchar_t (&file)[MAX_PATH],const wchar_t *leaf)
{
  HMODULE module = NULL;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
      GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)&ConfigFile, &module))
    return false;
  DWORD n = GetModuleFileNameW(module,file,MAX_PATH);
  if (!n || n >= MAX_PATH) return false;
  wchar_t *p = wcsrchr(file,L'\\');
  if (!p || (size_t)(p-file)+9+wcslen(leaf) >= MAX_PATH) return false;
  lstrcpyW(p,L"\\Config");
  if (!CreateDirectoryW(file,NULL) && GetLastError()!=ERROR_ALREADY_EXISTS) return false;
  DWORD attr=GetFileAttributesW(file);
  if (!(attr&FILE_ATTRIBUTE_DIRECTORY) || (attr&FILE_ATTRIBUTE_REPARSE_POINT)) return false;
  lstrcatW(file,L"\\");
  lstrcatW(file,leaf);
  attr=GetFileAttributesW(file);
  return attr==INVALID_FILE_ATTRIBUTES ||
      !(attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
}

struct Store {
  HKEY root;
  Store(): root(NULL) {}
  ~Store() { if (root) RegCloseKey(root); }
  LONG Load()
  {
    wchar_t file[MAX_PATH];
    if (!ConfigFile(file,L"Settings.dat")) return ERROR_ACCESS_DENIED;
    const DWORD attr=GetFileAttributesW(file);
    if (attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_READONLY)) return ERROR_ACCESS_DENIED;
    typedef LSTATUS (WINAPI *LoadFn)(LPCWSTR, PHKEY, REGSAM, DWORD, DWORD);
    const LoadFn open=Z7_GET_PROC_ADDRESS(LoadFn,GetModuleHandleW(L"advapi32.dll"),"RegLoadAppKeyW");
    return open ? open(file,&root,KEY_ALL_ACCESS,0,0) : ERROR_CALL_NOT_IMPLEMENTED;
  }
  LONG Redirect(HKEY &parent,LPCWSTR path)
  {
    const wchar_t prefix[]=L"" NSFWZIP_REGISTRY;
    const size_t n=sizeof(prefix)/sizeof(wchar_t)-1;
    if (parent!=HKEY_CURRENT_USER || !path || _wcsnicmp(path,prefix,n)!=0 ||
        (path[n]!=0 && path[n]!=L'\\')) return ERROR_SUCCESS;
    const LONG result=Load();
    if (!result) parent=root;
    return result;
  }
};

// Keep an application hive handle while a desktop process is running. Calls
// from the DLL acquire and close local handles, so Explorer cannot pin the
// profile indefinitely. Check write access before accepting UI changes.
inline bool Ready(Store &store)
{
  wchar_t tmp[MAX_PATH], leaf[56];
  wsprintfW(leaf,L"write-%lu-%lu.tmp",GetCurrentProcessId(),GetTickCount());
  if (ConfigFile(tmp,leaf)) {
    HANDLE file=CreateFileW(tmp,GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,NULL);
    if (file!=INVALID_HANDLE_VALUE) {
      CloseHandle(file);
      if (store.Load()==ERROR_SUCCESS) return true;
    }
  }
  const bool zh=PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_CHINESE;
  MessageBoxW(NULL,zh ?
      L"无法读写便携版的 Config 目录或配置文件。请检查权限和可用空间。原有设置和密码已保留。" :
      L"Cannot open the portable Config folder or settings for writing. Check permissions and free space. Existing settings and passwords have been retained.",
      L"NSFW-Zip Portable",MB_OK|MB_ICONERROR);
  return false;
}
}
#endif
