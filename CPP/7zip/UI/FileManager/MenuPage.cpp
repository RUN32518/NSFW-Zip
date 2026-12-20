// Modified by the NSFW-Zip project on 2026-12-17, 2026-12-18.
// MenuPage.cpp

#include "StdAfx.h"
#include "../../../../C/NsfwZip.h"

#include "../Common/ZipRegistry.h"

#include "../../../Windows/DLL.h"
#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/FileFind.h"

#include "../Explorer/ContextMenuFlags.h"
#include "../Explorer/RegistryContextMenu.h"
#include "../Explorer/resource.h"

#include "../FileManager/PropertyNameRes.h"

#include "../GUI/ExtractDialogRes.h"

#include "FormatUtils.h"
#include "HelpUtils.h"
#include "LangUtils.h"
#include "MenuPage.h"
#include "Desktop.h"
#include "MenuPageRes.h"


using namespace NWindows;
using namespace NContextMenuFlags;

#ifdef Z7_LANG
static const UInt32 kLangIDs[] =
{
  IDX_SYSTEM_INTEGRATE_TO_MENU,
  IDX_SYSTEM_ICON_IN_MENU,
  IDX_EXTRACT_ELIM_DUP,
  IDT_SYSTEM_ZONE,
};
#endif

#define kMenuTopic "fm/options.htm#sevenZip"

void CMenuPage::LoadLevel()
{
  _initMode=true;
  CheckButton(6350,_level==0);
  CheckButton(6351,_level==1);
  ListView_DeleteAllItems((HWND)_listView);
  const bool zh=g_LangID.IsEqualTo_Ascii_NoCase("zh-cn");
  for (unsigned i=0;i<NLayout::Count-_level;i++) {
    const unsigned key=NLayout::ListKey(i,_level);
    UString label=NLayout::Label(key,zh,UString(zh?L"作品\\":L"Archive\\"));
    _listView.InsertItem(i,label);
    _listView.SetCheckState(i,_layout.levels[_level].Has(key));
  }
  _listView.SetColumnWidthAuto(0);
  // Use the actual checkbox list row height, including the DPI-scaled state icon.
  RECT row;
  if (ListView_GetItemRect((HWND)_listView, 0, &row, LVIR_BOUNDS))
    SendMessageW(GetItem(6353), LB_SETITEMHEIGHT, 0, row.bottom - row.top);
  _initMode=false;
  Preview();
}

void CMenuPage::Preview(int select)
{
  HWND box=GetItem(6353);
  SendMessageW(box,LB_RESETCONTENT,0,0);
  const bool zh=g_LangID.IsEqualTo_Ascii_NoCase("zh-cn");
  const auto &v=_layout.levels[_level];
  int count=0;
  int extent=0;
  bool separator=false;
  for (unsigned i=0;i<v.size;i++) {
    unsigned key=v.order[i];
    if (key==NLayout::Sep) {
      if (!count || separator) continue;
      bool more=false;
      for (unsigned j=i+1;j<v.size;j++)
        if (v.Has(v.order[j]) && (v.order[j]!=NLayout::Root || _layout.levels[1].enabled)) { more=true; break; }
      if (!more) continue;
    } else if (!v.Has(key)) continue;
    if (key==NLayout::Root && !_layout.levels[1].enabled) continue;
    separator=key==NLayout::Sep;
    UString s=NLayout::Label(key,zh,UString(zh?L"作品\\":L"Archive\\"));
    const int width=ListView_GetStringWidth((HWND)_listView,s.Ptr());
    if (width>extent) extent=width;
    SendMessageW(box,LB_ADDSTRING,0,(LPARAM)s.Ptr());
    SendMessageW(box,LB_SETITEMDATA,(WPARAM)count++,i);
  }
  SendMessageW(box,LB_SETHORIZONTALEXTENT,(WPARAM)(extent+6),0);
  if (count>0) SendMessageW(box,LB_SETCURSEL,(WPARAM)(select<count?select:count-1),0);
}

