// Archive search uses the panel's normal item indices and extraction path.
#include "StdAfx.h"
#pragma warning(push,3)
#include <algorithm>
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
const DWORD kSearchDelay=160, kBroadSearchDelay=240;
const unsigned kBroadResultCount=10000;

static const wchar_t *const kSearchTypes[][4]={
  {L"全部类型",L"All items",L"全部",L"All"},
  {L"仅显示图片",L"Images only",L"图片",L"Pics"},
  {L"仅显示文件夹",L"Folders only",L"目录",L"Dirs"}
};

static void SetSearchTypes(HWND box,bool compact)
{
  const LRESULT selected=::SendMessageW(box,CB_GETCURSEL,0,0);
  ::SendMessageW(box,CB_RESETCONTENT,0,0);
  for (const auto &type:kSearchTypes)
    ::SendMessageW(box,CB_ADDSTRING,0,(LPARAM)(compact ? Tr(type[2],type[3]) : Tr(type[0],type[1])));
  ::SendMessageW(box,CB_SETCURSEL,selected==CB_ERR ? 0 : selected,0);
}

static int TextWidth(HDC dc,const wchar_t *text)
{
  SIZE size={};
  ::GetTextExtentPoint32W(dc,text,::lstrlenW(text),&size);
  return (int)size.cx;
}

static CAgentFolder *Agent(IFolderFolder *folder)
{
  CMyComPtr<IArchiveFolderInternal> internal;
  CAgentFolder *agent=NULL;
  if (folder && folder->QueryInterface(IID_IArchiveFolderInternal,(void **)&internal)==S_OK &&
      internal && internal->GetAgentFolder(&agent)==S_OK) return agent;
  return NULL;
}

static bool Matches(const wchar_t *name,const UStringVector &terms)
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
  const bool shift=::GetKeyState(VK_SHIFT)<0;
  if (::GetKeyState(VK_MENU)<0 || (shift && msg.wParam!=VK_TAB) ||
      ::GetKeyState(VK_LWIN)<0 || ::GetKeyState(VK_RWIN)<0) return false;
  const HWND stops[]={_search.query,_search.type,_search.recursive,_search.locate,_search.close,_listView};
  const unsigned count=Z7_ARRAY_SIZE(stops);
  unsigned pos=0;
  while (pos<count && stops[pos]!=msg.hwnd) ++pos;
  if (pos==count) return false;
  if (edit && _search.composing) return false;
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
  if (msg.wParam==VK_TAB) {
    // The list's existing Tab command switches panes in dual-pane mode.
    if (list && g_App.NumPanels==2) return false;
    if (edit) RefreshSearch();
    ::SendMessageW(*this,Z7_WIN_WM_UPDATEUISTATE,MAKEWPARAM(Z7_WIN_UIS_CLEAR,Z7_WIN_UISF_HIDEFOCUS),0);
    for (unsigned i=0;i<count;++i) {
      pos=(pos+(shift ? count-1 : 1))%count;
      HWND next=stops[pos];
      if (!::IsWindowEnabled(next) || !::IsWindowVisible(next)) continue;
      ::SetFocus(next);
      break;
    }
    return true;
  }
  // The open drop-down owns Enter and Escape until its selection is settled.
  if (msg.hwnd==_search.type && ::SendMessageW(_search.type,CB_GETDROPPEDSTATE,0,0)) return false;
  if (msg.wParam==VK_ESCAPE) {
    CloseSearch(false);
    return true;
  }
  if (!list && msg.wParam==VK_RETURN) {
    if (msg.hwnd==_search.locate || msg.hwnd==_search.close) {
      ::SendMessageW(msg.hwnd,BM_CLICK,0,0);
      return true;
    }
    RefreshSearch();
    SetFocusToList();
    return true;
  }
  return false;
}

// The same archive directory entry can have different list and flat indices.
// The directory and its local slot also identify implicit folders without an arc index.
UInt64 CPanel::SearchItemKey(const CAgentFolder &folder, unsigned index)
{
  if (index==kParentIndex) return (UInt64)-1;
  const CProxyItem item=folder._flatMode ? folder._items[index] : CProxyItem{folder._proxyDirIndex,index};
  return ((UInt64)item.DirIndex<<32) | item.Index;
}

