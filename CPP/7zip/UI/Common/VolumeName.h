#pragma once
#include <string>

// Filename hints only. Actual opened volumes determine deletion eligibility.
namespace NVolume {
using std::wstring;
inline wstring Lower(wstring s) {
  if (!s.empty()) CharLowerBuffW(&s[0],(DWORD)s.size());
  return s;
}
inline bool Digits(const wstring &s) {
  return !s.empty() && s.size()<=8 && s.find_first_not_of(L"0123456789")==wstring::npos;
}
// Identify likely continuations only for scheduling and diagnostics.
// The deletion list comes exclusively from handles used by the archive engine.
inline wstring First(const wstring &name) {
  wstring s=Lower(name);
  size_t pos=s.rfind(L'.');
  if (pos==wstring::npos || pos<s.rfind(L'\\')) return {};
  wstring ext=s.substr(pos+1), base=s.substr(0,pos);
  if (ext==L"rar") {
    size_t p=base.rfind(L".part");
    if (p!=wstring::npos && p>base.rfind(L'\\')) {
      wstring n=base.substr(p+5);
      if (Digits(n) && _wtoi(n.c_str())>1)
        return name.substr(0,p+5)+wstring(n.size()-1,L'0')+L"1.rar";
    }
  }
  if (ext.size()>=3 && Digits(ext) && _wtoi(ext.c_str())>1)
    return name.substr(0,pos+1)+wstring(ext.size()-1,L'0')+L"1";
  if (ext.size()>=3 && Digits(ext.substr(1))) {
    if (ext[0]==L'z') return name.substr(0,pos)+L".zip";
    if (ext[0]==L'r') return name.substr(0,pos)+L".rar";
  }
  return {};
}
}