bool CMenuPage::EditLevel(unsigned id)
{
  if (id==6350 || id==6351) { _level=id-6350; LoadLevel(); return true; }
  auto &v=_layout.levels[_level];
  HWND box=GetItem(6353);
  int sel=(int)SendMessageW(box,LB_GETCURSEL,0,0);
  const int n=(int)SendMessageW(box,LB_GETCOUNT,0,0);
  unsigned ix=sel<0?v.size:(unsigned)SendMessageW(box,LB_GETITEMDATA,(WPARAM)sel,0);
  if (id==6354 || id==6355) {
    v.enabled=id==6354?NLayout::All(_level):0;
    LoadLevel();
  }
  else if (id==6358) {
    if (v.size>=NLayout::Limit || sel<0 || sel+1>=n || v.order[ix]==NLayout::Sep ||
        v.order[SendMessageW(box,LB_GETITEMDATA,(WPARAM)(sel+1),0)]==NLayout::Sep) return true;
    ++ix;
    for (unsigned j=v.size;j>ix;j--) v.order[j]=v.order[j-1];
    v.order[ix]=NLayout::Sep;
    ++v.size;
    Preview(sel+1);
  }
  else if (id==6359) {
    if (ix>=v.size || v.order[ix]!=NLayout::Sep) return true;
    for (unsigned j=ix+1;j<v.size;j++) v.order[j-1]=v.order[j];
    --v.size;
    Preview(sel);
  }
  else {
    int next=sel+(id==6356?-1:1);
    if (sel<0 || next<0 || next>=n) return true;
    unsigned other=(unsigned)SendMessageW(box,LB_GETITEMDATA,(WPARAM)next,0);
    Byte tmp=v.order[ix]; v.order[ix]=v.order[other]; v.order[other]=tmp;
    Preview(next);
  }
  _flags_Changed=true;
  Changed();
  return true;
}

#if !defined(_WIN64)
extern bool g_Is_Wow64;
#endif

#ifndef KEY_WOW64_64KEY
  #define KEY_WOW64_64KEY (0x0100)
#endif

#ifndef KEY_WOW64_32KEY
  #define KEY_WOW64_32KEY (0x0200)
#endif


static void LoadLang_Spec(UString &s, UInt32 id, const char *eng)
{
  LangString(id, s);
  if (s.IsEmpty())
    s = eng;
  s.RemoveChar(L'&');
}