void CPanel::SaveSearchPosition()
{
  HWND list=_listView;
  _search.mode=_listViewMode;
  _search.zoom=_zoom;
  _search.anchorRow=-1;
  const int count=_listView.GetItemCount();
  if (!count) return;
  RECT area={},r={};
  ::GetClientRect(list,&area);
  int first=ListView_GetTopIndex(list);
  if (_listViewMode==2) _search.columnWidth=ListView_GetColumnWidth(list,0);
  if (_listViewMode<2) {
    // GetTopIndex is not defined for icon views. Find the first visible
    // row in display order, just as the thumbnail loader does.
    int low=0,high=count;
    while (low<high) {
      const int mid=low+(high-low)/2;
      if (!_listView.GetItemRect(mid,&r,LVIR_BOUNDS)) return;
      if (r.bottom<=0) low=mid+1;
      else high=mid;
    }
    first=low;
  }
  if (first<0 || first>=count) return;
  // Scrolling does not move keyboard focus. Keep the page being read
  // when the user has scrolled away from the focused item.
  const int focus=_search.position;
  const bool visible=focus>=first && focus<count &&
      _listView.GetItemRect(focus,&r,LVIR_BOUNDS) && r.top>=0 && r.bottom<=area.bottom &&
      (_listViewMode==3 || (r.left>=0 && r.right<=area.right));
  const int row=visible ? focus : first;
  if (!_listView.GetItemRect(row,&_search.anchorRect,LVIR_BOUNDS)) return;
  _search.anchorRow=row;
  _search.anchorItem=GetRealItemIndex(row);
}

void CPanel::RestoreSearchPosition()
{
  int row=_search.anchorRow;
  if (row<0) return;
  HWND list=_listView;
  // The original folder and flat mode have been restored. Its item index
  // (lParam) follows the entry through sorting, even for duplicate paths.
  if (row>=_listView.GetItemCount() || GetRealItemIndex(row)!=_search.anchorItem) {
    LVFINDINFOW find={};
    find.flags=LVFI_PARAM;
    find.lParam=(LPARAM)(int)_search.anchorItem;
    row=(int)::SendMessageW(list,LVM_FINDITEMW,(WPARAM)-1,(LPARAM)&find);
    if (row<0) return;
  }
  if (_listViewMode!=_search.mode || (_listViewMode==0 && _zoom!=_search.zoom)) {
    _listView.EnsureVisible(row,false);
    return;
  }
  if (_listViewMode==2 && _search.columnWidth>0 &&
      ListView_GetColumnWidth(list,0)!=_search.columnWidth) {
    // Changing a scrolled list's column width can leave half a column
    // clipped. Start from the left edge before scrolling in whole columns.
    _listView.EnsureVisible(0,false);
    ListView_SetColumnWidth(list,0,_search.columnWidth);
  }
  RECT now={};
  if (!_listView.GetItemRect(row,&now,LVIR_BOUNDS)) return;
  const int dx=_listViewMode>=2 ? now.left-_search.anchorRect.left : 0;
  const int dy=_listViewMode==2 ? 0 : now.top-_search.anchorRect.top;
  ListView_Scroll(list,dx,dy);
}

