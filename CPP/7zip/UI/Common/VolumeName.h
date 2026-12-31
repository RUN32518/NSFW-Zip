#pragma once
#include <string>
#include <vector>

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
using Candidates=std::vector<wstring>;
// Padding is a minimum width. part010 can only follow part001, but
// part100 can follow part001, part01 or part1. Never enumerate a directory.
inline Candidates Numbered(const wstring &prefix,const wstring &digits,
    const wchar_t *suffix,size_t minimum) {
  Candidates names;
  if (!minimum || !Digits(digits) || _wtoi(digits.c_str())<=1) return names;
  if (digits[0]==L'0') minimum=digits.size();
  for (size_t width=digits.size();width>=minimum;--width)
    names.push_back(prefix+wstring(width-1,L'0')+L"1"+suffix);
  return names;
}
inline Candidates FirstNames(const wstring &name) {
  wstring s=Lower(name);
  size_t pos=s.rfind(L'.');
  const size_t leaf=s.find_last_of(L"\\/")+1;
  if (pos==wstring::npos || pos<leaf) return {};
  wstring ext=s.substr(pos+1), base=s.substr(0,pos);
  if (ext==L"rar") {
    size_t p=base.rfind(L".part");
    if (p!=wstring::npos && p>=leaf)
      return Numbered(name.substr(0,p+5),base.substr(p+5),name.c_str()+pos,1);
  }
  if (ext.size()>=3 && ext[0]>=L'0' && ext[0]<=L'9')
    return Numbered(name.substr(0,pos+1),ext,L"",3);
  if (ext.size()>=3 && Digits(ext.substr(1))) {
    if (ext[0]==L'z') return {name.substr(0,pos)+L".zip"};
    if (ext[0]==L'r') return {name.substr(0,pos)+L".rar"};
  }
  return {};
}
// Only for a diagnostic or the current navigation anchor. Never use
// filesystem guesses to add volumes to a job or its deletion list.
inline wstring UniqueFirst(const Candidates &names) {
  if (names.size()==1) return names.front();
  wstring found;
  for (const auto &path:names) {
    const DWORD attr=GetFileAttributesW(path.c_str());
    if (attr==INVALID_FILE_ATTRIBUTES || (attr&FILE_ATTRIBUTE_DIRECTORY)) continue;
    if (!found.empty()) return {};
    found=path;
  }
  return found;
}
}
