// Archive search uses the panel's normal item indices and extraction path.
#include "StdAfx.h"
#pragma warning(push,3)
#include <shlwapi.h>
#include "../../../Common/Wildcard.h"
#include "../../../Windows/PropVariant.h"
#include "../Agent/Agent.h"
#include "../Common/ImageType.h"
#include "Panel.h"
#include "Desktop.h"
#include "ArchiveKeys.h"
#include "App.h"

namespace {
using NDesk::Tr;
static CAgentFolder *Agent(IFolderFolder *folder)
{
  CMyComPtr<IArchiveFolderInternal> internal;
  CAgentFolder *agent=NULL;
  if (folder && folder->QueryInterface(IID_IArchiveFolderInternal,(void **)&internal)==S_OK &&
      internal && internal->GetAgentFolder(&agent)==S_OK) return agent;
  return NULL;
}

static bool Matches(const UString &name,const UStringVector &terms)
{
  FOR_VECTOR(i,terms) {
    const UString &term=terms[i];
    if (DoesNameContainWildcard(term) ? DoesWildcardMatchName(term,name) :
        StrStrIW(name,term)!=NULL) return true;
  }
  return terms.IsEmpty();
}
}

bool CPanel::CanSearch() const
{
  return !_parentFolders.IsEmpty() && Agent(_folder)!=NULL;
}

bool CPanel::SearchKey(const MSG &msg)
{
  if (msg.message!=WM_KEYDOWN || !msg.hwnd || msg.hwnd!=::GetFocus()) return false;
  const bool list=msg.hwnd==(HWND)_listView;
  const bool edit=msg.hwnd==_search.query;
  if (::GetKeyState(VK_MENU)<0 || ::GetKeyState(VK_SHIFT)<0 ||
      ::GetKeyState(VK_LWIN)<0 || ::GetKeyState(VK_RWIN)<0) return false;
  if (!list && !edit && msg.hwnd!=_search.type && msg.hwnd!=_search.recursive &&
      msg.hwnd!=_search.locate && msg.hwnd!=_search.close) return false;
  if (::GetKeyState(VK_CONTROL)<0) {
    if (msg.wParam!='F' || !CanSearch()) return false;
    // Keep previously configured adjacent-archive shortcuts usable.
    const NDesk::ArchiveKeys &keys=NDesk::archiveKeys;
    const WORD find=MAKEWORD('F',HOTKEYF_CONTROL);
    if (list && keys.Active(g_App.NumPanels) && CanSwitchArchive() &&
        (keys.previous==find || keys.next==find)) return false;
    OpenSearch();
    return true;
  }
  if (!_search.query) return false;
  if (msg.wParam==VK_ESCAPE) {
    if (msg.hwnd==_search.type && ::SendMessageW(_search.type,CB_GETDROPPEDSTATE,0,0)) return false;
    CloseSearch(false);
    return true;
  }
  if (edit && (msg.wParam==VK_RETURN || msg.wParam==VK_TAB)) {
    RefreshSearch();
    SetFocusToList();
    return true;
  }
  return false;
}