void CPanel::OpenSearch()
{
  CAgentFolder *agent=Agent(_folder);
  if (_parentFolders.IsEmpty() || !agent) return;
  if (!_search.query) {
    const int pos=_listView.GetFocusedItem();
    _search.position=pos;
    _search.focused=pos<0 ? (UInt64)-1 : SearchItemKey(*agent,GetRealItemIndex(pos));
    _search.selectFocused=pos>=0 && _listView.IsItemSelected(pos);
    _search.selected.Clear();
    FOR_VECTOR(i,_selectedStatusVector)
      if (_selectedStatusVector[i]) _search.selected.Add(SearchItemKey(*agent,i));
    if (agent->_flatMode && _search.selected.Size()>1) {
      UInt64 *keys=_search.selected.NonConstData();
      std::sort(keys,keys+_search.selected.Size());
    }
    _search.flat=_flatMode;
    SaveSearchPosition();
    WPARAM font=::SendMessageW(_listView,WM_GETFONT,0,0);
    auto add=[&](int id,LPCWSTR cls,DWORD style,LPCWSTR text) {
      HWND w=::CreateWindowExW(id==6440?WS_EX_CLIENTEDGE:0,cls,text,WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,
          0,0,0,0,*this,(HMENU)(INT_PTR)id,GetModuleHandleW(NULL),NULL);
      ::SendMessageW(w,WM_SETFONT,font,FALSE);
      return w;
    };
    _search.query=add(6440,L"EDIT",ES_AUTOHSCROLL,L"");
    _search.type=add(6441,L"COMBOBOX",CBS_DROPDOWNLIST|WS_VSCROLL,L"");
    _search.recursive=add(6442,L"BUTTON",BS_AUTOCHECKBOX|BS_NOTIFY,Tr(L"包含子文件夹",L"Include subfolders"));
    _search.locate=add(6443,L"BUTTON",BS_PUSHBUTTON|BS_NOTIFY,Tr(L"定位原目录",L"Show in folder"));
    _search.close=add(6444,L"BUTTON",BS_PUSHBUTTON|BS_NOTIFY,Tr(L"关闭",L"Close"));
    if (!_search.query || !_search.type || !_search.recursive || !_search.locate || !_search.close ||
        !SetWindowSubclass(_search.query,SearchEditProc,1,(DWORD_PTR)this)) {
      HideSearch();
      return;
    }
    _search.compactTypes=false;
    SetSearchTypes(_search.type,false);
    ::SendMessageW(_search.recursive,BM_SETCHECK,BST_CHECKED,0);
    _search.pending=true;
    RECT r;
    GetClientRect(&r);
    ChangeWindowSize(r.right,r.bottom);
    _flatMode=true;
    ::UpdateWindow(_statusBar);
    RefreshListCtrl();
  }
  ::SetFocus(_search.query);
  ::SendMessageW(_search.query,EM_SETSEL,0,-1);
}

int CPanel::LayoutSearch(int width,int top,int unit)
{
  if (!_search.query) return 0;
  HDC dc=::GetDC(_search.query);
  if (!dc) return 0;
  HGDIOBJ old=::SelectObject(dc,(HFONT)::SendMessageW(_search.query,WM_GETFONT,0,0));
  const int g=MyMax(2,MyMin(width/48,::MulDiv(3,::GetDeviceCaps(dc,LOGPIXELSX),96)));
  const int space=MyMax(1,width-2*g);
  const wchar_t *cue=Tr(L"搜索文件名，例如 *.jpg;*.png",L"Search names, e.g. *.jpg;*.png");
  const wchar_t *recursive=Tr(L"包含子文件夹",L"Include subfolders");
  const wchar_t *locate=Tr(L"定位原目录",L"Show in folder");
  const int edit=TextWidth(dc,cue)+3*g;
  int type=0;
  for (const auto &item:kSearchTypes)
    type=MyMax(type,TextWidth(dc,Tr(item[0],item[1])));
  type+=::GetSystemMetrics(SM_CXVSCROLL)+3*g;
  const int checkMark=::GetSystemMetrics(SM_CXMENUCHECK)+3*g;
  const int check=TextWidth(dc,recursive)+checkMark;
  const int close=TextWidth(dc,Tr(L"关闭",L"Close"))+4*g;
  int show=TextWidth(dc,locate)+4*g;
  if (space<edit) cue=Tr(L"搜索文件名",L"Search names");
  if (space<TextWidth(dc,cue)+3*g) cue=Tr(L"搜索",L"Search");
  if (space<check) recursive=Tr(L"含子目录",L"Subdirs");
  if (space<TextWidth(dc,recursive)+checkMark) recursive=Tr(L"递归",L"Nested");
  if (space<show+g+close) {
    locate=Tr(L"定位",L"Locate");
    show=TextWidth(dc,locate)+4*g;
  }
  ::SelectObject(dc,old);
  ::ReleaseDC(_search.query,dc);

  ::SendMessageW(_search.query,EM_SETCUEBANNER,TRUE,(LPARAM)cue);
  ::SetWindowTextW(_search.recursive,recursive);
  ::SetWindowTextW(_search.locate,locate);
  if (_search.compactTypes!=(space<type)) {
    _search.compactTypes=space<type;
    SetSearchTypes(_search.type,_search.compactTypes);
  }

  // Keep the input wide and wrap the filters and actions as pairs. A
  // drop-down list reports its closed height, independent of popup height.
  RECT box={};
  ::GetWindowRect(_search.type,&box);
  const int combo=(int)(box.bottom-box.top);
  const int h=MyMax(unit+g,combo);
  int x=g,y=top+g;
  auto nextRow=[&]() { x=g; y+=h+g; };
  auto place=[&](HWND w,int size) {
    const bool drop=w==_search.type;
    ::MoveWindow(w,x,y+(drop ? (h-combo)/2 : 0),size,drop ? h*6 : h,TRUE);
    x+=size+g;
  };
  const int filters=type+g+check;
  const int actions=show+g+close;
  const int tools=filters+g+actions;
  // If a full toolbar won't fit, the type box can still share the
  // input row when doing so saves a row without shortening the cue.
  if (space<tools && space>=edit+g+type && space>=check+g+actions) {
    place(_search.query,space-type-g);
    place(_search.type,type);
    nextRow();
    place(_search.recursive,check);
  } else {
    const bool single=space>=edit+g+tools;
    place(_search.query,single ? space-tools-g : space);
    if (!single) nextRow();
    if (space<filters) {
      place(_search.type,space);
      nextRow();
      place(_search.recursive,space);
    } else {
      place(_search.type,type);
      place(_search.recursive,check);
    }
    if (space<tools) nextRow();
  }
  if (space<actions) {
    place(_search.locate,space);
    nextRow();
    place(_search.close,space);
  } else {
    x=width-g-actions;
    place(_search.locate,show);
    place(_search.close,close);
  }
  return y+h+g-top;
}

