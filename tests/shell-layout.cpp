// Probe only a supplied DLL and the caller's synthetic sample, without registration.
#include <windows.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <string>
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include "../C/NsfwZip.h"
using Microsoft::WRL::ComPtr;
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int wmain(int argc,wchar_t **argv) {
  CHECK(argc>=3);
  _setmode(_fileno(stdout),_O_U8TEXT);
  CHECK(SUCCEEDED(CoInitialize(nullptr)));
  HMODULE lib=LoadLibraryW(argv[1]);
  CHECK(lib);
  auto get=reinterpret_cast<decltype(&DllGetClassObject)>(GetProcAddress(lib,"DllGetClassObject"));
  CLSID id;
  CHECK(SUCCEEDED(CLSIDFromString(NSFWZIP_WIDE(NSFWZIP_CLSID),&id)));
  ComPtr<IClassFactory> factory;
  CHECK(get && SUCCEEDED(get(id,IID_PPV_ARGS(&factory))));
  ComPtr<IShellItem> item;
  ComPtr<IDataObject> data;
  CHECK(SUCCEEDED(SHCreateItemFromParsingName(argv[2],nullptr,IID_PPV_ARGS(&item))));
  CHECK(SUCCEEDED(item->BindToHandler(nullptr,BHID_DataObject,IID_PPV_ARGS(&data))));
  ComPtr<IShellExtInit> init;
  ComPtr<IContextMenu> context;
  CHECK(SUCCEEDED(factory->CreateInstance(nullptr,IID_PPV_ARGS(&init))));
  CHECK(SUCCEEDED(init->Initialize(nullptr,data.Get(),nullptr)));
  CHECK(SUCCEEDED(init.As(&context)));
  HMENU menu=CreatePopupMenu(), child=NULL;
  HRESULT hr=context->QueryContextMenu(menu,0,1,999,CMF_NORMAL);
  CHECK(SUCCEEDED(hr));
  int action=-1;
  for (int level=0;level<2;level++) {
    HMENU m=level?child:menu;
    if (!m) continue;
    bool lastSeparator=true;
    for (int i=0;i<GetMenuItemCount(m);i++) {
      wchar_t name[512]={},verb[512]={};
      MENUITEMINFOW mi={sizeof(mi)};
      mi.fMask=MIIM_ID|MIIM_SUBMENU|MIIM_FTYPE|MIIM_STRING;
      mi.dwTypeData=name;
      mi.cch=512;
      CHECK(GetMenuItemInfoW(m,i,TRUE,&mi));
      if (mi.fType&MFT_SEPARATOR) {
        CHECK(!lastSeparator && i+1<GetMenuItemCount(m));
        lastSeparator=true;
        wprintf(L"%d|--|\n",level);
        continue;
      }
      lastSeparator=false;
      CHECK(mi.wID>0 && mi.wID<=HRESULT_CODE(hr));
      context->GetCommandString(mi.wID-1,GCS_VERBW,nullptr,(LPSTR)verb,512);
      wprintf(L"%d|%s|%s\n",level,name,verb);
      if (wcscmp(name,L"NSFW-Zip")==0 || wcscmp(name,L"NSFW-Zip Portable")==0) child=mi.hSubMenu;
      if (argc==4 && *verb && wcscmp(verb,argv[3])==0 && !mi.hSubMenu) action=(int)mi.wID-1;
    }
  }
  if (argc==4) {
    CHECK(action>=0);
    CMINVOKECOMMANDINFO cmd={sizeof(cmd)};
    cmd.lpVerb=MAKEINTRESOURCEA(action);
    cmd.nShow=SW_SHOWNORMAL;
    CHECK(SUCCEEDED(context->InvokeCommand(&cmd)));
  }
  DestroyMenu(menu);
  return 0;
}
