// Probe only a supplied DLL and the caller's synthetic sample, without registration.
#include <windows.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <string>
#include <vector>
#pragma comment(lib, "gdi32.lib")
#include <cstdio>
#include <fcntl.h>
#include <io.h>
#include "../C/NsfwZip.h"
using Microsoft::WRL::ComPtr;
#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
// Compare the actual menu pixels with the file manager's small application icon.
static std::vector<DWORD> Pixels(HBITMAP bmp) {
  BITMAP bm={};
  if (!bmp || !GetObjectW(bmp, sizeof(bm), &bm) ||
      bm.bmWidth!=GetSystemMetrics(SM_CXSMICON) ||
      bm.bmHeight!=GetSystemMetrics(SM_CYSMICON)) return {};
  BITMAPINFO bi={};
  bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth=bm.bmWidth;
  bi.bmiHeader.biHeight=-bm.bmHeight;
  bi.bmiHeader.biPlanes=1;
  bi.bmiHeader.biBitCount=32;
  std::vector<DWORD> pixels(bm.bmWidth*bm.bmHeight);
  HDC dc=CreateCompatibleDC(nullptr);
  if (GetDIBits(dc,bmp,0,bm.bmHeight,pixels.data(),&bi,DIB_RGB_COLORS)!=bm.bmHeight)
    pixels.clear();
  DeleteDC(dc);
  return pixels;
}

int wmain(int argc,wchar_t **argv) {
  CHECK(argc>=3);
  _setmode(_fileno(stdout),_O_U8TEXT);
  CHECK(SUCCEEDED(CoInitialize(nullptr)));
  HMODULE lib=LoadLibraryW(argv[1]);
  CHECK(lib);
  const bool logo=argc==4 && !wcscmp(argv[3],L"--check-logo");
  std::vector<DWORD> expected;
  if (logo) {
    std::wstring path=argv[1];
    path.resize(path.find_last_of(L"\\/")+1);
    path+=L"NSFW-Zip.exe";
    HMODULE app=LoadLibraryExW(path.c_str(),nullptr,LOAD_LIBRARY_AS_DATAFILE);
    CHECK(app);
    HICON icon=(HICON)LoadImageW(app,MAKEINTRESOURCEW(1),IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),GetSystemMetrics(SM_CYSMICON),0);
    ICONINFO info={};
    CHECK(icon && GetIconInfo(icon,&info));
    expected=Pixels(info.hbmColor);
    DeleteObject(info.hbmColor);
    DeleteObject(info.hbmMask);
    DestroyIcon(icon);
    FreeLibrary(app);
    CHECK(!expected.empty());
  }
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
  // Explorer puts "Open with" directly after the extension on Windows 10.
  CHECK(AppendMenuW(menu,MF_STRING,1000,L"Open with"));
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
      mi.fMask=MIIM_ID|MIIM_SUBMENU|MIIM_FTYPE|MIIM_STRING|MIIM_CHECKMARKS;
      mi.dwTypeData=name;
      mi.cch=512;
      CHECK(GetMenuItemInfoW(m,i,TRUE,&mi));
      if (mi.fType&MFT_SEPARATOR) {
        CHECK(!lastSeparator && i+1<GetMenuItemCount(m));
        lastSeparator=true;
        wprintf(L"%d|--|\n",level);
        continue;
      }
      if (mi.wID==1000) {
        CHECK(level==0 && i==GetMenuItemCount(m)-1);
        continue;
      }
      lastSeparator=false;
      CHECK(mi.wID>0 && mi.wID<=HRESULT_CODE(hr));
      context->GetCommandString(mi.wID-1,GCS_VERBW,nullptr,(LPSTR)verb,512);
      if (logo) {
        const wchar_t *row=wcsstr(verb,L"Preview.");
        const auto actual=Pixels(mi.hbmpUnchecked);
        if (!row || !wcscmp(row,L"Preview.0")) CHECK(actual==expected);
        else {
          CHECK(!actual.empty() && actual!=expected);
          const bool dir=!wcscmp(name,L"nested") || !wcscmp(name,L"新建文件夹");
          const wchar_t *suffix=wcsrchr(name,L'.');
          // This fixture's long image name is truncated before the extension.
          if (!wcsncmp(name,L"LongPhoto",9)) suffix=L".jpg";
          if (dir || suffix) {
            std::wstring sample=L"probe";
            if (!dir) sample+=suffix;
            SHFILEINFOW icon={};
            CHECK(SHGetFileInfoW(sample.c_str(),dir?FILE_ATTRIBUTE_DIRECTORY:FILE_ATTRIBUTE_NORMAL,
                &icon,sizeof(icon),SHGFI_USEFILEATTRIBUTES|SHGFI_ICON|SHGFI_SMALLICON));
            ICONINFO ii={};
            CHECK(GetIconInfo(icon.hIcon,&ii));
            CHECK(actual==Pixels(ii.hbmColor));
            DeleteObject(ii.hbmColor);
            DeleteObject(ii.hbmMask);
            DestroyIcon(icon.hIcon);
          }
        }
      }
      wprintf(L"%d|%s|%s\n",level,name,verb);
      if (wcscmp(name,L"NSFW-Zip")==0 || wcscmp(name,L"NSFW-Zip Portable")==0) child=mi.hSubMenu;
      if (argc==4 && *verb && wcscmp(verb,argv[3])==0 && !mi.hSubMenu) action=(int)mi.wID-1;
    }
  }
  if (logo) CHECK(child && GetMenuItemCount(child)>0);
  else if (argc==4) {
    CHECK(action>=0);
    CMINVOKECOMMANDINFO cmd={sizeof(cmd)};
    cmd.lpVerb=MAKEINTRESOURCEA(action);
    cmd.nShow=SW_SHOWNORMAL;
    CHECK(SUCCEEDED(context->InvokeCommand(&cmd)));
  }
  DestroyMenu(menu);
  return 0;
}
