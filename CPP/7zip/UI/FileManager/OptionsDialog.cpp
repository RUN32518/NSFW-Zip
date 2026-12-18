// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// OptionsDialog.cpp

#include "StdAfx.h"

#include "../../../Windows/Control/Dialog.h"
#include "../../../Windows/Control/PropertyPage.h"

#include "DialogSize.h"

#include "EditPage.h"
#include "EditPageRes.h"
#include "FoldersPage.h"
#include "FoldersPageRes.h"
#include "LangPage.h"
#include "LangPageRes.h"
#include "MenuPage.h"
#include "MenuPageRes.h"
#include "SettingsPage.h"
#include "SettingsPageRes.h"
#include "SystemPage.h"
#include "SystemPageRes.h"

#include "App.h"
#include "LangUtils.h"
#include "MyLoadMenu.h"

#include "resource.h"
#include "Desktop.h"

using namespace NWindows;

class CDesktopPage: public NControl::CPropertyPage
{
  bool OnInit() Z7_override
  {
    using namespace NDesk;
    if (GetItem(IDC_VAULT))
    {
      SetItemText(IDC_VAULT,Tr(L"密码管理器...",L"Password Manager..."));
      SetItemText(IDT_VAULT_NOTE,Tr(L"仅保存手动添加的记录。密码由当前 Windows 用户保护，管理器会显示明文。无名称的记录在下拉列表中显示密码。",
          L"Only manually added entries are saved. Windows protects them for your account. Passwords are visible in the manager and for unnamed entries in the list."));
    }
    else
    {
      SetItemText(IDT_FILE_CP,Tr(L"文件名编码：",L"Filename encoding:"));
      SetItemText(IDT_PASSWORD_CP,Tr(L"ZIP 密码编码：",L"ZIP password encoding:"));
      SetItemText(IDC_PREVIEW,Tr(L"无法准确判断编码时显示文件名预览",L"Preview filenames when detection is uncertain"));
      FillCP(GetItem(IDC_FILE_CP),false,Read(L"FileCP"));
      FillCP(GetItem(IDC_PASSWORD_CP),true,Read(L"PasswordCP"));
      CheckButton(IDC_PREVIEW,Read(L"PreviewUncertain")!=0);
    }
    return CPropertyPage::OnInit();
  }
  bool OnCommand(unsigned code,unsigned id,LPARAM param) Z7_override
  {
    if (id==IDC_VAULT && code==BN_CLICKED) {NDesk::Manager(*this);return true;}
    if (code==CBN_SELCHANGE || id==IDC_PREVIEW) Changed();
    return CPropertyPage::OnCommand(code,id,param);
  }
  LONG OnApply() Z7_override
  {
    using namespace NDesk;
    if (GetItem(IDC_FILE_CP) &&
        (!Save(L"FileCP",SelectedCP(GetItem(IDC_FILE_CP))) ||
         !Save(L"PasswordCP",SelectedCP(GetItem(IDC_PASSWORD_CP))) ||
         !Save(L"PreviewUncertain",IsButtonCheckedBool(IDC_PREVIEW))))
    {
      MessageBoxW(*this,Tr(L"编码设置未保存。",L"Could not save settings."),L"NSFW-Zip",MB_ICONERROR);
      return PSNRET_INVALID_NOCHANGEPAGE;
    }
    return PSNRET_NOERROR;
  }
};

void OptionsDialog(HWND hwndOwner, HINSTANCE hInstance);
void OptionsDialog(HWND hwndOwner, HINSTANCE /* hInstance */)
{
  CSystemPage systemPage;
  CMenuPage menuPage;
  CFoldersPage foldersPage;
  CEditPage editPage;
  CSettingsPage settingsPage;
  CLangPage langPage;
  CDesktopPage encoding, passwords;

  CObjectVector<NControl::CPageInfo> pages;
  BIG_DIALOG_SIZE(200, 200);

  const UINT pageIDs[] = {
      SIZED_DIALOG(IDD_SYSTEM),
      SIZED_DIALOG(IDD_MENU),
      SIZED_DIALOG(IDD_FOLDERS),
      SIZED_DIALOG(IDD_EDIT),
      SIZED_DIALOG(IDD_SETTINGS),
      SIZED_DIALOG(IDD_LANG), IDD_DESKTOP, IDD_PASSWORD_OPTIONS };

  NControl::CPropertyPage *pagePointers[] = { &systemPage, &menuPage, &foldersPage, &editPage, &settingsPage, &langPage, &encoding, &passwords };
  
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(pageIDs); i++)
  {
    NControl::CPageInfo &page = pages.AddNew();
    page.ID = pageIDs[i];
    #ifdef Z7_LANG
    LangString_OnlyFromLangFile(page.ID, page.Title);
    #endif
    page.Page = pagePointers[i];
    if (page.ID==IDD_MENU) page.Title=NDesk::Tr(L"右键菜单",L"Context Menu");
    if (page.ID==IDD_DESKTOP) page.Title=NDesk::Tr(L"编码",L"Encoding");
    if (page.ID==IDD_PASSWORD_OPTIONS) page.Title=NDesk::Tr(L"密码",L"Passwords");
  }

  const INT_PTR res = NControl::MyPropertySheet(pages, hwndOwner, UString("NSFW-Zip ") + LangString(IDS_OPTIONS));
  
  if (res != -1 && res != 0)
  {
    if (langPage.LangWasChanged)
    {
      // g_App._window.SetText(LangString(IDS_APP_TITLE, 0x03000000));
      MyLoadMenu(true); // needResetMenu
      g_App.ReloadToolbars();
      g_App.MoveSubWindows(); // we need it to change list window aafter _toolBar.AutoSize();
      g_App.ReloadLangItems();
    }
  
    /*
    if (systemPage.WasChanged)
    {
      // probably it doesn't work, since image list is locked?
      g_App.SysIconsWereChanged();
    }
    */
    
    g_App.SetListSettings();
    g_App.RefreshAllPanels();
    // ::PostMessage(hwndOwner, kLangWasChangedMessage, 0 , 0);
  }
}