bool CMenuPage::OnInit()
{
  _initMode = true;

  Clear_MenuChanged();
  
#ifdef Z7_LANG
  LangSetDlgItems(*this, kLangIDs, Z7_ARRAY_SIZE(kLangIDs));
#endif

  #ifdef UNDER_CE

  HideItem(IDX_SYSTEM_INTEGRATE_TO_MENU);
  HideItem(IDX_SYSTEM_INTEGRATE_TO_MENU_2);

  #else

  {
    UString s;
    {
      CWindow window(GetItem(IDX_SYSTEM_INTEGRATE_TO_MENU));
      window.GetText(s);
    }
    UString bit64 = LangString(IDS_PROP_BIT64);
    if (bit64.IsEmpty())
      bit64 = "64-bit";
    #ifdef _WIN64
      bit64.Replace(L"64", L"32");
    #endif
    s.Add_Space();
    s.Add_Char('(');
    s += bit64;
    s.Add_Char(')');
    SetItemText(IDX_SYSTEM_INTEGRATE_TO_MENU_2, s);
  }

  const FString prefix = NDLL::GetModuleDirPrefix();
  
  _dlls[0].ctrl = IDX_SYSTEM_INTEGRATE_TO_MENU;
  _dlls[1].ctrl = IDX_SYSTEM_INTEGRATE_TO_MENU_2;
  
  _dlls[0].wow = 0;
  _dlls[1].wow =
      #ifdef _WIN64
        KEY_WOW64_32KEY
      #else
        KEY_WOW64_64KEY
      #endif
      ;

  for (unsigned d = 0; d < 2; d++)
  {
    CShellDll &dll = _dlls[d];

    dll.wasChanged = false;

    #ifndef _WIN64
    if (d != 0 && !g_Is_Wow64)
    {
      HideItem(dll.ctrl);
      continue;
    }
    #endif

    FString &path = dll.Path;
    path = prefix;
    path += (d == 0 ? NSFWZIP_SHELL :
        #ifdef _WIN64
          "NSFW-ZipShell32.dll"
        #else
          "NSFW-ZipShell64.dll"
        #endif
        );


    if (!NFile::NFind::DoesFileExist_Raw(path))
    {
      path.Empty();
      EnableItem(dll.ctrl, false);
    }
    else
    {
      dll.prevValue = CheckContextMenuHandler(fs2us(path), dll.wow);
      CheckButton(dll.ctrl, dll.prevValue);
    }
  }

  #endif


  CContextMenuInfo ci;
  ci.Load();

  CheckButton(IDX_SYSTEM_ICON_IN_MENU, ci.MenuIcons.Val);
  CheckButton(IDX_EXTRACT_ELIM_DUP, ci.ElimDup.Val);

  _listView.Attach(GetItem(IDL_SYSTEM_OPTIONS));
  _zoneCombo.Attach(GetItem(IDC_SYSTEM_ZONE));

  {
    unsigned wz = ci.WriteZone;
    if (wz == (UInt32)(Int32)-1)
      wz = 0;
    for (unsigned i = 0; i <= 3; i++)
    {
      unsigned val = i;
      UString s;
      if (i == 3)
      {
        if (wz < 3)
          break;
        val = wz;
      }
      else
      {
        #define MY_IDYES  406
        #define MY_IDNO   407
        if (i == 0)
          LoadLang_Spec(s, MY_IDNO, "No");
        else if (i == 1)
          LoadLang_Spec(s, MY_IDYES, "Yes");
        else
          LangString(IDT_ZONE_FOR_OFFICE, s);
      }
      if (s.IsEmpty())
        s.Add_UInt32(val);
      if (i == 0)
        s.Insert(0, L"* ");
      const int index = (int)_zoneCombo.AddString_SetItemData(s, (LPARAM)val);
      if (val == wz)
        _zoneCombo.SetCurSel(index);
    }
  }


  const UInt32 newFlags = LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT;
  _listView.SetExtendedListViewStyle(newFlags, newFlags);

  _listView.InsertColumn(0, L"", 200);

  _layout.Load(ci.Flags,ci.Cascaded.Val);
  const wchar_t *cn[]={L"一级菜单",L"二级菜单",L"菜单预览",L"",L"全选",L"全不选",L"上移",L"下移",L"添加分隔线",L"删除分隔线"};
  if (g_LangID.IsEqualTo_Ascii_NoCase("zh-cn"))
    for (unsigned i=0;i<10;i++) if (i!=3) SetItemText(6350+i,cn[i]);
  LoadLevel();

  return CPropertyPage::OnInit();
}


#ifndef UNDER_CE

static void ShowMenuErrorMessage(const wchar_t *m, HWND hwnd)
{
  MessageBoxW(hwnd, m, L"NSFW-Zip", MB_ICONERROR);
}

#endif


