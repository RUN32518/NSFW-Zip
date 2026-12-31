// Probe only a supplied DLL and the caller's synthetic sample, without registration.
#include <windows.h>
#include "fixture-path.h"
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

// Render exactly the messages delivered by the Windows context menu host.
static int CheckPreview(IContextMenu *context, HMENU menu, const MENUITEMINFOW &mi, const wchar_t *name, bool icons) {
  CHECK((mi.fType&MFT_OWNERDRAW) && mi.dwItemData && !mi.hbmpUnchecked);
  ComPtr<IContextMenu2> cm2;
  ComPtr<IContextMenu3> cm3;
  CHECK(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&cm2))));
  CHECK(SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&cm3))));
  MEASUREITEMSTRUCT m={ODT_MENU,0,mi.wID,0,0,mi.dwItemData};
  CHECK(cm2->HandleMenuMsg(WM_MEASUREITEM,0,(LPARAM)&m)==S_OK);
  MEASUREITEMSTRUCT foreign={ODT_MENU,0,mi.wID,0,0,1};
  CHECK(cm2->HandleMenuMsg(WM_MEASUREITEM,0,(LPARAM)&foreign)!=S_OK);
  std::vector<std::wstring> lines(1);
  for (const wchar_t *p=name;*p;++p) {
    if (*p==L'\n') lines.emplace_back();
    else lines.back()+=*p;
  }
  const int w=m.itemWidth,h=m.itemHeight,cy=GetSystemMetrics(SM_CYSMICON),cx=GetSystemMetrics(SM_CXSMICON);
  const int row=h/(int)lines.size();
  CHECK(w>cx && w<=4096 && row>=cy && row<=cy*3 && h==row*(int)lines.size());
  BITMAPINFO bi={};
  bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
  bi.bmiHeader.biWidth=w;
  bi.bmiHeader.biHeight=-h;
  bi.bmiHeader.biPlanes=1;
  bi.bmiHeader.biBitCount=32;
  HDC dc=CreateCompatibleDC(NULL);
  void *bits=NULL;
  HBITMAP buffer=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&bits,NULL,0);
  HGDIOBJ prev=SelectObject(dc,buffer);
  CHECK(dc && bits && prev);
  for (int hot=0;hot<2;hot++) {
    DRAWITEMSTRUCT d={ODT_MENU,0,mi.wID,ODA_DRAWENTIRE,hot?(UINT)ODS_SELECTED:0u,(HWND)menu,
        dc,{0,0,w,h},mi.dwItemData};
    LRESULT result=0;
    CHECK(cm3->HandleMenuMsg2(WM_DRAWITEM,0,(LPARAM)&d,&result)==S_OK && result);
    const int color=hot?COLOR_HIGHLIGHT:COLOR_MENU;
    for(int y=0;y<h;++y) CHECK(GetPixel(dc,0,y)==GetSysColor(color));
    // The preview caption and the first entry must respect the same switch.
    for(int i=0;i<2 && i<(int)lines.size();++i) {
      const int left=cx/5+1+(i?cx/2:0), top=i*row+(row-cy)/2;
      bool painted=false;
      for(int y=0;y<cy;++y) for(int x=0;x<cx;++x)
        if(GetPixel(dc,left+x,top+y)!=GetSysColor(color)) painted=true;
      CHECK(painted==icons);
    }
    if (!icons) continue;
    // Compare each visible type icon to Windows' transparent rendering on
    // both backgrounds, including the mask and indentation of child rows.
    for(int i=1;i<(int)lines.size();++i) {
      const auto &line=lines[i];
      size_t spaces=line.find_first_not_of(L' ');
      if (spaces==line.npos) continue;
      const wchar_t *suffix=wcsrchr(line.c_str(),L'.');
      if (line.find(L"LongPhoto")!=line.npos) suffix=L".jpg";
      else if (line.back()==L'…') continue;
      const std::wstring sample=std::wstring(L"item")+(suffix?suffix:L"");
      SHFILEINFOW icon={};
      CHECK(SHGetFileInfoW(sample.c_str(),suffix?FILE_ATTRIBUTE_NORMAL:FILE_ATTRIBUTE_DIRECTORY,
          &icon,sizeof(icon),SHGFI_USEFILEATTRIBUTES|SHGFI_ICON|SHGFI_SMALLICON));
      const int left=cx/5+1+cx/2+int(spaces/2)*cx;
      const int top=i*row+(row-cy)/2;
      if (left+cx<w) {
        RECT r={0,0,cx,cy};
        FillRect(dc,&r,GetSysColorBrush(color));
        CHECK(DrawIconEx(dc,0,0,icon.hIcon,cx,cy,0,NULL,DI_NORMAL));
        for(int y=0;y<cy;++y) for(int x=0;x<cx;++x)
          CHECK(GetPixel(dc,x,y)==GetPixel(dc,left+x,top+y));
      }
      DestroyIcon(icon.hIcon);
    }
  }
  SelectObject(dc,prev);
  DeleteObject(buffer);
  DeleteDC(dc);
  return 0;
}

