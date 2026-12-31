// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// PasswordDialog.h

#ifndef ZIP7_INC_PASSWORD_DIALOG_H
#define ZIP7_INC_PASSWORD_DIALOG_H

#include "../../../Windows/Control/Dialog.h"
#include "../../../Windows/Control/Edit.h"
#include "../../../Common/MyBuffer.h"

#include "PasswordDialogRes.h"

class CPasswordDialog: public NWindows::NControl::CModalDialog
{
  NWindows::NControl::CEdit _passwordEdit;
  CByteBuffer _vaultVersion;

  virtual void OnOK() Z7_override;
  virtual bool OnInit() Z7_override;
  virtual bool OnButtonClicked(unsigned buttonID, HWND buttonHWND) Z7_override;
  void SetTextSpec();
  void ReadControls();
  bool OnMessage(UINT msg, WPARAM wp, LPARAM lp) Z7_override;
  bool OnCommand(unsigned code, unsigned id, LPARAM param) Z7_override;
public:
  UString Password;
  bool ShowPassword;
  unsigned AssignmentCount = 0;
  UInt32 AssignmentCP = 0;
  
  CPasswordDialog(): ShowPassword(false) {}
  INT_PTR Create(HWND parentWindow = NULL) { return CModalDialog::Create(IDD_PASSWORD, parentWindow); }
};

#endif
