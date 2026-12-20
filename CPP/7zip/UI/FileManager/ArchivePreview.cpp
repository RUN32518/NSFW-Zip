// Read directory metadata in a separate process. Never extract data or ask for a password.
#include "StdAfx.h"
#pragma warning(push,3)
#include <string>
#include <Shlwapi.h>
#include <algorithm>
#include <vector>
#pragma warning(pop)
#include "../Agent/Agent.h"
#include "../Common/ArchivePreview.h"
#include "Desktop.h"

namespace NPreview {
// Retain only the first few names in natural order, even for a large archive.
class Sample
{
public:
  std::vector<std::wstring> values;
  bool more=false;
  void Add(std::wstring s)
  {
    if (s.empty()) return;
    auto it=std::lower_bound(values.begin(),values.end(),s,[](const std::wstring &a,const std::wstring &b) {
      const bool ad=a.back()==L'\\', bd=b.back()==L'\\';
      if (ad!=bd) return ad;
      const int order=StrCmpLogicalW(a.c_str(),b.c_str());
      return order ? order<0 : a<b;
    });
    if (it!=values.end() && *it==s) return;
    if (values.size()==MaxRows) {
      more=true;
      if (it==values.end()) return;
    }
    values.insert(it,s);
    if (values.size()>MaxRows) values.pop_back();
  }
};

static bool List(Request &r)
{
  if (!r.path[0] || r.path[4095] || r.path[1] != L':' || r.path[2] != L'\\') return false;
  NDesk::menuPreview = true;
  NDesk::archive = r.path;
  NDesk::zip = NDesk::ZipPath(r.path);
  NDesk::fileCP = NDesk::Read(L"FileCP");
  CAgent *agent = new CAgent;
  CMyComPtr<IInFolderArchive> owner = agent;
  if (owner->Open(NULL, r.path, L"", NULL, NULL) != S_OK) return false;
  IInArchive *arc = agent->GetArchive();
  UInt32 count = 0;
  if (!arc || arc->GetNumberOfItems(&count) != S_OK || count > 1000000) return false;
  Sample roots, inside;
  r.files = r.folders = r.shown = 0;
  r.bytes = 0;
  for (UInt32 i=0; i<count; ++i) {
    bool dir = false;
    if (Archive_GetItemBoolProp(arc,i,kpidIsDir,dir) != S_OK) return false;
    if (!dir) {
      ++r.files;
      UInt64 size = 0;
      bool defined = false;
      if (agent->GetArc().GetItem_Size(i,size,defined) == S_OK && defined && size <= ~(UInt64)0 - r.bytes)
        r.bytes += size;
    }
    UString raw;
    if (agent->GetArc().GetItem_Path(i,raw) != S_OK || raw.IsEmpty()) continue;
    std::wstring s(raw.Ptr());
    std::replace(s.begin(),s.end(),L'/',L'\\');
    const size_t slash=s.find(L'\\');
    if (slash != std::wstring::npos || dir) {
      std::wstring root=s.substr(0,slash);
      if (root.empty()) continue;
      roots.Add(root+L"\\");
      if (!dir && roots.values.size()==1) inside.Add(s);
    } else roots.Add(s);
  }
  const bool single=roots.values.size()==1 && !inside.values.empty();
  const Sample &sample=single?inside:roots;
  r.more=sample.more?1:0;
  r.folders=(unsigned)std::count_if(roots.values.begin(),roots.values.end(),[](const std::wstring &s){return s.back()==L'\\';});
  for (const auto &s:sample.values) {
    // Escape menu mnemonics and prevent text from injecting shortcuts or line breaks.
    std::wstring line;
    for (wchar_t c : s) {
      if (line.size() >= 52) {
        if (line.back()>=0xd800 && line.back()<=0xdbff) line.pop_back();
        line += L"…";break;
      }
      if (c < 32 || (c >= 0x202a && c <= 0x202e) || (c >= 0x2066 && c <= 0x2069)) c = L' ';
      if (c == L'&') line += L'&';
      line += c;
    }
    wcscpy_s(r.lines[r.shown++],line.c_str());
  }
  return true;
}

int ReadMenu(const UString &mapping)
{
  if (!mapping.IsPrefixedBy(L"Local\\NSFWZipPreview-") || mapping.Len()>90) return 1;
  HANDLE h=OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,FALSE,mapping);
  if (!h) return 1;
  Request *r=(Request *)MapViewOfFile(h,FILE_MAP_READ|FILE_MAP_WRITE,0,0,sizeof(Request));
  CloseHandle(h);
  if (!r) return 1;
  bool ok=false;
  try { ok=List(*r); } catch (...) {}
  UnmapViewOfFile(r);
  return ok ? 0 : 1;
}
}
