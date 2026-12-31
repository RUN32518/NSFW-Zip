#include "StdAfx.h"
#include "Panel.h"
#include "Desktop.h"
#include "ArchiveKeys.h"
#pragma warning(push,3)
#include <shlwapi.h>
#include "../Common/VolumeName.h"

namespace NDesk {
ArchiveKeys archiveKeys;
static const wchar_t keySetting[]=L"ArchiveKeys";

bool ArchiveKeys::Allowed(WORD key) {
  if (!key) return true; // unassigned
  const BYTE vk=LOBYTE(key), flags=HIBYTE(key);
  if (flags & ~(HOTKEYF_CONTROL|HOTKEYF_SHIFT|HOTKEYF_ALT)) return false;
  const bool ctrl=(flags & HOTKEYF_CONTROL)!=0;
  const bool alt=(flags & HOTKEYF_ALT)!=0;
  // Leave typing, selection, editing, standard commands and bookmarks alone.
  if (vk>=VK_F1 && vk<=VK_F24) {
    if (!flags) return vk>=VK_F10;
    if (alt && (vk==VK_F1 || vk==VK_F2 || vk==VK_F4 || vk==VK_F12)) return false;
    return !ctrl || vk<VK_F3 || vk>VK_F12;
  }
  if (!ctrl && !alt) return false;
  if (vk>='A' && vk<='Z') {
    if (ctrl && wcschr(L"AXCVNRWZ",vk)) return false;
    return flags!=HOTKEYF_ALT || !wcschr(L"FEVBTH",vk);
  }
  if (vk>='0' && vk<='9') return false;
  if (vk==VK_PRIOR || vk==VK_NEXT) return flags!=HOTKEYF_CONTROL;
  if (vk==VK_LEFT || vk==VK_RIGHT) return !alt;
  return vk==VK_UP || vk==VK_DOWN || vk==VK_HOME || vk==VK_END ||
      (vk>=VK_NUMPAD0 && vk<=VK_NUMPAD9) || (vk>=VK_OEM_1 && vk<=VK_OEM_3) ||
      (vk>=VK_OEM_4 && vk<=VK_OEM_7);
}

bool ArchiveKeys::Decode(DWORD value) {
  const WORD prev=LOWORD(value)&0x7fff, following=HIWORD(value)&0x7fff;
  if (!Allowed(prev) || !Allowed(following) || (prev && prev==following)) return false;
  enabled=(value&0x8000)!=0;
  dual=(value&0x80000000u)!=0;
  previous=prev;
  next=following;
  return true;
}

void ArchiveKeys::Load() {
  const ArchiveKeys defaults;
  if (!Decode(Read(keySetting,defaults.Pack()))) *this=defaults;
}

bool ArchiveKeys::Save() const { return NDesk::Save(keySetting,Pack()); }

UString ArchiveKeys::Label(WORD key) {
  UString s;
  if (!key) return s;
  s+=L'\t';
  if (HIBYTE(key)&HOTKEYF_CONTROL) s+=L"Ctrl+";
  if (HIBYTE(key)&HOTKEYF_ALT) s+=L"Alt+";
  if (HIBYTE(key)&HOTKEYF_SHIFT) s+=L"Shift+";
  const BYTE vk=LOBYTE(key);
  switch (vk) {
    case VK_UP: s+=L"\x2191"; break;
    case VK_DOWN: s+=L"\x2193"; break;
    case VK_LEFT: s+=L"\x2190"; break;
    case VK_RIGHT: s+=L"\x2192"; break;
    case VK_PRIOR: s+=L"PgUp"; break;
    case VK_NEXT: s+=L"PgDn"; break;
    case VK_HOME: s+=L"Home"; break;
    case VK_END: s+=L"End"; break;
    default: {
      wchar_t name[64]={};
      if (GetKeyNameTextW((LONG)(MapVirtualKeyW(vk,MAPVK_VK_TO_VSC)<<16),name,64)>0)
        s+=name;
      else if (vk>=VK_F1 && vk<=VK_F24) {
        s+=L'F';
        s.Add_UInt32((UInt32)vk-VK_F1+1);
      } else s+=(wchar_t)vk;
    }
  }
  return s;
}
}

