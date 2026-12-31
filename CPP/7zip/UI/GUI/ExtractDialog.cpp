// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// ExtractDialog.cpp

#include "StdAfx.h"

#include "../../../Common/StringConvert.h"
#include "../../../Common/Wildcard.h"

#include "../../../Windows/FileName.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/ResourceString.h"

#ifndef Z7_NO_REGISTRY
#include "../FileManager/HelpUtils.h"
#endif


#include "../FileManager/BrowseDialog.h"
#include "../FileManager/LangUtils.h"
#include "../FileManager/resourceGui.h"

#include "ExtractDialog.h"
#include "InspectRes.h"
#include "../FileManager/Desktop.h"
#include "ExtractDialogRes.h"
#include "ExtractRes.h"

using namespace NWindows;
using namespace NFile;
using namespace NName;

extern HINSTANCE g_hInstance;

#ifndef Z7_SFX

static const UInt32 kPathMode_IDs[] =
{
  IDS_EXTRACT_PATHS_FULL,
  IDS_EXTRACT_PATHS_NO,
  IDS_EXTRACT_PATHS_ABS
};

static const UInt32 kOverwriteMode_IDs[] =
{
  IDS_EXTRACT_OVERWRITE_ASK,
  IDS_EXTRACT_OVERWRITE_WITHOUT_PROMPT,
  IDS_EXTRACT_OVERWRITE_SKIP_EXISTING,
  IDS_EXTRACT_OVERWRITE_RENAME,
  IDS_EXTRACT_OVERWRITE_RENAME_EXISTING
};

static const
  // NExtract::NPathMode::EEnum
  int
  kPathModeButtonsVals[] =
{
  NExtract::NPathMode::kFullPaths,
  NExtract::NPathMode::kNoPaths,
  NExtract::NPathMode::kAbsPaths
};

static const
  int
  // NExtract::NOverwriteMode::EEnum
  kOverwriteButtonsVals[] =
{
  NExtract::NOverwriteMode::kAsk,
  NExtract::NOverwriteMode::kOverwrite,
  NExtract::NOverwriteMode::kSkip,
  NExtract::NOverwriteMode::kRename,
  NExtract::NOverwriteMode::kRenameExisting
};

#endif

#ifdef Z7_LANG

static const UInt32 kLangIDs[] =
{
  IDT_EXTRACT_EXTRACT_TO,
  IDT_EXTRACT_PATH_MODE,
  IDT_EXTRACT_OVERWRITE_MODE,
  // IDX_EXTRACT_ALT_STREAMS,
  IDX_EXTRACT_NT_SECUR,
  IDX_EXTRACT_ELIM_DUP,
  IDG_PASSWORD,
  IDX_PASSWORD_SHOW
};
#endif

// static const int kWildcardsButtonIndex = 2;

#ifndef Z7_NO_REGISTRY
static const unsigned kHistorySize = 16;
#endif

#ifndef Z7_SFX

// it's used in CompressDialog also
void AddComboItems(NControl::CComboBox &combo, const UInt32 *langIDs, unsigned numItems, const int *values, int curVal);
void AddComboItems(NControl::CComboBox &combo, const UInt32 *langIDs, unsigned numItems, const int *values, int curVal)
{
  unsigned curSel = 0;
  for (unsigned i = 0; i < numItems; i++)
  {
    UString s = LangString(langIDs[i]);
    s.RemoveChar(L'&');
    combo.AddString_SetItemData(s, (LPARAM)i);
    if (values[i] == curVal)
      curSel = i;
  }
  combo.SetCurSel(curSel);
}

// it's used in CompressDialog also
bool GetBoolsVal(const CBoolPair &b1, const CBoolPair &b2);
bool GetBoolsVal(const CBoolPair &b1, const CBoolPair &b2)
{
  if (b1.Def) return b1.Val;
  if (b2.Def) return b2.Val;
  return b1.Val;
}

void CExtractDialog::CheckButton_TwoBools(UINT id, const CBoolPair &b1, const CBoolPair &b2)
{
  CheckButton(id, GetBoolsVal(b1, b2));
}

void CExtractDialog::GetButton_Bools(UINT id, CBoolPair &b1, CBoolPair &b2)
{
  const bool val = IsButtonCheckedBool(id);
  const bool oldVal = GetBoolsVal(b1, b2);
  if (val != oldVal)
    b1.Def = b2.Def = true;
  b1.Val = b2.Val = val;
}