void CPanel::HideSearch(bool restoring)
{
  if (!restoring) _search.selected.ClearAndFree();
  ::KillTimer(*this,6440);
  _search.pending=_search.composing=false;
  _search.source.Release();
  _search.matches.ClearAndFree();
  _search.terms.ClearAndFree();
  SetStatusParts();
  _flatMode=_search.flat;
  HWND query=_search.query;
  if (query) RemoveWindowSubclass(query,SearchEditProc,1);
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
    if (agent->BindToFolder_Internal(agent->_items[i].DirIndex,&parent)!=S_OK || !parent) return;
    _search.focused=SearchItemKey(*agent,i);
    _search.selected.Clear();
    _search.selected.Add(_search.focused);
  } else {
    state.FocusedItem=_search.position;
    state.SelectFocused=_search.selectFocused;
  }
  HideSearch(true);
  if (locate) {
    SetNewFolder(parent);
    LoadFullPath();
  }
  RefreshListCtrl(state,false,Agent(_folder));
  _search.selected.ClearAndFree();
  if (!locate) RestoreSearchPosition();
  SetFocusToList();
}

bool CPanel::SearchCommand(unsigned code,HWND control)
{
  if (control==_search.query) {
    if (code==EN_CHANGE) QueueSearch(false);
    if (code==EN_SETFOCUS) _panelCallback->PanelWasFocused();
  } else if (control==_search.type) {
    if (code==CBN_SELCHANGE) QueueSearch(true);
    if (code==CBN_SETFOCUS) _panelCallback->PanelWasFocused();
  } else if (code==BN_SETFOCUS && (control==_search.recursive || control==_search.locate || control==_search.close)) {
    _panelCallback->PanelWasFocused();
  } else if (code==BN_CLICKED && (control==_search.close || control==_search.locate))
    CloseSearch(control==_search.locate);
  else if (code==BN_CLICKED && control==_search.recursive) QueueSearch(true);
  else return false;
  return true;
}

const wchar_t *CPanel::SearchNotice() const
{
  if (_search.composing) return Tr(L"正在输入…",L"Composing…");
  if (_search.pending) return Tr(L"正在搜索…",L"Searching…");
  if (!_selectedStatusVector.IsEmpty()) return NULL;
  return _search.emptyFolder ? Tr(L"此文件夹为空",L"This folder is empty")
                             : Tr(L"未找到匹配项",L"No matches found");
}

static UString SearchCounts(unsigned count,unsigned selected)
{
  UString text=Tr(L"匹配 ",L"");
  text.Add_UInt32(count);
  text+=Tr(L" 项",count==1 ? L" match" : L" matches");
  if (selected) {
    text+=Tr(L"，已选 ",L", ");
    text.Add_UInt32(selected);
    text+=Tr(L" 项",L" selected");
  }
  return text;
}