namespace {
using std::wstring;
bool Candidate(const wstring &name) {
  const size_t dot=name.rfind(L'.');
  if (dot==wstring::npos) return false;
  const wstring ext=NVolume::Lower(name.substr(dot+1));
  // Restrict navigation to archive extensions. Never launch an associated app.
  for (auto e:{L"zip",L"zipx",L"7z",L"rar",L"001",L"tar",L"tgz",L"gz",L"gzip",
      L"bz2",L"bzip2",L"tbz",L"tbz2",L"xz",L"txz",L"zst",L"tzst",L"lzma",L"lzma2",
      L"lz",L"lz4",L"lzh",L"lha",L"z",L"arj",L"cab",L"wim",L"swm",L"esd",L"iso",
      L"udf",L"dmg",L"xar",L"cpio",L"deb",L"rpm",L"jar",L"apk",L"epub",L"cbz",
      L"cbr",L"cb7",L"cbt",L"chm",L"xpi",L"war",L"msix",L"appx"})
    if (ext==e) return true;
  return false;
}
int Compare(const wstring &a,const wstring &b) {
  const int cmp=StrCmpLogicalW(a.c_str(),b.c_str());
  return cmp?cmp:_wcsicmp(a.c_str(),b.c_str());
}
}

bool CPanel::CanSwitchArchive() const {
  return _parentFolders.Size()==1 && !_parentFolders.Front().IsVirtual &&
      !_parentFolders.Front().FilePath.IsEmpty();
}

void CPanel::SwitchArchive(int direction) {
  if (!CanSwitchArchive()) return;
  CDisableTimerProcessing timer(*this);
  CDisableNotify notify(*this);
  const wstring path=_parentFolders.Front().FilePath.Ptr();
  const size_t split=path.rfind(L'\\')+1;
  const wstring prefix=path.substr(0,split);
  wstring target=path.substr(split);
  if (direction) {
    const wstring first=NVolume::UniqueFirst(NVolume::FirstNames(path));
    const wstring current=first.empty()?target:first.substr(split);
    target.clear();
    NWindows::NFile::NFind::CEnumerator files;
    files.SetDirPrefix(prefix.c_str());
    NWindows::NFile::NFind::CFileInfo info;
    bool hasOther=false;
    bool complete;
    // Find the nearest neighbour in one pass without retaining a directory listing.
    for (;;) {
      bool found;
      complete=files.Next(info,found);
      if (!complete || !found) break;
      if (info.IsDir()) continue;
      const wstring name=info.Name.Ptr();
      if (!Candidate(name) || !NVolume::FirstNames(name).empty()) continue;
      const int order=Compare(name,current);
      if (!order) continue;
      hasOther=true;
      if (order*direction>0 &&
          (target.empty() || Compare(name,target)*direction<0)) target=name;
    }
    if (target.empty()) {
      if (complete) {
        if (!hasOther)
          ShowArchiveNotice(NDesk::Tr(L"当前目录没有其他压缩包",L"No other archives in this folder"));
        else if (direction<0)
          ShowArchiveNotice(NDesk::Tr(L"已是第一个压缩包",L"Already at the first archive"));
        else
          ShowArchiveNotice(NDesk::Tr(L"已是最后一个压缩包",L"Already at the last archive"));
      }
      return;
    }
  }
  ClearArchiveNotice();
  CTempFileInfo next;
  next.RelPath=target.c_str();
  next.FolderPath=prefix.c_str();
  next.FilePath=(prefix+target).c_str();
  COpenResult result;
  const UString prior=NDesk::archive;
  const bool zip=NDesk::zip;
  const UInt32 file=NDesk::fileCP,pw=NDesk::passwordCP,detected=NDesk::detected;
  HRESULT hr=OpenAsArc(NULL,next,fs2us(next.FilePath),UString(),result,true);
  NextEncoding=(UInt32)-1;
  if (hr==S_OK) {
    RefreshListCtrl(CSelectedState(), true);
    RefreshTitleAlways();
    return;
  }
  // The temporary opening progress window can replace the cached main title.
  RefreshTitleAlways();
  NDesk::archive=prior;
  NDesk::zip=zip;
  NDesk::fileCP=file;
  NDesk::passwordCP=pw;
  NDesk::detected=detected;
  NDesk::ClearSamples();
  if (hr!=E_ABORT) {
    UString text=NDesk::Tr(L"无法打开压缩包：",L"Cannot open archive: ");
    text+=next.RelPath;
    if (!result.ErrorMessage.IsEmpty()) { text+=L"\n"; text+=result.ErrorMessage; }
    MessageBox_Error(text);
  }
}
#pragma warning(pop)