#endif

bool CExtractDialog::OnInit()
{
  #ifdef Z7_LANG
  {
    UString s;
    LangString_OnlyFromLangFile(IDD_EXTRACT, s);
    if (s.IsEmpty())
      GetText(s);
    if (!ArcPath.IsEmpty())
    {
      s += " : ";
      s += ArcPath;
    }
    SetText(s);
    // LangSetWindowText(*this, IDD_EXTRACT);
    LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  }
  #endif
  
  #ifndef Z7_SFX
  _passwordControl.Attach(NDesk::EditOf(GetItem(IDE_EXTRACT_PASSWORD)));
  NDesk::FillPasswords(GetItem(IDE_EXTRACT_PASSWORD),_vaultVersion);
  SetItemText(IDC_VAULT,NDesk::Tr(L"管理...",L"Manage..."));
  SetItemText(IDT_FILE_CP,NDesk::Tr(L"文件名编码：",L"Filename encoding:"));
  SetItemText(IDT_PASSWORD_CP,NDesk::Tr(L"密码编码：",L"Password encoding:"));
  NDesk::FillCP(GetItem(IDC_FILE_CP),false,NDesk::fileCP);
  NDesk::FillCP(GetItem(IDC_PASSWORD_CP),true,NDesk::passwordCP);
  ShowItem_Bool(IDC_PASSWORD_CP,ArcPath.IsEmpty() || NDesk::ZipPath(ArcPath));
  ShowItem_Bool(IDT_PASSWORD_CP,ArcPath.IsEmpty() || NDesk::ZipPath(ArcPath));
  _passwordControl.SetText(Password);
  _passwordControl.SetPasswordChar(TEXT('*'));
  _pathName.Attach(GetItem(IDE_EXTRACT_NAME));
  #endif

  #ifdef Z7_NO_REGISTRY
  
  PathMode = NExtract::NPathMode::kFullPaths;
  OverwriteMode = NExtract::NOverwriteMode::kAsk;
  
  #else
  
  _info.Load();

  if (_info.PathMode == NExtract::NPathMode::kCurPaths)
    _info.PathMode = NExtract::NPathMode::kFullPaths;

  if (!PathMode_Force && _info.PathMode_Force)
    PathMode = _info.PathMode;
  if (!OverwriteMode_Force && _info.OverwriteMode_Force)
    OverwriteMode = _info.OverwriteMode;

  // CheckButton_TwoBools(IDX_EXTRACT_ALT_STREAMS, AltStreams, _info.AltStreams);
  CheckButton_TwoBools(IDX_EXTRACT_NT_SECUR,    NtSecurity, _info.NtSecurity);
  CheckButton_TwoBools(IDX_EXTRACT_ELIM_DUP,    ElimDup,    _info.ElimDup);
  
  CheckButton(IDX_PASSWORD_SHOW, _info.ShowPassword.Val);
  UpdatePasswordControl();

  #endif

  _path.Attach(GetItem(IDC_EXTRACT_PATH));

  UString pathPrefix = DirPath;

  #ifndef Z7_SFX
  
  if (_info.SplitDest.Val)
  {
    CheckButton(IDX_EXTRACT_NAME_ENABLE, true);
    UString pathName;
    SplitPathToParts_Smart(DirPath, pathPrefix, pathName);
    if (pathPrefix.IsEmpty())
      pathPrefix = pathName;
    else
      _pathName.SetText(pathName);
  }
  else
    ShowItem_Bool(IDE_EXTRACT_NAME, false);

  #endif

  _path.SetText(pathPrefix);

  #ifndef Z7_NO_REGISTRY
  for (unsigned i = 0; i < _info.Paths.Size() && i < kHistorySize; i++)
    _path.AddString(_info.Paths[i]);
  #endif

  /*
  if (_info.Paths.Size() > 0)
    _path.SetCurSel(0);
  else
    _path.SetCurSel(-1);
  */

  #ifndef Z7_SFX

  _pathMode.Attach(GetItem(IDC_EXTRACT_PATH_MODE));
  _overwriteMode.Attach(GetItem(IDC_EXTRACT_OVERWRITE_MODE));
#ifdef NSFWZIP_PLANNER
  const bool zh = g_LangID.IsEqualTo_Ascii_NoCase("zh-cn");
  SetItemText(6366,PermanentDelete ?
      NDesk::Tr(L"解压成功后永久删除源文件",L"Permanently delete source on success") :
      NDesk::Tr(L"解压成功后将源文件移至回收站",L"Move source to Recycle Bin on success"));
  CheckButton(6366,CanDelete && DeleteSource);
  EnableItem(6366,CanDelete);
  EnableItem(IDC_PLAN_MODE,CanDelete);
  SetItemText(IDB_PLAN_PREVIEW,zh ? L"预览..." : L"Preview...");
  EnableItem(IDB_PLAN_PREVIEW,CanDelete);
  SetItemText(IDB_CLEAN_ONCE,zh ? L"本次重命名解压过滤系统元数据" : L"Filter system metadata for this rename extraction");
  CheckButton(IDB_CLEAN_ONCE,PreviewData.clean);
  EnableItem(IDB_CLEAN_ONCE,false);
  SetItemText(IDT_PLAN_MODE, zh ? L"解压方式：" : L"Extraction mode:");
  _mode.Attach(GetItem(IDC_PLAN_MODE));
  _mode.AddString(zh ? L"普通解压" : L"Normal Extract");
  _mode.AddString(zh ? L"自动解压" : L"Auto Extract");
  _mode.AddString(zh ? L"重命名解压" : L"Extract and Rename");
  _mode.AddString(zh ? L"重命名解压(消除)" : L"Extract and Rename (Collapse)");
  _mode.AddString(zh ? L"重命名解压(合并)" : L"Extract and Rename (Flatten)");
  _mode.AddString(zh ? L"重命名解压(全部)" : L"Extract and Rename (All Folders)");
  _mode.SetCurSel(0);
#endif

  AddComboItems(_pathMode, kPathMode_IDs, Z7_ARRAY_SIZE(kPathMode_IDs), kPathModeButtonsVals, PathMode);
  AddComboItems(_overwriteMode, kOverwriteMode_IDs, Z7_ARRAY_SIZE(kOverwriteMode_IDs), kOverwriteButtonsVals, OverwriteMode);

  #endif

  HICON icon = LoadIcon(g_hInstance, MAKEINTRESOURCE(IDI_ICON));
  SetIcon(ICON_BIG, icon);
 
  // CWindow filesWindow = GetItem(IDC_EXTRACT_RADIO_FILES);
  // filesWindow.Enable(_enableFilesButton);

  NormalizePosition();

  return CModalDialog::OnInit();
}