void CPanel::UpdateSearchStatus()
{
  // Use the displayed list, never the partial matches of an unfinished scan.
  const wchar_t *notice=SearchNotice();
  const unsigned count=_selectedStatusVector.Size();
  UString text=notice ? UString(notice) : SearchCounts(count,_search.selectedCount);
  RECT area={};
  ::GetClientRect(_statusBar,&area);
  int first=0;
  ::SendMessageW(_statusBar,SB_GETPARTS,1,(LPARAM)&first);
  if (area.right<first) {
    HDC dc=::GetDC(_statusBar);
    if (dc) {
      HGDIOBJ old=::SelectObject(dc,(HFONT)::SendMessageW(_statusBar,WM_GETFONT,0,0));
      const int available=(int)area.right-8;
      if (TextWidth(dc,text)>available) {
        // The empty list itself still shows the full explanation.
        text.Empty();
        if (_search.pending || _search.composing) text=L"…";
        else {
          if (_search.selectedCount && count) {
            text.Add_UInt32(_search.selectedCount);
            text+=L'/';
          }
          text.Add_UInt32(count);
          if (TextWidth(dc,text)>available && _search.selectedCount) {
            text.Empty();
            text.Add_UInt32(count);
          }
        }
      }
      ::SelectObject(dc,old);
      ::ReleaseDC(_statusBar,dc);
    }
  }
  _statusBar.SetText(0,text);
  if (!count) _listView.InvalidateRect(NULL,true);
}

LRESULT CALLBACK CPanel::SearchEditProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data)
{
  CPanel &panel=*(CPanel *)data;
  if (msg==WM_IME_STARTCOMPOSITION) {
    panel._search.composing=true;
    panel._search.pending=false;
    ::KillTimer(panel,6440);
    panel.UpdateSearchStatus();
  }
  const LRESULT result=DefSubclassProc(w,msg,wp,lp);
  if (msg==WM_IME_ENDCOMPOSITION && panel._search.query==w) {
    panel._search.composing=false;
    panel.QueueSearch(false);
  }
  return result;
}

void CPanel::QueueSearch(bool immediate)
{
  if (_search.composing) return;
  ClearArchiveNotice();
  if (!_search.pending) {
    _search.pending=true;
    UpdateSearchStatus();
  }
  _search.scan=0;
  _search.edited=::GetTickCount();
  _search.due=_search.edited+kSearchDelay;
  if (immediate || !::SetTimer(*this,6440,kSearchDelay,NULL)) RefreshSearch();
}

void CPanel::RefreshSearch(bool timer)
{
  if (!_search.query || !_search.pending || _search.composing) return;
  // KillTimer does not remove a WM_TIMER already in the queue.
  const LONG remaining=(LONG)(_search.due-::GetTickCount());
  if (timer && remaining>0 && ::SetTimer(*this,6440,(UINT)remaining,NULL)) return;
  ::KillTimer(*this,6440);
  CAgentFolder *agent=Agent(_folder);
  CAgentFolder *source=Agent(_search.source);
  if (!agent || !source) {
    _search.pending=false;
    RefreshListCtrl();
    return;
  }
  if (!CollectSearch(*source,timer)) {
    if (::SetTimer(*this,6440,10,NULL)) return;
    CollectSearch(*source,false);
  }

  // Compare the actual archive entries, not just result counts or names.
  // Leave the list, selection, sorting and thumbnail worker intact on a hit.
  bool same=agent->_items.Size()==_search.matches.Size();
  for (unsigned i=0;same && i<_search.matches.Size();++i) {
    const CProxyItem &a=agent->_items[i], &b=source->_items[_search.matches[i]];
    same=a.DirIndex==b.DirIndex && a.Index==b.Index;
  }
  // The native list has to be rebuilt in one pass. Give another keystroke
  // a chance to supersede a very broad result before starting that work.
  const DWORD elapsed=::GetTickCount()-_search.edited;
  if (!same && timer && _search.matches.Size()>=kBroadResultCount && elapsed<kBroadSearchDelay) {
    _search.due=_search.edited+kBroadSearchDelay;
    if (::SetTimer(*this,6440,kBroadSearchDelay-elapsed,NULL)) return;
  }
  _search.pending=false;
  if (same) UpdateSearchStatus();
  else RefreshListCtrl(CSelectedState(),false,NULL,true);
}