LONG CMenuPage::OnApply()
{
  #ifndef UNDER_CE
  
  for (unsigned d = 2; d != 0;)
  {
    d--;
    CShellDll &dll = _dlls[d];
    if (dll.wasChanged && !dll.Path.IsEmpty())
    {
      const bool newVal = IsButtonCheckedBool(dll.ctrl);
      const LONG res = SetContextMenuHandler(newVal, fs2us(dll.Path), dll.wow);
      if (res != ERROR_SUCCESS && (dll.prevValue != newVal || newVal))
        ShowMenuErrorMessage(NError::MyFormatMessage(res), *this);
      dll.prevValue = CheckContextMenuHandler(fs2us(dll.Path), dll.wow);
      CheckButton(dll.ctrl, dll.prevValue);
      dll.wasChanged = false;
    }
  }

  #endif

  if (_menuIcons_Changed
      || _elimDup_Changed
      || _writeZone_Changed
      || _flags_Changed)
  {
    CContextMenuInfo ci;
    ci.Cascaded.Def = false;

    ci.MenuIcons.Val = IsButtonCheckedBool(IDX_SYSTEM_ICON_IN_MENU);
    ci.MenuIcons.Def = _menuIcons_Changed;
    
    ci.ElimDup.Val = IsButtonCheckedBool(IDX_EXTRACT_ELIM_DUP);
    ci.ElimDup.Def = _elimDup_Changed;

    {
      int zoneIndex = (int)_zoneCombo.GetItemData_of_CurSel();
      if (zoneIndex <= 0)
        zoneIndex = -1;
      ci.WriteZone = (UInt32)(Int32)zoneIndex;
    }

    if (_flags_Changed && !_layout.Save()) {
      MessageBoxW(*this,NDesk::Tr(L"菜单设置保存失败",L"Cannot save menu settings"),L"NSFW-Zip",MB_ICONERROR);
      return PSNRET_INVALID_NOCHANGEPAGE;
    }
    ci.Flags_Def=false;
    ci.Save();

    Clear_MenuChanged();
  }

  // UnChanged();

  return PSNRET_NOERROR;
}

void CMenuPage::OnNotifyHelp()
{
  ShowHelpWindow(kMenuTopic);
}

bool CMenuPage::OnButtonClicked(unsigned buttonID, HWND buttonHWND)
{
  if (buttonID==6350 || buttonID==6351 || (buttonID>=6354 && buttonID<=6359)) return EditLevel(buttonID);
  switch (buttonID)
  {
    #ifndef UNDER_CE
    case IDX_SYSTEM_INTEGRATE_TO_MENU:
    case IDX_SYSTEM_INTEGRATE_TO_MENU_2:
    {
      for (unsigned d = 0; d < 2; d++)
      {
        CShellDll &dll = _dlls[d];
        if (buttonID == dll.ctrl && !dll.Path.IsEmpty())
          dll.wasChanged = true;
      }
      break;
    }
    #endif

    case IDX_SYSTEM_ICON_IN_MENU: _menuIcons_Changed = true; break;
    case IDX_EXTRACT_ELIM_DUP: _elimDup_Changed = true; break;
    // case IDX_EXTRACT_WRITE_ZONE: _writeZone_Changed = true; break;
      
    default:
      return CPropertyPage::OnButtonClicked(buttonID, buttonHWND);
  }
  
  Changed();
  return true;
}


bool CMenuPage::OnCommand(unsigned code, unsigned itemID, LPARAM param)
{
  if (code == CBN_SELCHANGE && itemID == IDC_SYSTEM_ZONE)
  {
    _writeZone_Changed = true;
    Changed();
    return true;
  }
  return CPropertyPage::OnCommand(code, itemID, param);
}


bool CMenuPage::OnNotify(UINT controlID, LPNMHDR lParam)
{
  if (lParam->hwndFrom == HWND(_listView))
  {
    switch (lParam->code)
    {
      case (LVN_ITEMCHANGED):
        return OnItemChanged((const NMLISTVIEW *)lParam);
    }
  }
  return CPropertyPage::OnNotify(controlID, lParam);
}


bool CMenuPage::OnItemChanged(const NMLISTVIEW *info)
{
  if (_initMode)
    return true;
  if ((info->uChanged & LVIF_STATE) != 0)
  {
    UINT oldState = info->uOldState & LVIS_STATEIMAGEMASK;
    UINT newState = info->uNewState & LVIS_STATEIMAGEMASK;
    if (oldState != newState)
    {
      if (info->iItem<0 || (unsigned)info->iItem>=NLayout::Count-_level) return true;
      _layout.levels[_level].Set(NLayout::ListKey((unsigned)info->iItem,_level),newState==INDEXTOSTATEIMAGEMASK(2));
      Preview();
      _flags_Changed = true;
      Changed();
    }
  }
  return true;
}