#ifndef Z7_SFX
void CExtractDialog::UpdatePasswordControl()
{
  _passwordControl.SetPasswordChar(IsShowPasswordChecked() ? 0 : TEXT('*'));
  UString password;
  _passwordControl.GetText(password);
  _passwordControl.SetText(password);
}
#endif

bool CExtractDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  switch (buttonID)
  {
#ifdef NSFWZIP_PLANNER
    case IDB_PLAN_PREVIEW:
    {
      if (!CanDelete || !NDesk::PickPassword(*this,GetItem(IDE_EXTRACT_PASSWORD),_vaultVersion)) return true;
      NPlan::PreviewOptions &p = PreviewData;
      p.mode=(NPlan::Mode)_mode.GetCurSel();
      p.clean=IsButtonCheckedBool(IDB_CLEAN_ONCE);
      p.fileCP=NDesk::SelectedCP(GetItem(IDC_FILE_CP));
      p.passwordCP=NDesk::SelectedCP(GetItem(IDC_PASSWORD_CP));
      p.noPaths=_pathMode.GetCurSel()==1;
      p.eliminate=_pathMode.GetCurSel()!=2 && IsButtonCheckedBool(IDX_EXTRACT_ELIM_DUP);
      _path.GetText(p.base);
      p.suffix.Empty();
      p.originalBase.Empty();
      p.suggestedBase.Empty();
      if (!_info.SplitDest.Val) {
        p.originalBase=DirPath;
        UString leaf;
        SplitPathToParts_Smart(DirPath,p.suggestedBase,leaf);
      }
      if (IsButtonCheckedBool(IDX_EXTRACT_NAME_ENABLE)) _pathName.GetText(p.suffix);
      p.suffix.Trim();
      _passwordControl.GetText(p.password);
      const bool apply=NPlan::Preview(*this,p);
      p.password.Wipe_and_Empty();
      if (apply) {
        _mode.SetCurSel((int)p.mode);
        OnCommand(CBN_SELCHANGE,IDC_PLAN_MODE,0);
        _path.SetCurSel(-1);
        _path.SetText(p.base);
        CheckButton(IDB_CLEAN_ONCE,p.clean);
      }
      return true;
    }
#endif
    case IDB_EXTRACT_SET_PATH:
      OnButtonSetPath();
      return true;
    case IDC_VAULT:
      NDesk::Manager(*this);
      NDesk::FillPasswords(GetItem(IDE_EXTRACT_PASSWORD),_vaultVersion);
      return true;
    #ifndef Z7_SFX
    case IDX_EXTRACT_NAME_ENABLE:
      ShowItem_Bool(IDE_EXTRACT_NAME, IsButtonCheckedBool(IDX_EXTRACT_NAME_ENABLE));
      return true;
    case IDX_PASSWORD_SHOW:
    {
      UpdatePasswordControl();
      return true;
    }
    #endif
  }
  return CModalDialog::OnButtonClicked(buttonID, buttonHWND);
}

