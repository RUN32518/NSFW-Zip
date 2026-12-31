// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// ExtractDialog.h

#ifndef ZIP7_INC_EXTRACT_DIALOG_H
#define ZIP7_INC_EXTRACT_DIALOG_H

#include "ExtractDialogRes.h"

#include "../../../Windows/Control/ComboBox.h"
#include "../../../Windows/Control/Edit.h"
#include "../../../Common/MyBuffer.h"

#include "../Common/ExtractMode.h"
#ifdef NSFWZIP_PLANNER
#include "Inspect.h"
#endif

#include "../FileManager/DialogSize.h"

#ifndef Z7_NO_REGISTRY
#include "../Common/ZipRegistry.h"
#endif

namespace NExtractionDialog
{
  /*
  namespace NFilesMode
  {
    enum EEnum
    {
      kSelected,
      kAll,
      kSpecified
    };
  }
  */
}

class CExtractDialog: public NWindows::NControl::CModalDialog
{
  #ifdef Z7_NO_REGISTRY
  NWindows::NControl::CDialogChildControl _path;
  #else
  NWindows::NControl::CComboBox _path;
  #endif

  #ifndef Z7_SFX
  NWindows::NControl::CEdit _pathName;
  NWindows::NControl::CEdit _passwordControl;
  NWindows::NControl::CComboBox _pathMode;
  NWindows::NControl::CComboBox _overwriteMode;
#ifdef NSFWZIP_PLANNER
  NWindows::NControl::CComboBox _mode;
  CByteBuffer _vaultVersion;
  UString _suggestedBase;
  int _normalOverwrite = 0;
  bool _ordinary = true;
  bool OnMessage(UINT msg, WPARAM wp, LPARAM lp) Z7_override;
  bool OnCommand(unsigned code, unsigned id, LPARAM param) Z7_override;
#endif
  #endif

  #ifndef Z7_SFX
  // int GetFilesMode() const;
  void UpdatePasswordControl();
  #endif
  
  void OnButtonSetPath();

  void CheckButton_TwoBools(UINT id, const CBoolPair &b1, const CBoolPair &b2);
  void GetButton_Bools(UINT id, CBoolPair &b1, CBoolPair &b2);
  virtual bool OnInit() Z7_override;
  virtual bool OnButtonClicked(unsigned buttonID, HWND buttonHWND) Z7_override;
  virtual void OnOK() Z7_override;
  
  #ifndef Z7_NO_REGISTRY

  virtual void OnHelp() Z7_override;

  NExtract::CInfo _info;
  
  #endif
  
  bool IsShowPasswordChecked() const { return IsButtonCheckedBool(IDX_PASSWORD_SHOW); }
public:
  // bool _enableSelectedFilesButton;
  // bool _enableFilesButton;
  // NExtractionDialog::NFilesMode::EEnum FilesMode;

  UString DirPath;
  UString ArcPath;
#ifdef NSFWZIP_PLANNER
  NPlan::PreviewOptions PreviewData;
  bool DeleteSource=false;
  bool PermanentDelete=false;
  bool CanDelete=false;
  NPlan::Mode PlanMode = NPlan::Ordinary;
#endif

  #ifndef Z7_SFX
  UString Password;
  #endif
  bool PathMode_Force;
  bool OverwriteMode_Force;
  NExtract::NPathMode::EEnum PathMode;
  NExtract::NOverwriteMode::EEnum OverwriteMode;

  #ifndef Z7_SFX
  // CBoolPair AltStreams;
  CBoolPair NtSecurity;
  #endif

  CBoolPair ElimDup;

  INT_PTR Create(HWND aWndParent = NULL)
  {
    #ifdef Z7_SFX
    BIG_DIALOG_SIZE(240, 64);
    #else
    BIG_DIALOG_SIZE(300, 160);
    #endif
    return CModalDialog::Create(SIZED_DIALOG(IDD_EXTRACT), aWndParent);
  }

  CExtractDialog():
    PathMode_Force(false),
    OverwriteMode_Force(false)
  {
    ElimDup.Val = true;
  }

};

#endif
