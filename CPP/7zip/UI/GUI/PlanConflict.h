#pragma once
#include <string>
#include "Inspect.h"
#include "../FileManager/LangUtils.h"

namespace NPlan {
using std::wstring;
inline const wchar_t *Text(const wchar_t *zh, const wchar_t *en)
{
  return g_LangID.IsEqualTo_Ascii_NoCase("zh-cn") ? zh : en;
}

enum Action { Ask, Replace, Skip, Auto, Manual, Cancel };
struct Info
{
  UInt64 size = 0;
  bool known = false;
  FILETIME time = {};
};
struct Conflict
{
  wstring path, suggestion, name;
  Info existing, incoming;
  bool folder = false;
  bool mismatch = false;
  CompareSource *compare = NULL;
  Action choice = Cancel;
  int scope = 0;
  void Show(HWND owner);
};
}
