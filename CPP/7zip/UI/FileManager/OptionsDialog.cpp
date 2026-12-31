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
#include "ArchiveKeys.h"
#include "PageSettings.h"
#include "../../../Common/StringToInt.h"
#include "../Common/ArchivePreview.h"
#include <commdlg.h>

using namespace NWindows;

class CTransferPage: public NControl::CPropertyPage
{
public:
  bool applied=false;
  bool OnInit() Z7_override
  {
    using NDesk::Tr;
    SetItemText(IDT_TRANSFER,Tr(
        L"可在安装版和便携版之间迁移已保存的右键菜单、解压、编码、预览、图像查看器、缩略图和相邻包快捷键设置。请先应用其他页面的更改。\r\n\r\n密码库、历史记录、文件关联和外壳注册不受影响。",
        L"Transfer saved menu, extraction, encoding, preview, viewer, thumbnail and archive shortcut settings between editions. Apply other changes first.\r\n\r\nPasswords, history, associations and shell registration are excluded."));
    SetItemText(IDB_EXPORT_SETTINGS,Tr(L"导出设置...",L"Export settings..."));
    SetItemText(IDB_IMPORT_SETTINGS,Tr(L"导入设置...",L"Import settings..."));
    SetItemText(IDB_RESET_SETTINGS,Tr(L"恢复默认设置",L"Restore defaults"));
    return CPropertyPage::OnInit();
  }
  bool OnButtonClicked(unsigned id,HWND button) Z7_override
  {
    if (id<IDB_EXPORT_SETTINGS || id>IDB_RESET_SETTINGS)
      return CPropertyPage::OnButtonClicked(id,button);
    const int applyButton=0x3021; // ID_APPLY_NOW in the native property sheet
    if (::IsWindowEnabled(::GetDlgItem(GetParent(),applyButton))) {
      MessageBoxW(*this,NDesk::Tr(L"请先应用其他页面的更改。",L"Apply changes on other pages first."),L"NSFW-Zip",MB_ICONINFORMATION);
      return true;
    }
    if (NDesk::TransferSettings(*this,id)) {
      applied=true;
      // Do not let already initialised pages overwrite the new profile.
      ::PostMessage(GetParent(),PSM_PRESSBUTTON,PSBTN_CANCEL,0);
    }
    return true;
  }
};