#ifdef NSFWZIP_PLANNER
bool CExtractDialog::OnMessage(UINT msg, WPARAM wp, LPARAM lp)
{
  if (msg == WM_DRAWITEM && wp == IDE_EXTRACT_PASSWORD)
    return NDesk::DrawPassword(*(const DRAWITEMSTRUCT *)lp);
  return CModalDialog::OnMessage(msg, wp, lp);
}

bool CExtractDialog::OnCommand(unsigned code, unsigned id, LPARAM param)
{
  if (id==IDE_EXTRACT_PASSWORD && code==CBN_SELCHANGE)
    ::PostMessageW(*this,WM_COMMAND,IDC_PICK_PASSWORD,0);
  if (id==IDC_PICK_PASSWORD) { NDesk::PickPassword(*this,GetItem(IDE_EXTRACT_PASSWORD),_vaultVersion); return true; }
  if (id == IDC_PLAN_MODE && code == CBN_SELCHANGE)
  {
    EnableItem(IDB_CLEAN_ONCE,_mode.GetCurSel()>=NPlan::Rename);
    const bool ordinary = _mode.GetCurSel() == 0;
    if (_ordinary == ordinary)
      return true;
    if (_ordinary)
      _normalOverwrite = _overwriteMode.GetCurSel();
    _ordinary = ordinary;
    EnableItem(IDE_EXTRACT_NAME, ordinary);
    EnableItem(IDX_EXTRACT_NAME_ENABLE, ordinary);
    EnableItem(IDC_EXTRACT_PATH_MODE, ordinary);
    EnableItem(IDX_EXTRACT_ELIM_DUP, ordinary);
    EnableItem(IDX_EXTRACT_NT_SECUR, ordinary);
    EnableItem(IDC_EXTRACT_OVERWRITE_MODE, ordinary);
    _overwriteMode.SetCurSel(ordinary ? _normalOverwrite : 0);
    if (!_info.SplitDest.Val)
    {
      UString current, prefix, name;
      _path.GetText(current);
      if (!ordinary && current == DirPath)
      {
        SplitPathToParts_Smart(current, prefix, name);
        if (!prefix.IsEmpty())
        {
          _suggestedBase = prefix;
          _path.SetText(prefix);
        }
      }
      else if (ordinary && !_suggestedBase.IsEmpty() && current == _suggestedBase)
        _path.SetText(DirPath);
    }
    return true;
  }
  return CModalDialog::OnCommand(code, id, param);
}
#endif

void CExtractDialog::OnButtonSetPath()
{
  UString currentPath;
  _path.GetText(currentPath);
  UString title = LangString(IDS_EXTRACT_SET_FOLDER);
  UString resultPath;
  if (!MyBrowseForFolder(*this, title, currentPath, resultPath))
    return;
  #ifndef Z7_NO_REGISTRY
  _path.SetCurSel(-1);
  #endif
  _path.SetText(resultPath);
}

void AddUniqueString(UStringVector &list, const UString &s);
void AddUniqueString(UStringVector &list, const UString &s)
{
  FOR_VECTOR (i, list)
    if (s.IsEqualTo_NoCase(list[i]))
      return;
  list.Add(s);
}