void CPanel::OpenSearch()
{
  if (!CanSearch()) return;
  if (!_search.query) {
    SaveSelectedState(_search.saved);
    _search.mode=_listViewMode;
    _search.flat=_flatMode;
    _search.origin={};
    ListView_GetOrigin((HWND)_listView,&_search.origin);
    if (_listViewMode==3) _search.origin.y=ListView_GetTopIndex((HWND)_listView);
    WPARAM font=::SendMessageW(_listView,WM_GETFONT,0,0);
    auto add=[&](int id,LPCWSTR cls,DWORD style,LPCWSTR text) {
      HWND w=::CreateWindowExW(id==6440?WS_EX_CLIENTEDGE:0,cls,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,
          0,0,0,0,*this,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
      ::SendMessageW(w,WM_SETFONT,font,FALSE);
      return w;
    };
    _search.query=add(6440,L"EDIT",ES_AUTOHSCROLL,L"");
    _search.type=add(6441,L"COMBOBOX",CBS_DROPDOWNLIST|WS_VSCROLL,L"");
    _search.recursive=add(6442,L"BUTTON",BS_AUTOCHECKBOX,Tr(L"包含子文件夹",L"Include subfolders"));
    _search.locate=add(6443,L"BUTTON",BS_PUSHBUTTON,Tr(L"定位原目录",L"Show in folder"));
    _search.close=add(6444,L"BUTTON",BS_PUSHBUTTON,Tr(L"关闭",L"Close"));
    if (!_search.query || !_search.type || !_search.recursive || !_search.locate || !_search.close) {
      HideSearch();
      return;
    }
    ::SendMessageW(_search.query,EM_SETCUEBANNER,TRUE,(LPARAM)Tr(
        L"搜索文件名，例如 *.jpg;*.png",L"Search names, e.g. *.jpg;*.png"));
    for (const wchar_t *s:{Tr(L"全部类型",L"All items"),Tr(L"仅显示图片",L"Images only"),
        Tr(L"仅显示文件夹",L"Folders only")})
      ::SendMessageW(_search.type,CB_ADDSTRING,0,(LPARAM)s);
    ::SendMessageW(_search.type,CB_SETCURSEL,0,0);
    ::SendMessageW(_search.recursive,BM_SETCHECK,BST_CHECKED,0);
    RECT r;
    GetClientRect(&r);
    ChangeWindowSize(r.right,r.bottom);
    _flatMode=true;
    RefreshSearch();
  }
  ::SetFocus(_search.query);
  ::SendMessageW(_search.query,EM_SETSEL,0,-1);
}

int CPanel::LayoutSearch(int width,int top,int unit)
{
  if (!_search.query) return 0;
  const int h=unit+4,g=4;
  const int row=width<26*h ? 1 : 0;
  int x=g,y=top+g;
  const int u=MyMin(h,MyMax(1,(width-5*g)/19));
  const int query=row ? width-2*g : width-19*u-6*g;
  ::MoveWindow(_search.query,x,y,MyMax(1,query),h,TRUE);
  if (row) y+=h+g;
  else x+=query+g;
  ::MoveWindow(_search.type,x,y,5*u,h*6,TRUE); x+=5*u+g;
  ::MoveWindow(_search.recursive,x,y,6*u,h,TRUE); x+=6*u+g;
  ::MoveWindow(_search.locate,x,y,5*u,h,TRUE); x+=5*u+g;
  ::MoveWindow(_search.close,x,y,3*u,h,TRUE);
  return y+h+g-top;
}

void CPanel::HideSearch()
{
  ::KillTimer(*this,6440);
  _flatMode=_search.flat;
  HWND query=_search.query;
  _search.query=NULL;
  for (HWND w:{query,_search.type,_search.recursive,_search.locate,_search.close})
    if (w) ::DestroyWindow(w);
  _search.type=_search.recursive=_search.locate=_search.close=NULL;
  RECT r;
  if (::GetClientRect(*this,&r)) ChangeWindowSize(r.right,r.bottom);
}

void CPanel::CloseSearch(bool locate)
{
  CSelectedState state;
  CMyComPtr<IFolderFolder> parent;
  if (locate) {
    const int pos=_listView.GetFocusedItem();
    CAgentFolder *agent=Agent(_folder);
    if (!agent || pos<0) return;
    const unsigned i=GetRealItemIndex(pos);
    if (i>=agent->_items.Size()) return;
    state.FocusedName=agent->GetName(i);
    state.FocusedName_Defined=true;
    if (agent->BindToFolder_Internal(agent->_items[i].DirIndex,&parent)!=S_OK || !parent) return;
  }
  HideSearch();
  if (locate) {
    SetNewFolder(parent);
    LoadFullPath();
    RefreshListCtrl(state);
  } else {
    RefreshListCtrl(_search.saved);
    HWND list=_listView;
    if (_listViewMode==3 && _search.mode==3) {
      RECT r;
      if (ListView_GetItemRect(list,0,&r,LVIR_BOUNDS))
        ListView_Scroll(list,0,(_search.origin.y-ListView_GetTopIndex(list))*(r.bottom-r.top));
    } else if (_listViewMode==0 && _search.mode==0) {
      POINT now={};
      ListView_GetOrigin(list,&now);
      ListView_Scroll(list,_search.origin.x-now.x,_search.origin.y-now.y);
    }
  }
  SetFocusToList();
}

bool CPanel::SearchCommand(unsigned code,HWND control)
{
  if (control==_search.query) {
    if (code==EN_CHANGE) ::SetTimer(*this,6440,160,NULL);
    if (code==EN_SETFOCUS) _panelCallback->PanelWasFocused();
  } else if (control==_search.type) {
    if (code==CBN_SELCHANGE) RefreshSearch();
  } else if (code==BN_CLICKED && (control==_search.close || control==_search.locate))
    CloseSearch(control==_search.locate);
  else if (code==BN_CLICKED && control==_search.recursive) RefreshSearch();
  else return false;
  return true;
}

void CPanel::RefreshSearch()
{
  ::KillTimer(*this,6440);
  if (!_search.query) return;
  RefreshListCtrl();
  ::EnableWindow(_search.locate,_listView.GetItemCount()>0);
}

void CPanel::FilterSearch()
{
  CAgentFolder *agent=Agent(_folder);
  if (!agent || !agent->_flatMode) return;
  const int len=::GetWindowTextLengthW(_search.query);
  UString text;
  ::GetWindowTextW(_search.query,text.GetBuf((unsigned)len),len+1);
  text.ReleaseBuf_CalcLen((unsigned)len);
  UStringVector terms;
  for (unsigned start=0,i=0;i<=text.Len();++i) {
    if (i!=text.Len() && text[i]!=L';' && text[i]!=L'；') continue;
    UString term=text.Mid(start,i-start);
    term.Trim();
    if (!term.IsEmpty()) terms.Add(term);
    start=i+1;
  }
  const LRESULT type=::SendMessageW(_search.type,CB_GETCURSEL,0,0);
  const bool recursive=::SendMessageW(_search.recursive,BM_GETCHECK,0,0)==BST_CHECKED;
  // Compact the freshly rebuilt flat map before the list, selection vector
  // and thumbnail worker see it. Archive indices remain unchanged.
  unsigned count=0;
  FOR_VECTOR(i,agent->_items) {
    const CProxyItem &item=agent->_items[i];
    if (!recursive && item.DirIndex!=agent->_proxyDirIndex) continue;
    const UString name=agent->GetName(i);
    if (!Matches(name,terms)) continue;
    if (type>0) {
      NWindows::NCOM::CPropVariant prop;
      if (_folder->GetProperty(i,kpidIsDir,&prop)!=S_OK) continue;
      const bool dir=prop.vt==VT_BOOL && prop.boolVal!=VARIANT_FALSE;
      if (type==1 ? (dir || !IsPreviewImage(name)) : !dir) continue;
    }
    agent->_items[count++]=item;
  }
  agent->_items.DeleteFrom(count);
  agent->_searchResults=true;
}
#pragma warning(pop)