class CPreviewPage: public NControl::CPropertyPage
{
  bool ready=false;
  bool viewerChanged=false;
  void EnableKeys() {
    const BOOL on=IsButtonCheckedBool(IDC_ARCHIVE_KEYS);
    for (int id=IDC_ARCHIVE_DUAL;id<=IDK_NEXT;id++) ::EnableWindow(GetItem(id),on);
  }
  void SetKey(int id,WORD key) {
    if (LOBYTE(key)>=VK_PRIOR && LOBYTE(key)<=VK_DOWN) key|=HOTKEYF_EXT<<8;
    ::SendMessageW(GetItem(id),HKM_SETHOTKEY,key,0);
  }
  WORD Key(int id) {
    return (WORD)(::SendMessageW(GetItem(id),HKM_GETHOTKEY,0,0)&0xf7ff);
  }
  void SetKeys(const NDesk::ArchiveKeys &keys) {
    CheckButton(IDC_ARCHIVE_KEYS,keys.enabled);
    CheckButton(IDC_ARCHIVE_DUAL,keys.dual);
    SetKey(IDK_PREVIOUS,keys.previous);
    SetKey(IDK_NEXT,keys.next);
    EnableKeys();
  }
  void EnablePath()
  {
    const bool on=IsButtonCheckedBool(IDC_VIEW_OTHER);
    ::EnableWindow(GetItem(IDE_VIEW_PATH),on);
    ::EnableWindow(GetItem(IDB_VIEW_PATH),on);
  }
  bool OnInit() Z7_override
  {
    using namespace NDesk;
    SetItemText(IDT_MENU_PREVIEW,Tr(L"压缩文件预览（右键菜单）",L"Archive preview (context menu)"));
    SetItemText(IDT_ROW_LIMIT,Tr(L"预览文件数量限制 (1-30)",L"Preview item limit (1-30)"));
    SetItemText(IDC_TREE_PREVIEW,Tr(L"以树形结构预览压缩文件",L"Show archive as a tree"));
    unsigned rows=Read(L"MenuPreviewLimit",NPreview::DefaultRows);
    ::SetDlgItemInt(*this,IDE_ROW_LIMIT,rows && rows<=NPreview::MaxRows?rows:NPreview::DefaultRows,FALSE);
    CheckButton(IDC_TREE_PREVIEW,Read(L"MenuPreviewTree",1)!=0);
    SetItemText(IDT_VIEWER,Tr(L"图像查看器",L"Image viewer"));
    SetItemText(IDC_VIEW_SYSTEM,Tr(L"使用文件关联的程序（7-Zip 默认）",L"Use the associated application (7-Zip default)"));
    SetItemText(IDC_VIEW_OTHER,Tr(L"使用 Honeyview（需单独安装）",L"Use Honeyview (separate installation)"));
    SetItemText(IDT_VIEW_NOTE,Tr(L"Honeyview 单独询问密码。无法直读时，临时提取前会先询问。",
        L"Honeyview opens archives directly and asks for passwords separately. Temporary extraction requires confirmation."));
    const UString path=ViewerPath();
    CheckButton(UseHoneyview()?IDC_VIEW_OTHER:IDC_VIEW_SYSTEM,true);
    SetItemText(IDE_VIEW_PATH,IsHoneyview(path)?path:FindHoneyview());
    EnablePath();
    SetItemText(IDT_ARCHIVE_KEYS,Tr(L"相邻压缩包",L"Adjacent archives"));
    SetItemText(IDC_ARCHIVE_KEYS,Tr(L"启用切换相邻压缩包的快捷键",L"Enable archive navigation shortcuts"));
    SetItemText(IDC_ARCHIVE_DUAL,Tr(L"双面板模式下也启用",L"Also enable in two-panel mode"));
    SetItemText(IDT_PREVIOUS_KEY,Tr(L"上一个压缩包",L"Previous archive"));
    SetItemText(IDT_NEXT_KEY,Tr(L"下一个压缩包",L"Next archive"));
    SetItemText(IDB_DEFAULT_KEYS,Tr(L"恢复默认",L"Defaults"));
    SetItemText(IDT_KEYS_HINT,Tr(L"在框内按下组合键，按 Backspace 清空。双面板启用后，默认的 Alt + ↑ 将替代同步目录操作。",
        L"Press a shortcut or Backspace to clear it. In two panels, the default Alt+Up replaces folder synchronization."));
    SetKeys(archiveKeys);
    ready=true;
    return CPropertyPage::OnInit();
  }
  bool OnCommand(unsigned code,unsigned id,LPARAM param) Z7_override
  {
    if (ready && code==BN_CLICKED && (id==IDC_ARCHIVE_KEYS || id==IDC_ARCHIVE_DUAL || id==IDB_DEFAULT_KEYS)) {
      if (id==IDB_DEFAULT_KEYS) SetKeys(NDesk::ArchiveKeys());
      else EnableKeys();
      Changed();
      return true;
    }
    if (ready && code==EN_CHANGE && (id==IDK_PREVIOUS || id==IDK_NEXT)) Changed();
    if (ready && id==IDB_VIEW_PATH && code==BN_CLICKED) {
      wchar_t path[MAX_PATH]={};
      OPENFILENAMEW of={};
      of.lStructSize=sizeof(of); of.hwndOwner=*this;
      of.lpstrFilter=L"Honeyview.exe\0Honeyview.exe\0"; of.lpstrFile=path; of.nMaxFile=MAX_PATH;
      of.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
      if (GetOpenFileNameW(&of)) SetItemText(IDE_VIEW_PATH,path);
      return true;
    }
    if (ready && (((id==IDE_VIEW_PATH || id==IDE_ROW_LIMIT) && code==EN_CHANGE) ||
        (id==IDC_TREE_PREVIEW && code==BN_CLICKED) ||
        ((id==IDC_VIEW_SYSTEM || id==IDC_VIEW_OTHER) && code==BN_CLICKED))) {
      if (id==IDC_VIEW_SYSTEM || id==IDC_VIEW_OTHER || id==IDE_VIEW_PATH) viewerChanged=true;
      EnablePath();
      Changed();
    }
    return CPropertyPage::OnCommand(code,id,param);
  }
  LONG OnApply() Z7_override
  {
    using namespace NDesk;
    ArchiveKeys keys;
    keys.enabled=IsButtonCheckedBool(IDC_ARCHIVE_KEYS);
    keys.dual=IsButtonCheckedBool(IDC_ARCHIVE_DUAL);
    keys.previous=Key(IDK_PREVIOUS);
    keys.next=Key(IDK_NEXT);
    const bool same=keys.previous && keys.previous==keys.next;
    if (same || !keys.Allowed(keys.previous) || !keys.Allowed(keys.next)) {
      MessageBoxW(*this,same?Tr(L"两个快捷键不能相同。",L"Choose different shortcuts."):
          Tr(L"此快捷键已被占用或不受支持。请使用其他组合键，例如 Alt + PgUp。",
             L"Shortcut reserved or unsupported. Try another combination, such as Alt+PgUp."),
          L"NSFW-Zip",MB_ICONWARNING);
      return PSNRET_INVALID_NOCHANGEPAGE;
    }
    const bool custom=IsButtonCheckedBool(IDC_VIEW_OTHER);
    UString path;
    GetItemText(IDE_VIEW_PATH,path);
    path.Trim();
    UString rows;
    GetItemText(IDE_ROW_LIMIT,rows);
    const wchar_t *end;
    const UInt32 limit=ConvertStringToUInt32(rows.Ptr(),&end);
    if (!limit || *end || limit>NPreview::MaxRows) {
      MessageBoxW(*this,Tr(L"请输入 1 到 30 之间的数量。",L"Enter a limit from 1 to 30."),L"NSFW-Zip",MB_ICONWARNING);
      return PSNRET_INVALID_NOCHANGEPAGE;
    }
    if (viewerChanged && custom && !IsHoneyview(path)) {
      MessageBoxW(*this,Tr(L"请选择有效的 Honeyview.exe。",L"Choose a valid Honeyview.exe."),L"NSFW-Zip",MB_ICONWARNING);
      return PSNRET_INVALID_NOCHANGEPAGE;
    }
    PageSettings page;
    if (viewerChanged) {
      if (custom) page.SetString(L"ImageViewerPath",path);
      page.Set(L"UseHoneyview",custom);
    }
    page.Set(L"MenuPreviewLimit",limit);
    page.Set(L"MenuPreviewTree",IsButtonCheckedBool(IDC_TREE_PREVIEW));
    page.Set(L"ArchiveKeys",keys.Pack());
    if (!page.Save(*this)) return PSNRET_INVALID_NOCHANGEPAGE;
    archiveKeys=keys;
    viewerChanged=false;
    return PSNRET_NOERROR;
  }
};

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
    if (!GetItem(IDC_FILE_CP)) return PSNRET_NOERROR;
    const UInt32 file=SelectedCP(GetItem(IDC_FILE_CP));
    const UInt32 password=SelectedCP(GetItem(IDC_PASSWORD_CP));
    if (SendItemMessage(IDC_FILE_CP,CB_GETCURSEL,0,0)==CB_ERR ||
        SendItemMessage(IDC_PASSWORD_CP,CB_GETCURSEL,0,0)==CB_ERR ||
        !ValidCP(file) || !ValidCP(password))
    {
      MessageBoxW(*this,Tr(L"请选择有效的文件名和密码编码。",L"Select valid filename and password encodings."),L"NSFW-Zip",MB_ICONWARNING);
      return PSNRET_INVALID_NOCHANGEPAGE;
    }
    PageSettings page;
    page.Set(L"FileCP",file);
    page.Set(L"PasswordCP",password);
    page.Set(L"PreviewUncertain",IsButtonCheckedBool(IDC_PREVIEW));
    if (!page.Save(*this)) return PSNRET_INVALID_NOCHANGEPAGE;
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
  CPreviewPage preview;
  CTransferPage transfer;

  CObjectVector<NControl::CPageInfo> pages;
  BIG_DIALOG_SIZE(200, 200);

  const UINT pageIDs[] = {
      SIZED_DIALOG(IDD_SYSTEM),
      SIZED_DIALOG(IDD_MENU),
      SIZED_DIALOG(IDD_FOLDERS),
      SIZED_DIALOG(IDD_EDIT),
      SIZED_DIALOG(IDD_SETTINGS),
      SIZED_DIALOG(IDD_LANG), IDD_DESKTOP, IDD_PASSWORD_OPTIONS, IDD_PREVIEW_OPTIONS, IDD_TRANSFER };

  NControl::CPropertyPage *pagePointers[] = { &systemPage, &menuPage, &foldersPage, &editPage, &settingsPage, &langPage, &encoding, &passwords, &preview, &transfer };
  
  for (unsigned i = 0; i < Z7_ARRAY_SIZE(pageIDs); i++)
  {
    NControl::CPageInfo &page = pages.AddNew();
    page.ID = pageIDs[i];
    #ifdef Z7_LANG
    LangString_OnlyFromLangFile(page.ID, page.Title);
    #endif
    page.Page = pagePointers[i];
    if (page.ID==IDD_TRANSFER) page.Title=NDesk::Tr(L"设置迁移",L"Transfer");
    if (page.ID==IDD_MENU) page.Title=NDesk::Tr(L"右键菜单",L"Context Menu");
    if (page.ID==IDD_DESKTOP) page.Title=NDesk::Tr(L"编码",L"Encoding");
    if (page.ID==IDD_PREVIEW_OPTIONS) page.Title=NDesk::Tr(L"预览",L"Preview");
    if (page.ID==IDD_PASSWORD_OPTIONS) page.Title=NDesk::Tr(L"密码",L"Passwords");
  }

  const INT_PTR res = NControl::MyPropertySheet(pages, hwndOwner, UString("NSFW-Zip ") + LangString(IDS_OPTIONS));
  
  NDesk::archiveKeys.Load();
  if (transfer.applied)
    for (unsigned i=0;i<kNumPanelsMax;++i) g_App.Panels[i].ReloadThumbnailSize();

  if (transfer.applied || (res != -1 && res != 0))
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