int wmain(int argc,wchar_t **argv) {
  CHECK(argc>=3);
  const bool pause=argc==5 && !wcscmp(argv[4],L"--wait-before-invoke");
  if (pause) --argc;
  const std::wstring module(argv[1]);
  const auto slash = module.rfind(L'\\');
  CHECK(slash != std::wstring::npos && module.substr(slash+1) == L"NSFW-ZipShell.dll");
  CHECK(IsTestCopy(module.substr(0,slash), L"portable"));
  _setmode(_fileno(stdout),_O_U8TEXT);
  CHECK(SUCCEEDED(CoInitialize(nullptr)));
  HMODULE lib=LoadLibraryW(argv[1]);
  CHECK(lib);
  const bool noIcons=argc==4 && !wcscmp(argv[3],L"--check-no-icons");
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
  const bool separated=argc==4 && !wcscmp(argv[3],L"--existing-separator");
  const bool cache=argc==4 && !wcscmp(argv[3],L"--cache-test");
  for (int round=0;round<(cache?3:1);++round) {
  if (round) CHECK(getchar()!=EOF);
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
  if (separated) {
    CHECK(AppendMenuW(menu,MF_STRING,1001,L"Open"));
    CHECK(AppendMenuW(menu,MF_SEPARATOR,0,NULL));
  }
  CHECK(AppendMenuW(menu,MF_STRING,1000,L"Open with"));
  HRESULT hr=context->QueryContextMenu(menu,separated?1:0,1,999,CMF_NORMAL);
  CHECK(SUCCEEDED(hr));
  int action=-1;
  for (int level=0;level<2;level++) {
    HMENU m=level?child:menu;
    if (!m) continue;
    bool lastSeparator=true;
    for (int i=0;i<GetMenuItemCount(m);i++) {
      wchar_t name[8192]={},verb[512]={};
      MENUITEMINFOW mi={sizeof(mi)};
      mi.fMask=MIIM_ID|MIIM_SUBMENU|MIIM_FTYPE|MIIM_STRING|MIIM_CHECKMARKS|MIIM_DATA;
      mi.dwTypeData=name;
      mi.cch=ARRAYSIZE(name);
      CHECK(GetMenuItemInfoW(m,i,TRUE,&mi));
      if (mi.fType&MFT_SEPARATOR) {
        CHECK(!lastSeparator && i+1<GetMenuItemCount(m));
        lastSeparator=true;
        wprintf(L"%d|--|\n",level);
        continue;
      }
      if (mi.wID==1001) {
        CHECK(separated && level==0 && i==0);
        lastSeparator=false;
        continue;
      }
      if (mi.wID==1000) {
        CHECK(level==0 && i==GetMenuItemCount(m)-1 && lastSeparator);
        continue;
      }
      lastSeparator=false;
      CHECK(mi.wID>0 && mi.wID<=HRESULT_CODE(hr));
      context->GetCommandString(mi.wID-1,GCS_VERBW,nullptr,(LPSTR)verb,512);
      if (logo || noIcons) {
        if (wcsstr(verb,L"Preview.")) {
          int code=CheckPreview(context.Get(),m,mi,name,logo);
          if (code) return code;
        }
        else if (logo) CHECK(Pixels(mi.hbmpUnchecked)==expected);
        else CHECK(!mi.hbmpUnchecked);
      }
      for(wchar_t *p=name;*p;++p) if (*p==L'\n') *p=L'\t';
      wprintf(L"%d|%s|%s\n",level,name,verb);
      if (wcscmp(name,L"NSFW-Zip")==0 || wcscmp(name,L"NSFW-Zip Portable")==0) child=mi.hSubMenu;
      if (argc==4 && *verb && wcscmp(verb,argv[3])==0 && !mi.hSubMenu) action=(int)mi.wID-1;
    }
  }
  if (logo || noIcons) CHECK(child && GetMenuItemCount(child)>0);
  else if (!cache && !separated && argc==4) {
    CHECK(action>=0);
    CMINVOKECOMMANDINFO cmd={sizeof(cmd)};
    cmd.lpVerb=MAKEINTRESOURCEA(action);
    cmd.nShow=SW_SHOWNORMAL;
    if (pause) { wprintf(L"READY\n"); fflush(stdout); CHECK(getchar()=='1'); }
    CHECK(SUCCEEDED(context->InvokeCommand(&cmd)));
  }
  DestroyMenu(menu);
  if (cache) { wprintf(L"READY\n"); fflush(stdout); }
  }
  return 0;
}
