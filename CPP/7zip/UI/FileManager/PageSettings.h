#pragma once

#include "../../../../C/NsfwZip.h"
#include "../../../Windows/Registry.h"
#include "Desktop.h"
#pragma warning(push,3)
#include <vector>
#pragma warning(pop)

namespace NDesk {
// Collect one property page before touching its profile. Keep missing values
// distinct from explicit defaults, including the automatic viewer selection.
class PageSettings {
public:
  enum Section { Root, FM, Extraction, Count };
private:
  struct Value {
    bool present=false;
    DWORD type=0;
    std::vector<Byte> data;

    bool Read(HKEY key,const wchar_t *name) {
      DWORD n=0;
      const LONG err=RegQueryValueExW(key,name,NULL,&type,NULL,&n);
      if (err==ERROR_FILE_NOT_FOUND) return true;
      if (err || n>65536) return false;
      present=true;
      data.resize(n);
      return !RegQueryValueExW(key,name,NULL,&type,data.data(),&n) && n==data.size();
    }
    bool Write(HKEY key,const wchar_t *name) const {
      if (present)
        return !RegSetValueExW(key,name,0,type,data.data(),(DWORD)data.size());
      const LONG err=RegDeleteValueW(key,name);
      return !err || err==ERROR_FILE_NOT_FOUND;
    }
  };
  struct Change {
    Section section;
    const wchar_t *name;
    Value before,after;
    Change(Section s,const wchar_t *n):section(s),name(n) {}
  };
  std::vector<Change> changes;

  void Add(Section section,const wchar_t *name,DWORD type,const void *data,size_t size) {
    changes.emplace_back(section,name);
    Value &v=changes.back().after;
    v.present=true;
    v.type=type;
    v.data.assign((const Byte *)data,(const Byte *)data+size);
  }
  bool Apply(bool &restored) {
    const wchar_t *const paths[]={L"" NSFWZIP_REGISTRY,L"" NSFWZIP_REGISTRY L"\\FM",
        L"" NSFWZIP_REGISTRY L"\\Extraction"};
    NWindows::NRegistry::CKey keys[Count];
    for (auto &c:changes) {
      auto &key=keys[c.section];
      if (!key && key.Create(HKEY_CURRENT_USER,paths[c.section],NULL,0,KEY_QUERY_VALUE|KEY_SET_VALUE))
        return false;
      if (!c.before.Read(key,c.name)) return false;
    }
    // All allocation and backup reads are complete before the first write.
    for (size_t i=0;i<changes.size();++i) {
      const Change &c=changes[i];
      if (c.after.Write(keys[c.section],c.name)) continue;
      while (i) {
        const Change &prior=changes[--i];
        if (!prior.before.Write(keys[prior.section],prior.name)) restored=false;
      }
      return false;
    }
    return true;
  }
public:
  void Set(const wchar_t *name,UInt32 value,Section section=Root) {
    Add(section,name,REG_DWORD,&value,sizeof(value));
  }
  void SetString(const wchar_t *name,const UString &value) {
    Add(Root,name,REG_SZ,value.Ptr(),(value.Len()+1)*sizeof(wchar_t));
  }
  void Remove(const wchar_t *name,Section section) { changes.emplace_back(section,name); }
  bool Save(HWND owner) {
    bool restored=true;
    if (Apply(restored)) return true;
    MessageBoxW(owner,restored ?
        Tr(L"无法保存此页设置，原设置已保留。请重试。",L"Could not save this page. Previous settings were preserved. Please retry.") :
        Tr(L"保存失败，部分设置未能恢复。请重新打开选项并核对此页设置。",L"Save failed and some settings could not be restored. Reopen Options and check this page."),
        L"NSFW-Zip",MB_ICONERROR);
    return false;
  }
};
}