void CExtractDialog::OnOK()
{
#ifdef NSFWZIP_PLANNER
  if (!NDesk::PickPassword(*this,GetItem(IDE_EXTRACT_PASSWORD),_vaultVersion)) return;
  PreviewData.clean=IsButtonCheckedBool(IDB_CLEAN_ONCE);
  DeleteSource=CanDelete && IsButtonCheckedBool(6366);
  PlanMode = CanDelete ? (NPlan::Mode)_mode.GetCurSel() : NPlan::Ordinary;
  NDesk::fileCP=NDesk::SelectedCP(GetItem(IDC_FILE_CP));
  NDesk::passwordCP=NDesk::SelectedCP(GetItem(IDC_PASSWORD_CP));
#endif
  #ifndef Z7_SFX
  int pathMode2 = kPathModeButtonsVals[_pathMode.GetCurSel()];
  if (PathMode != NExtract::NPathMode::kCurPaths ||
      pathMode2 != NExtract::NPathMode::kFullPaths)
    PathMode = (NExtract::NPathMode::EEnum)pathMode2;

  OverwriteMode = (NExtract::NOverwriteMode::EEnum)kOverwriteButtonsVals[_overwriteMode.GetCurSel()];

  // _filesMode = (NExtractionDialog::NFilesMode::EEnum)GetFilesMode();

  _passwordControl.GetText(Password);

  #endif

  #ifndef Z7_NO_REGISTRY

  // GetButton_Bools(IDX_EXTRACT_ALT_STREAMS, AltStreams, _info.AltStreams);
  GetButton_Bools(IDX_EXTRACT_NT_SECUR,    NtSecurity, _info.NtSecurity);
  GetButton_Bools(IDX_EXTRACT_ELIM_DUP,    ElimDup,    _info.ElimDup);

  bool showPassword = IsShowPasswordChecked();
  if (showPassword != _info.ShowPassword.Val)
  {
    _info.ShowPassword.Def = true;
    _info.ShowPassword.Val = showPassword;
  }

  if (_info.PathMode != pathMode2)
  {
    _info.PathMode_Force = true;
    _info.PathMode = (NExtract::NPathMode::EEnum)pathMode2;
    /*
    // we allow kAbsPaths in registry.
    if (_info.PathMode == NExtract::NPathMode::kAbsPaths)
      _info.PathMode = NExtract::NPathMode::kFullPaths;
    */
  }

#ifdef NSFWZIP_PLANNER
  if (PlanMode == NPlan::Ordinary)
#endif
  {
    if (!OverwriteMode_Force && _info.OverwriteMode != OverwriteMode)
      _info.OverwriteMode_Force = true;
    _info.OverwriteMode = OverwriteMode;
  }


  #else
  
  ElimDup.Val = IsButtonCheckedBool(IDX_EXTRACT_ELIM_DUP);

  #endif
  
  UString s;
  
  #ifdef Z7_NO_REGISTRY
  
  _path.GetText(s);
  
  #else

  int currentItem = _path.GetCurSel();
  if (currentItem == CB_ERR)
  {
    _path.GetText(s);
    if (_path.GetCount() >= (int)kHistorySize)
      currentItem = _path.GetCount() - 1;
  }
  else
    _path.GetLBText(currentItem, s);
  
  #endif

  s.Trim();
  NName::NormalizeDirPathPrefix(s);
  
  #ifndef Z7_SFX
  
  const bool splitDest = IsButtonCheckedBool(IDX_EXTRACT_NAME_ENABLE);
  if (splitDest
#ifdef NSFWZIP_PLANNER
      && PlanMode == NPlan::Ordinary
#endif
      )
  {
    UString pathName;
    _pathName.GetText(pathName);
    pathName.Trim();
    s += pathName;
    NName::NormalizeDirPathPrefix(s);
  }
  if (splitDest != _info.SplitDest.Val)
  {
    _info.SplitDest.Def = true;
    _info.SplitDest.Val = splitDest;
  }

  #endif

  DirPath = s;
  
  #ifndef Z7_NO_REGISTRY
  _info.Paths.Clear();
  #ifndef Z7_SFX
  AddUniqueString(_info.Paths, s);
  #endif
  for (int i = 0; i < _path.GetCount(); i++)
    if (i != currentItem)
    {
      UString sTemp;
      _path.GetLBText(i, sTemp);
      sTemp.Trim();
      AddUniqueString(_info.Paths, sTemp);
    }
  _info.Save();
  #endif
  
  CModalDialog::OnOK();
}

#ifndef Z7_NO_REGISTRY
#define kHelpTopic "fm/plugins/7-zip/extract.htm"
void CExtractDialog::OnHelp()
{
  ShowHelpWindow(kHelpTopic);
  CModalDialog::OnHelp();
}
#endif
