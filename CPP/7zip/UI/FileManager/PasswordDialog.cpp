// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// PasswordDialog.cpp

#include "StdAfx.h"

#include "PasswordDialog.h"
#include "Desktop.h"

#ifdef Z7_LANG
#include "LangUtils.h"
#endif

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDT_PASSWORD_ENTER,
  IDX_PASSWORD_SHOW
};
#endif

void CPasswordDialog::ReadControls()
{
  _passwordEdit.GetText(Password);
  ShowPassword = IsButtonCheckedBool(IDX_PASSWORD_SHOW);
}

void CPasswordDialog::SetTextSpec()
{
  _passwordEdit.SetPasswordChar(ShowPassword ? 0: TEXT('*'));
  _passwordEdit.SetText(Password);
}

bool CPasswordDialog::OnInit()
{
  #ifdef Z7_LANG
  LangSetWindowText(*this, IDD_PASSWORD);
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  #endif
  using namespace NDesk;
  HWND box=GetItem(IDE_PASSWORD_PASSWORD);
  _passwordEdit.Attach(EditOf(box));
  FillPasswords(box,_vaultVersion);
  SetItemText(IDC_VAULT,Tr(L"密码管理器...",L"Password Manager..."));
  SetItemText(IDT_PASSWORD_CP,Tr(L"密码编码：",L"Password encoding:"));
  SetItemText(IDC_REUSE,Tr(L"全部应用",L"Apply to all"));
  SetItemText(IDC_SKIP_ARCHIVE,Tr(L"跳过",L"Skip"));
  if (AssignmentCount) {
    SetText(Tr(L"为选中任务指定密码",L"Assign password to selected tasks"));
    UString hint=Tr(L"将用于本批中选定的 ",L"Applies to ");
    hint.Add_UInt32(AssignmentCount);
    hint+=Tr(L" 个任务。留空可清除指定密码。",
        L" selected tasks in this batch. Leave blank to clear the assignment.");
    SetItemText(IDT_ARCHIVE,hint);
  } else {
    const UString &path=PasswordArchive();
    SetItemText(IDT_ARCHIVE,retryMessage.IsEmpty()?path:retryMessage+L"\r\n"+path);
  }
  ShowItem_Bool(IDC_REUSE,!AssignmentCount && batch);
  ShowItem_Bool(IDC_SKIP_ARCHIVE,!AssignmentCount && allowSkip);
  if (AssignmentCount || !allowSkip) {
    RECT r;
    ::GetWindowRect(GetItem(IDC_SKIP_ARCHIVE), &r);
    ::MapWindowPoints(NULL, *this, (POINT *)&r, 2);
    ::SetWindowPos(GetItem(IDOK), NULL, r.left, r.top, 0, 0,
        SWP_NOZORDER | SWP_NOSIZE | SWP_NOACTIVATE);
  }
  const bool showCP=AssignmentCount || PasswordIsZip();
  ShowItem_Bool(IDT_PASSWORD_CP,showCP);
  ShowItem_Bool(IDC_PASSWORD_CP,showCP);
  FillCP(GetItem(IDC_PASSWORD_CP),true,AssignmentCount ? AssignmentCP : PasswordCodePage());
  CheckButton(IDX_PASSWORD_SHOW, ShowPassword);
  SetTextSpec();
  CModalDialog::OnInit();
  ::SetFocus(EditOf(box));
  return false;
}

bool CPasswordDialog::OnMessage(UINT msg, WPARAM wp, LPARAM lp)
{
  if (msg == WM_DRAWITEM && wp == IDE_PASSWORD_PASSWORD)
    return NDesk::DrawPassword(*(const DRAWITEMSTRUCT *)lp);
  return CModalDialog::OnMessage(msg, wp, lp);
}

bool CPasswordDialog::OnCommand(unsigned code,unsigned id,LPARAM param)
{
  if (id==IDE_PASSWORD_PASSWORD && code==CBN_SELCHANGE)
    ::PostMessageW(*this,WM_COMMAND,IDC_PICK_PASSWORD,0);
  if (id==IDC_PICK_PASSWORD) { NDesk::PickPassword(*this,GetItem(IDE_PASSWORD_PASSWORD),_vaultVersion); return true; }
  return CModalDialog::OnCommand(code,id,param);
}

bool CPasswordDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  if (buttonID == IDC_VAULT) {
    NDesk::Manager(*this);
    NDesk::FillPasswords(GetItem(IDE_PASSWORD_PASSWORD),_vaultVersion);
    return true;
  }
  if (buttonID==IDC_SKIP_ARCHIVE && !AssignmentCount && NDesk::allowSkip) {NDesk::skip=true;End(IDCANCEL);return true;}
  if (buttonID == IDX_PASSWORD_SHOW)
  {
    ReadControls();
    SetTextSpec();
    return true;
  }
  return CDialog::OnButtonClicked(buttonID, buttonHWND);
}

void CPasswordDialog::OnOK()
{
  if (!NDesk::PickPassword(*this,GetItem(IDE_PASSWORD_PASSWORD),_vaultVersion)) return;
  ReadControls();
  if (AssignmentCount) AssignmentCP=NDesk::SelectedCP(GetItem(IDC_PASSWORD_CP));
  else {
    NDesk::reuse=NDesk::batch && IsButtonCheckedBool(IDC_REUSE);
    if (NDesk::PasswordIsZip()) NDesk::PasswordCodePage()=NDesk::SelectedCP(GetItem(IDC_PASSWORD_CP));
  }
  CModalDialog::OnOK();
}
