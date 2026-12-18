// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// AboutDialog.cpp

#include "StdAfx.h"
#include "../../../../C/NsfwZip.h"

#include "../../../../C/CpuArch.h"

#include "../../MyVersion.h"

#include "../Common/LoadCodecs.h"

#include "AboutDialog.h"
#include "PropertyNameRes.h"

#include "HelpUtils.h"
#include "LangUtils.h"

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDT_ABOUT_INFO
};
#endif

#include "../../../Windows/DLL.h"
#define kHelpTopic "start.htm"

#define LLL_(quote) L##quote
#define LLL(quote) LLL_(quote)

extern CCodecs *g_CodecsObj;

bool CAboutDialog::OnInit()
{
  #ifdef Z7_EXTERNAL_CODECS
  if (g_CodecsObj)
  {
    UString s;
    g_CodecsObj->GetCodecsErrorMessage(s);
    if (!s.IsEmpty())
      MessageBoxW(GetParent(), s, L"NSFW-Zip", MB_ICONERROR);
  }
  #endif

  #ifdef Z7_LANG
  LangSetWindowText(*this, IDD_ABOUT);
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
  #endif
#ifdef NSFWZIP_PORTABLE
  SetItemText(IDT_ABOUT_VERSION, UString(NSFWZIP_NAME " " NSFWZIP_VERSION " Portable (" MY_CPU_NAME ")"));
#else
  SetItemText(IDT_ABOUT_VERSION, UString(NSFWZIP_NAME " " NSFWZIP_VERSION " (" MY_CPU_NAME ")"));
#endif
  UString base = L"Based on 7-Zip ";
  #ifdef Z7_LANG
  if (g_LangID.IsEqualTo_Ascii_NoCase("zh-cn"))
    base = L"\x57FA\x4E8E 7-Zip ";
  #endif
  base += LLL(MY_VERSION) L" (" LLL(MY_DATE) L")";
  SetItemText(IDT_ABOUT_DATE, base);
  
  NormalizePosition();
  return CModalDialog::OnInit();
}

void CAboutDialog::OnHelp()
{
  ShowHelpWindow(kHelpTopic);
}

bool CAboutDialog::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  if (buttonID != IDB_ABOUT_HOMEPAGE)
    return CModalDialog::OnButtonClicked(buttonID, buttonHWND);
  FString path = NWindows::NDLL::GetModuleDirPrefix();
  path += "License.txt";
  ::ShellExecuteW(NULL, NULL, fs2us(path), NULL, NULL, SW_SHOWNORMAL);
  return true;
}