bool CPanel::CollectSearch(CAgentFolder &source,bool sliced)
{
  if (!_search.scan) {
    _search.matches.Clear();
    if (!_search.composing) {
      const int len=::GetWindowTextLengthW(_search.query);
      UString text;
      ::GetWindowTextW(_search.query,text.GetBuf((unsigned)len),len+1);
      text.ReleaseBuf_CalcLen((unsigned)len);
      _search.terms.Clear();
      for (unsigned start=0,i=0;i<=text.Len();++i) {
        if (i!=text.Len() && text[i]!=L';' && text[i]!=L'；') continue;
        UString term=text.Mid(start,i-start);
        term.Trim();
        if (!term.IsEmpty()) _search.terms.Add(term);
        start=i+1;
      }
    }
    _search.filter=(int)::SendMessageW(_search.type,CB_GETCURSEL,0,0);
    _search.includeSubfolders=::SendMessageW(_search.recursive,BM_GETCHECK,0,0)==BST_CHECKED;
  }
  IFolderGetItemName &names=source;
  const DWORD start=::GetTickCount();
  while (_search.scan<source._items.Size()) {
    if (sliced && (_search.scan&255)==0 && ::GetTickCount()-start>=8) return false;
    const unsigned i=_search.scan++;
    if (!_search.includeSubfolders && source._items[i].DirIndex!=source._proxyDirIndex) continue;
    const wchar_t *name=NULL;
    unsigned len=0;
    if (!_search.terms.IsEmpty() || _search.filter==1) {
      if (names.GetItemName(i,&name,&len)!=S_OK || !name || !Matches(name,_search.terms)) continue;
    }
    if (_search.filter>0) {
      NWindows::NCOM::CPropVariant prop;
      if (_search.source->GetProperty(i,kpidIsDir,&prop)!=S_OK) continue;
      const bool dir=prop.vt==VT_BOOL && prop.boolVal!=VARIANT_FALSE;
      if (_search.filter==1 ? (dir || !IsPreviewImage(name)) : !dir) continue;
    }
    _search.matches.Add(i);
  }
  return true;
}

HRESULT CPanel::LoadSearchItems(bool prepared)
{
  CAgentFolder *agent=Agent(_folder);
  if (!agent || !agent->_flatMode) return _folder->LoadItems();
  // An ordinary refresh (including opening search and archive changes)
  // invalidates the snapshot. Only a completed query can reuse it.
  if (!prepared) {
    ::KillTimer(*this,6440);
    _search.pending=false;
    _search.source.Release();
    RINOK(agent->BindToFolder_Internal(agent->_proxyDirIndex,&_search.source))
  }
  CAgentFolder *source=Agent(_search.source);
  if (!source) return E_FAIL;
  if (!prepared) {
    source->_flatMode=true;
    source->_loadAltStreams=agent->_loadAltStreams;
    RINOK(_search.source->LoadItems())
    _search.emptyFolder=source->_items.IsEmpty();
    // Size once for Select All, so columns stay still while typing.
    const unsigned total=source->_items.Size();
    const UString longest=SearchCounts(total,total);
    HDC dc=::GetDC(_statusBar);
    if (dc) {
      HGDIOBJ old=::SelectObject(dc,(HFONT)::SendMessageW(_statusBar,WM_GETFONT,0,0));
      SIZE size={};
      ::GetTextExtentPoint32W(dc,longest,(int)longest.Len(),&size);
      ::SelectObject(dc,old);
      ::ReleaseDC(_statusBar,dc);
      SetStatusParts((int)size.cx+::GetSystemMetrics(SM_CXSMICON));
    }
    _search.scan=0;
    CollectSearch(*source,false);
  }
  // RefreshListCtrl has stopped the old thumbnail worker and removed the
  // old rows. Until now their indices still referred to the previous map.
  agent->_items.ClearAndReserve(_search.matches.Size());
  FOR_VECTOR(i,_search.matches)
    agent->_items.AddInReserved(source->_items[_search.matches[i]]);
  agent->_searchResults=true;
  ::EnableWindow(_search.locate,!agent->_items.IsEmpty());
  return S_OK;
}
#pragma warning(pop)
