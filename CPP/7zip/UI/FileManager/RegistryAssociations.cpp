// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// RegistryAssociations.cpp

#include "StdAfx.h"
#include "../../../../C/NsfwZip.h"

#include "../../../Common/IntToString.h"
#include "../../../Common/StringConvert.h"
#include "../../../Common/StringToInt.h"

#include "../../../Windows/Registry.h"

#include "RegistryAssociations.h"

using namespace NWindows;
using namespace NRegistry;

namespace NRegistryAssoc {
  
// static NSynchronization::CCriticalSection g_CriticalSection;

static const TCHAR * const kClasses = TEXT("Software\\Classes\\");
// static const TCHAR * const kShellNewKeyName = TEXT("ShellNew");
// static const TCHAR * const kShellNewDataValueName = TEXT("Data");
static const TCHAR * const kDefaultIconKeyName = TEXT("DefaultIcon");
static const char * const k7zipPrefix = NSFWZIP_HANDLER ".";

static CSysString GetExtProgramKeyName(const CSysString &ext)
{
  return CSysString(k7zipPrefix) + ext;
}

static CSysString GetFullKeyPath(HKEY hkey, const CSysString &name)
{
  CSysString s;
  if (hkey != HKEY_CLASSES_ROOT)
    s = kClasses;
  return s + name;
}

static CSysString GetExtKeyPath(HKEY hkey, const CSysString &ext)
{
  return GetFullKeyPath(hkey, (TEXT(".")) + ext);
}

bool CShellExtInfo::ReadFromRegistry(HKEY hkey, const CSysString &ext)
{
  ProgramKey.Empty();
  IconPath.Empty();
  IconIndex = -1;
  // NSynchronization::CCriticalSectionLock lock(g_CriticalSection);
  {
    CKey extKey;
    if (extKey.Open(hkey, GetExtKeyPath(hkey, ext), KEY_READ) != ERROR_SUCCESS)
      return false;
    if (extKey.QueryValue(NULL, ProgramKey) != ERROR_SUCCESS)
      return false;
  }
  {
    CKey iconKey;
 
    if (iconKey.Open(hkey, GetFullKeyPath(hkey, ProgramKey + CSysString(CHAR_PATH_SEPARATOR) + kDefaultIconKeyName), KEY_READ) == ERROR_SUCCESS)
    {
      UString value;
      if (iconKey.QueryValue(NULL, value) == ERROR_SUCCESS)
      {
        const int pos = value.ReverseFind(L',');
        IconPath = value;
        if (pos >= 0)
        {
          const wchar_t *end;
          const Int32 index = ConvertStringToInt32((const wchar_t *)value + pos + 1, &end);
          if (*end == 0)
          {
            // 9.31: if there is no icon index, we use -1. Is it OK?
            if (pos != (int)value.Len() - 1)
              IconIndex = (int)index;
            IconPath.SetFrom(value, (unsigned)pos);
          }
        }
      }
    }
  }
  return true;
}

bool CShellExtInfo::IsIt7Zip() const
{
  return ProgramKey.IsPrefixedBy_Ascii_NoCase(k7zipPrefix);
}

// The .extension key is shared with Explorer and every other archiver.
// Keep the previous default on our own per-extension ProgID. Never delete
// the shared key, its OpenWith list, or a different application's ProgID.
static LPCTSTR const kPrevious = TEXT("PreviousProgID");

LONG DeleteShellExtensionInfo(HKEY hkey, const CSysString &ext)
{
  const CSysString id = GetExtProgramKeyName(ext);
  const CSysString idPath = GetFullKeyPath(hkey, id);
  CKey extKey;
  LONG res = extKey.Open(hkey, GetExtKeyPath(hkey, ext), KEY_QUERY_VALUE | KEY_SET_VALUE);
  if (res != ERROR_SUCCESS && res != ERROR_FILE_NOT_FOUND)
    return res;
  if (res == ERROR_SUCCESS)
  {
    CSysString current;
    res = extKey.QueryValue(NULL, current);
    if (res != ERROR_SUCCESS && res != ERROR_FILE_NOT_FOUND)
      return res;
    // When both editions were enabled in sequence, removing the older
    // registration must not leave a dangling restore target in the newer one.
#ifdef NSFWZIP_PORTABLE
    const CSysString sibling = CSysString(NSFWZIP_NAME ".") + ext;
#else
    const CSysString sibling = CSysString(NSFWZIP_NAME "-Portable.") + ext;
#endif
    if (current == sibling)
    {
      CKey other, program;
      CSysString reference, previous;
      if (other.Open(hkey, GetFullKeyPath(hkey, sibling), KEY_QUERY_VALUE | KEY_SET_VALUE) == ERROR_SUCCESS &&
          other.QueryValue(kPrevious, reference) == ERROR_SUCCESS && reference == id)
      {
        res = program.Open(hkey, idPath, KEY_QUERY_VALUE);
        if (res == ERROR_SUCCESS)
          res = program.QueryValue(kPrevious, previous);
        if (res == ERROR_FILE_NOT_FOUND || (res == ERROR_SUCCESS && previous == sibling))
          res = other.DeleteValue(kPrevious);
        else if (res == ERROR_SUCCESS)
          res = other.SetValue(kPrevious, previous);
        if (res != ERROR_SUCCESS) return res;
      }
    }
    if (current == id)
    {
      CKey program;
      CSysString previous;
      res = program.Open(hkey, idPath, KEY_QUERY_VALUE);
      if (res == ERROR_SUCCESS)
        res = program.QueryValue(kPrevious, previous);
      if (res == ERROR_FILE_NOT_FOUND)
        res = extKey.DeleteValue(NULL);
      else if (res == ERROR_SUCCESS)
        res = extKey.SetValue(NULL, previous);
      if (res != ERROR_SUCCESS)
        return res;
    }
  }

  CKey root;
  root.Attach(hkey);
  res = root.RecurseDeleteKey(idPath);
  root.Detach();
  return res == ERROR_FILE_NOT_FOUND ? ERROR_SUCCESS : res;
}

LONG AddShellExtensionInfo(HKEY hkey, const CSysString &ext,
    const UString &programTitle, const UString &programOpenCommand,
    const UString &iconPath, int iconIndex)
{
  const CSysString id = GetExtProgramKeyName(ext);
  CKey extKey, program;
  LONG res = extKey.Create(hkey, GetExtKeyPath(hkey, ext));
  if (res != ERROR_SUCCESS)
    return res;
  CSysString current;
  const LONG query = extKey.QueryValue(NULL, current);
  if (query != ERROR_SUCCESS && query != ERROR_FILE_NOT_FOUND)
    return query;

  res = program.Create(hkey, GetFullKeyPath(hkey, id));
  if (res != ERROR_SUCCESS)
    return res;
  if (current != id)
  {
    if (query == ERROR_SUCCESS)
      res = program.SetValue(kPrevious, current);
    else
    {
      res = program.DeleteValue(kPrevious);
      if (res == ERROR_FILE_NOT_FOUND)
        res = ERROR_SUCCESS;
    }
  }

  // Publish the association only after all handlers have been written.
  if (res == ERROR_SUCCESS)
    res = program.SetValue(NULL, programTitle);
  UString icon = iconPath;
  icon.Add_Char(',');
  icon.Add_UInt32(iconIndex < 0 ? 0 : (UInt32)iconIndex);
  if (res == ERROR_SUCCESS)
    res = program.SetKeyValue(kDefaultIconKeyName, NULL, icon);
  if (res == ERROR_SUCCESS)
    res = program.SetKeyValue(TEXT("shell\\open\\command"), NULL, programOpenCommand);
  if (res == ERROR_SUCCESS)
    res = extKey.SetValue(NULL, id);
  return res;
}

}
