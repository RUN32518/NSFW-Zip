#include "StdAfx.h"
#pragma warning(push,3)
#include <commdlg.h>
#include <shlwapi.h>
#include <string>
#include <vector>
#include "../../../Common/MyTypes.h"
#include "../Explorer/MenuLayout.h"
#include "../Common/ArchivePreview.h"
#include "../Common/ExtractMode.h"
#include "Desktop.h"
#include "ArchiveKeys.h"

namespace {
using namespace NDesk;
using NWindows::NRegistry::CKey;
using Bytes=std::vector<Byte>;
using std::wstring;
enum Key { Root, Options, Extraction, NumKeys };
const wchar_t *const paths[]={
  L"" NSFWZIP_REGISTRY,L"" NSFWZIP_REGISTRY L"\\Options",L"" NSFWZIP_REGISTRY L"\\Extraction"
};
enum Kind { Toggle, Encoding, Limit, Zoom, Zone, Paths, Overwrite, Layout, Viewer, Flags, Shortcuts };
struct Field {
  Key key;
  const wchar_t *name;
  Kind kind;
  DWORD Type() const { return kind==Layout?REG_BINARY:kind==Viewer?REG_SZ:REG_DWORD; }
};
// v2 appends ArchiveKeys to the fixed 24-field v1 layout. Registry keys, names and types are never supplied by the file.
// A zero length restores the built-in default (including installation detection).
const Field fields[]={
  {Root,L"MenuLayout1",Layout},{Root,L"MenuPreview",Toggle},
  {Options,L"CascadedMenu",Toggle},{Options,L"ContextMenu",Flags},
  {Options,L"MenuIcons",Toggle},{Options,L"ElimDupExtract",Toggle},
  {Options,L"WriteZoneIdExtract",Zone},
  {Root,L"CleanMetadata",Toggle},{Root,L"OpenOutput",Toggle},
  {Root,L"PermanentDelete",Toggle},{Root,L"BatchSound",Toggle},
  {Extraction,L"ExtractMode",Paths},{Extraction,L"OverwriteMode",Overwrite},
  {Extraction,L"SplitDest",Toggle},{Extraction,L"ElimDup",Toggle},{Extraction,L"Security",Toggle},
  {Root,L"FileCP",Encoding},{Root,L"PasswordCP",Encoding},{Root,L"PreviewUncertain",Toggle},
  {Root,L"MenuPreviewLimit",Limit},{Root,L"MenuPreviewTree",Toggle},
  {Root,L"ThumbnailSize",Zoom},{Root,L"UseHoneyview",Toggle},{Root,L"ImageViewerPath",Viewer},
  {Root,L"ArchiveKeys",Shortcuts}
};
const unsigned count=Z7_ARRAY_SIZE(fields);
struct Profile { Bytes values[count]; };
const DWORD maxSize=16384;
DWORD Number(const Byte *data) {
  DWORD n;
  memcpy(&n,data,sizeof(n));
  return n;
}
bool ReadProfile(Profile &p) {
  CKey keys[NumKeys];
  for (unsigned k=0;k<NumKeys;++k) {
    LONG err=keys[k].Open(HKEY_CURRENT_USER,paths[k],KEY_QUERY_VALUE);
    if (err && err!=ERROR_FILE_NOT_FOUND && err!=ERROR_PATH_NOT_FOUND) return false;
  }
  for (unsigned i=0;i<count;++i) {
    const Field &f=fields[i];
    HKEY key=keys[f.key];
    if (!key) continue;
    DWORD type=0,n=0;
    LONG err=RegQueryValueExW(key,f.name,NULL,&type,NULL,&n);
    if (err==ERROR_FILE_NOT_FOUND) continue;
    if (err || type!=f.Type() || !n || n>maxSize) return false;
    Bytes &v=p.values[i];
    v.resize(n);
    if (RegQueryValueExW(key,f.name,NULL,&type,v.data(),&n) || n!=v.size() || type!=f.Type()) return false;
  }
  return true;
}
bool ValidNumber(Kind kind,DWORD n) {
  switch (kind) {
    case Toggle: return n<=1;
    case Encoding: return ValidCP(n);
    case Limit: return n && n<=NPreview::MaxRows;
    case Zoom: return n==16 || n==32 || n==64 || n==128 || n==256;
    case Zone: return n<=NExtract::NZoneIdMode::kOffice;
    case Paths: return n<=NExtract::NPathMode::kAbsPaths;
    case Overwrite: return n<=NExtract::NOverwriteMode::kRenameExisting;
    case Shortcuts: return ArchiveKeys().Decode(n);
    case Flags: return true; // old 32-bit menu mask
    default: return false;
  }
}
bool Valid(const Profile &p,wstring &viewer) {
  for (unsigned i=0;i<count;++i) {
    const Bytes &v=p.values[i];
    if (v.empty()) continue;
    const Kind kind=fields[i].kind;
    if (kind==Layout) {
      NLayout::Layout layout;
      if (v.size()!=sizeof(layout)) return false;
      memcpy(&layout,v.data(),sizeof(layout));
      const auto &l=layout.levels;
      if (!(l[0].Valid(0) && l[1].Valid(1)) &&
          !(l[0].Valid(0,true) && l[1].Valid(1,true))) return false;
    } else if (kind==Viewer) {
      if (v.size()%2 || v.size()>MAX_PATH*2) return false;
      viewer.resize(v.size()/2);
      memcpy(&viewer[0],v.data(),v.size());
      if (viewer.find(L'\0')!=viewer.size()-1) return false;
      viewer.pop_back();
    } else if (v.size()!=4 || !ValidNumber(kind,Number(v.data()))) return false;
  }
  return true;
}
bool ViewerAvailable(const Profile &p,const wstring &path) {
  if (path.empty()) {
    for (unsigned i=0;i<count;i++)
      if (!wcscmp(fields[i].name,L"UseHoneyview") && !p.values[i].empty() && Number(p.values[i].data()))
        return !FindHoneyview().IsEmpty();
    return true;
  }
  if (path.size()<4 || path[1]!=L':' || path[2]!=L'\\' ||
      path.find_first_of(L":/\"<>|?*",2)!=wstring::npos ||
      path.find_first_of(L"\r\n\t")!=wstring::npos) return false;
  wchar_t full[MAX_PATH];
  const DWORD n=GetFullPathNameW(path.c_str(),MAX_PATH,full,NULL);
  return n && n<MAX_PATH && !_wcsicmp(path.c_str(),full) && IsHoneyview(full);
}

void Append(Bytes &out,DWORD n) {
  const Byte *b=(const Byte *)&n;
  out.insert(out.end(),b,b+4);
}
const Byte magic[]={'N','S','F','W','-','Z','i','p'};
const DWORD version=2;
bool Encode(const Profile &p,Bytes &out) {
  out.assign(magic,magic+sizeof(magic));
  Append(out,version);
  Append(out,count);
  for (const auto &v:p.values) {
    Append(out,(DWORD)v.size());
    out.insert(out.end(),v.begin(),v.end());
  }
  Byte check[8];
  if (FAILED(HashData(out.data(),(DWORD)out.size(),check,sizeof(check)))) return false;
  out.insert(out.end(),check,check+sizeof(check));
  return true;
}
bool Decode(Bytes &file,Profile &p) {
  Byte check[8];
  if (file.size()<16+sizeof(check) || file.size()>maxSize || memcmp(file.data(),magic,8)) return false;
  const DWORD format=Number(file.data()+8), entries=Number(file.data()+12);
  if (!((format==1 && entries==24) || (format==version && entries==count))) return false;
  const size_t end=file.size()-sizeof(check);
  if (FAILED(HashData(file.data(),(DWORD)end,check,sizeof(check))) ||
      memcmp(file.data()+end,check,sizeof(check))) return false;
  size_t pos=16;
  for (DWORD i=0;i<entries;++i) {
    auto &v=p.values[i];
    if (end-pos<4) return false;
    DWORD n=Number(file.data()+pos);
    pos+=4;
    if (end-pos<n) return false;
    v.assign(file.data()+pos,file.data()+pos+n);
    pos+=n;
  }
  return pos==end;
}
bool Load(const wchar_t *path,Profile &p) {
  Bytes data(maxSize+1);
  HANDLE file=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
  if (file==INVALID_HANDLE_VALUE) return false;
  DWORD n=0;
  BOOL ok=ReadFile(file,data.data(),(DWORD)data.size(),&n,NULL);
  CloseHandle(file);
  data.resize(n);
  return ok && Decode(data,p);
}
bool Export(const wchar_t *path,const Profile &p) {
  Bytes data;
  if (!Encode(p,data)) return false;
  wstring temp=wstring(path)+L"."+std::to_wstring(GetCurrentProcessId())+L".tmp";
  HANDLE file=CreateFileW(temp.c_str(),GENERIC_WRITE,0,NULL,CREATE_NEW,0,NULL);
  if (file==INVALID_HANDLE_VALUE) return false;
  DWORD n=0;
  bool ok=WriteFile(file,data.data(),(DWORD)data.size(),&n,NULL) && n==data.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (ok && MoveFileExW(temp.c_str(),path,MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
  DeleteFileW(temp.c_str());
  return false;
}
bool Set(HKEY key,const Field &f,const Bytes &v) {
  if (v.empty()) {
    LONG r=RegDeleteValueW(key,f.name);
    return !r || r==ERROR_FILE_NOT_FOUND;
  }
  return !RegSetValueExW(key,f.name,0,f.Type(),v.data(),(DWORD)v.size());
}
bool Apply(const Profile &p,bool &restored) {
  Profile before;
  if (!ReadProfile(before)) return false;
  CKey keys[NumKeys];
  for (unsigned i=0;i<count;++i) {
    const Key k=fields[i].key;
    if (before.values[i]!=p.values[i] && !keys[k] &&
        keys[k].Create(HKEY_CURRENT_USER,paths[k],NULL,0,KEY_QUERY_VALUE|KEY_SET_VALUE)) return false;
  }
  for (unsigned i=0;i<count;++i) {
    const Field &f=fields[i];
    if (before.values[i]==p.values[i] || Set(keys[f.key],f,p.values[i])) continue;
    while (i) {
      --i;
      if (before.values[i]!=p.values[i] && !Set(keys[fields[i].key],fields[i],before.values[i])) restored=false;
    }
    return false;
  }
  return true;
}
}

bool NDesk::TransferSettings(HWND owner,unsigned command) {
  const bool save=command==IDB_EXPORT_SETTINGS,reset=command==IDB_RESET_SETTINGS;
  auto warn=[owner](const wchar_t *text) {
    MessageBoxW(owner,text,L"NSFW-Zip",MB_OK|MB_ICONWARNING);
    return false;
  };
  Profile profile;
  wstring path;
  if (!reset) {
    wchar_t file[MAX_PATH]=L"NSFW-Zip.nszcfg";
    OPENFILENAMEW of={};
    of.lStructSize=sizeof(of); of.hwndOwner=owner;
    of.lpstrFilter=L"NSFW-Zip (*.nszcfg)\0*.nszcfg\0";
    of.lpstrDefExt=L"nszcfg"; of.lpstrFile=file; of.nMaxFile=MAX_PATH;
    of.Flags=OFN_NOCHANGEDIR|OFN_DONTADDTORECENT|OFN_PATHMUSTEXIST|OFN_EXPLORER|
        (save?OFN_OVERWRITEPROMPT:OFN_FILEMUSTEXIST);
    if (!(save?GetSaveFileNameW(&of):GetOpenFileNameW(&of))) return false;
    if (save) {
      if (_wcsicmp(PathFindExtensionW(file),L".nszcfg") || !ReadProfile(profile) || !Valid(profile,path))
        return warn(Tr(L"请检查配置和文件扩展名。",L"Check settings and the file extension."));
      // An old disabled viewer path must not make a system-viewer profile unusable.
      if (!ViewerAvailable(profile,path)) {
        for (unsigned i=0;i<count;i++) {
          if (!wcscmp(fields[i].name,L"UseHoneyview") && !profile.values[i].empty() && Number(profile.values[i].data()))
            return warn(Tr(L"Honeyview 路径不可用，请先在预览选项中更换查看器或路径。",
                L"Honeyview is unavailable. Select another viewer or path in Preview first."));
          if (fields[i].kind==Viewer) profile.values[i].clear();
        }
      }
      if (!Export(file,profile))
        return warn(Tr(L"无法导出设置。请检查配置、文件扩展名和保存位置。",L"Cannot export. Check settings, file extension and destination."));
      MessageBoxW(owner,Tr(L"已导出设置。",L"Settings exported."),L"NSFW-Zip",MB_OK|MB_ICONINFORMATION);
      return false;
    }
    if (!Load(file,profile) || !Valid(profile,path))
      return warn(Tr(L"设置文件损坏、版本不受支持或包含无效值。",L"Damaged settings, unsupported version or invalid values."));
    if (!ViewerAvailable(profile,path))
      return warn(Tr(L"Honeyview 路径不可用，未导入。请检查安装路径或在源端重新选择查看器。",
          L"Honeyview is unavailable. Check its path or reselect the viewer before exporting."));
  }
  wstring message=reset?Tr(L"恢复所列设置的默认值并关闭选项？",L"Restore the listed defaults and close Options?"):
      Tr(L"覆盖所列设置并关闭选项？请只导入可信来源的设置文件。",L"Replace the listed settings and close Options? Import only trusted files.");
  if (!reset)
    for (unsigned i=0;i<count;++i)
      if (!wcscmp(fields[i].name,L"PermanentDelete") && !profile.values[i].empty() && Number(profile.values[i].data()))
        message+=Tr(L"\n\n注意：“并删除”将永久删除源包。",L"\n\nWarning: Delete after extraction will permanently delete source archives.");
  if (!path.empty()) message+=L"\n\nHoneyview\n"+path;
  if (MessageBoxW(owner,message.c_str(),L"NSFW-Zip",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)!=IDYES) return false;
  bool restored=true;
  if (!Apply(profile,restored))
    return warn(restored?Tr(L"无法保存，原设置已保留。",L"Cannot save. Previous settings retained."):
        Tr(L"写入失败，部分设置无法还原，请检查存储权限。",L"Write failed. Some values could not be restored. Check permissions."));
  return true;
}
#pragma warning(pop)
