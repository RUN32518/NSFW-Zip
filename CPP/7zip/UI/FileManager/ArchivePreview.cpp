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
  const unsigned limit;
  const bool tree;
  Sample(unsigned n,bool branches=false): limit(n), tree(branches) {}
  bool more=false;
  void Add(std::wstring s)
  {
    if (s.empty()) return;
    auto it=std::lower_bound(values.begin(),values.end(),s,[this](const std::wstring &a,const std::wstring &b) {
      if (tree) {
        // Sort each segment independently so folders precede their children.
        for (size_t pos=0;;) {
          if (pos==a.size() || pos==b.size()) return a.size()<b.size();
          size_t x=a.find(L'\\',pos), y=b.find(L'\\',pos);
          if ((x==a.npos)!=(y==b.npos)) return x!=a.npos;
          const std::wstring left=a.substr(pos,x-pos), right=b.substr(pos,y-pos);
          if (left!=right) {
            int cmp=StrCmpLogicalW(left.c_str(),right.c_str());
            return cmp ? cmp<0 : left<right;
          }
          if (x==a.npos) return false;
          pos=x+1;
        }
      }
      const bool ad=a.back()==L'\\', bd=b.back()==L'\\';
      if (ad!=bd) return ad;
      const int order=StrCmpLogicalW(a.c_str(),b.c_str());
      return order ? order<0 : a<b;
    });
    if (it!=values.end() && *it==s) return;
    if (values.size()==limit) {
      more=true;
      if (it==values.end()) return;
    }
    values.insert(it,s);
    if (values.size()>limit) values.pop_back();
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
  unsigned limit=NDesk::Read(L"MenuPreviewLimit",DefaultRows);
  if (!limit || limit>MaxRows) limit=DefaultRows;
  const bool tree=NDesk::Read(L"MenuPreviewTree",1)!=0;
  Sample roots(limit,tree), inside(limit);
  r.files = r.folders = r.shown = r.directoryMask = 0;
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
    if (tree) {
      size_t start=0;
      std::wstring path;
      for (unsigned depth=0; start<s.size(); ) {
        const size_t end=s.find(L'\\',start);
        if (end!=start) {
          if (++depth>limit) { roots.more=true; break; }
          path+=s.substr(start,end-start);
          if (dir || end!=s.npos) path+=L'\\';
          roots.Add(path);
        }
        if (end==s.npos) break;
        start=end+1;
      }
      continue;
    }
    const size_t slash=s.find(L'\\');
    if (slash != std::wstring::npos || dir) {
      std::wstring root=s.substr(0,slash);
      if (root.empty()) continue;
      roots.Add(root+L"\\");
      if (!dir && roots.values.size()==1) inside.Add(s);
    } else roots.Add(s);
  }
  const bool single=!roots.more && roots.values.size()==1 && !inside.values.empty();
  const Sample &sample=single?inside:roots;
  r.more=sample.more?1:0;
  r.folders=(unsigned)std::count_if(roots.values.begin(),roots.values.end(),[](const std::wstring &s){return s.back()==L'\\';});
  for (const auto &s:sample.values) {
    const bool isDir=s.back()==L'\\';
    if (isDir) r.directoryMask|=1u<<r.shown;
    wchar_t *ext=r.extensions[r.shown];
    ext[0]=0;
    const size_t dot=s.find_last_of(L".\\");
    if (!isDir && dot!=std::wstring::npos && s[dot]==L'.' && dot+1<s.size() &&
        s.size()-dot<ARRAYSIZE(r.extensions[0]) &&
        s.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_+-",dot+1)==std::wstring::npos)
      wcscpy_s(ext,ARRAYSIZE(r.extensions[0]),s.c_str()+dot);
    // Retain internal path separators, but don't display the folder marker.
    const size_t length=s.size()-(isDir?1:0);
    std::wstring line;
    size_t first=0;
    if (tree) {
      const size_t last=s.substr(0,length).rfind(L'\\');
      if (last!=s.npos) {
        first=last+1;
        // Draw vertical guides only where there is another visible sibling.
        size_t parent=0;
        while (parent<first && line.size()<32) {
          const size_t sep=s.find(L'\\',parent);
          const bool leaf=sep==last;
          const size_t subtree=leaf?s.size():s.find(L'\\',sep+1)+1;
          size_t n=r.shown+1;
          if (!leaf || isDir)
            while (n<sample.values.size() && sample.values[n].compare(0,subtree,s,0,subtree)==0) ++n;
          const bool sibling=n<sample.values.size() && sample.values[n].compare(0,sep+1,s,0,sep+1)==0;
          line+=leaf?(sibling?L"├─ ":L"└─ "):(sibling?L"│  ":L"   ");
          parent=sep+1;
        }
      }
    }
    for (size_t i=first;i<length;i++) {
      wchar_t c=s[i];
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
  if (!mapping.IsPrefixedBy(L"Local\\NSFWZipPreview2-") || mapping.Len()>90) return 1;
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
