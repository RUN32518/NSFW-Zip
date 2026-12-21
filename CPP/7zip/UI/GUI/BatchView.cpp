// NSFW-Zip batch extraction, 2026-12-21
#include "StdAfx.h"
#pragma warning(push,3)
#include <string>
#include <vector>
#include <map>
#include <mutex>
#include <shellapi.h>
#include <shlwapi.h>
#include "../../../Windows/Clipboard.h"
#include "../FileManager/Desktop.h"
#include "../FileManager/ProgressDialog2.h"
#include "BatchView.h"

namespace NBatch {
using namespace std;
using NDesk::Tr;
using NWindows::NSynchronization::CCriticalSectionLock;
enum Status { Waiting, Running, Done, Failed, Skipped, Kept, Merged };
enum { ToggleId=6500, SummaryId, BarId, CurrentId, ListId, RetryId, FolderId, CopyId, FilterId, CountId };
struct Row {
  wstring path, reason;
  UInt64 bytes=0;
  Status status=Waiting;
  bool included=true;
};
static bool Problem(Status status) {
  return status==Failed || status==Skipped || status==Kept;
}
static wstring Key(const UString &path) {
  wstring key(path.Ptr());
  if (!key.empty()) CharLowerBuffW(&key[0],(DWORD)key.size());
  return key;
}
static const wchar_t *Label(Status status) {
  switch (status) {
    case Running: return Tr(L"解压中",L"Extracting");
    case Done: return Tr(L"完成",L"Done");
    case Failed: return Tr(L"失败",L"Failed");
    case Skipped: return Tr(L"跳过",L"Skipped");
    case Kept: return Tr(L"删除失败",L"Removal failed");
    default: return Tr(L"等待",L"Waiting");
  }
}
static const wchar_t *Removal(Status status) {
  switch (status) {
    case Kept: return Tr(L"未删完",L"Incomplete");
    case Done: return Tr(L"已删除",L"Removed");
    case Waiting: case Running: return L"—";
    default: return Tr(L"已保留",L"Retained");
  }
}
struct Board::State {
  // Worker data. Never call the window manager while holding this lock.
  mutex guard;
  vector<Row> jobs;
  int active=-1;
  UInt64 start=0;
  bool dirty=true, remove=false;
  // UI snapshot
  vector<Row> rows;
  // Keep the original input index stable across filtering and volume merges.
  vector<unsigned> visible;
  bool problemsOnly=false;
  HWND filter=NULL, countLabel=NULL;
  HWND wnd=NULL, toggle=NULL, summary=NULL, bar=NULL, current=NULL, list=NULL;
  HWND retry=NULL, folder=NULL, copy=NULL;
  int unit=0, extra=0;
  bool expanded=false, finished=false, issues=false, canRetry=false;
  RECT region={};
  void Place();
  void Expand(bool show);
  void Update();
  int Selected() const {
    int pos=ListView_GetNextItem(list,-1,LVNI_SELECTED);
    return pos>=0 && pos<(int)visible.size()?(int)visible[pos]:-1;
  }
  wstring Describe(const Row &r) const {
    wstring text=r.path+L"\r\n"+Label(r.status);
    if (remove) text+=wstring(L"  ")+Removal(r.status);
    if (!r.reason.empty()) text+=L"\r\n"+r.reason;
    return text;
  }
};
Board::Board():s(new State) {}
Board::~Board() { delete s; }
bool Board::Init(const UStringVector &paths,bool remove) {
  s->remove=remove;
  map<wstring,unsigned> names;
  FOR_VECTOR(i,paths) names[Key(paths[i])]=i;
  s->jobs.resize(paths.Size());
  unsigned count=0;
  FOR_VECTOR(i,paths) {
    Row &r=s->jobs[i];
    r.path=paths[i].Ptr();
    const UString leader=Leader(paths[i]);
    if (!leader.IsEmpty() && names.count(Key(leader))) r.status=Merged;
    else ++count;
  }
  return count>1;
}
bool Board::Included(unsigned i,UInt64 *size) {
  lock_guard<mutex> l(s->guard);
  Row &r=s->jobs[i];
  if (size && r.included) { r.bytes=*size; s->dirty=true; }
  return r.included;
}
void Board::Merge(unsigned i) {
  lock_guard<mutex> l(s->guard);
  s->jobs[i].status=Merged;
  s->dirty=true;
}
void Board::Start(unsigned i,UInt64 start,UInt64 size) {
  lock_guard<mutex> l(s->guard);
  s->active=(int)i;
  s->start=start;
  s->jobs[i].bytes=size;
  s->jobs[i].status=Running;
  s->dirty=true;
}
void Board::Record(unsigned i,bool ok,bool skipped,bool retained,const UString &reason) {
  lock_guard<mutex> l(s->guard);
  Row &r=s->jobs[i];
  r.status=skipped?Skipped:!ok?Failed:retained?Kept:Done;
  r.reason=reason.Ptr();
  if (r.status==Failed && r.reason.empty())
    r.reason=Tr(L"解压未完成，请检查冲突或已跳过的文件。",L"Incomplete extraction. Check conflicts or skipped files.");
  s->active=-1;
  s->dirty=true;
}
Task::Task(Board *b,unsigned i,UInt64 start,UInt64 size,CProgressSync &log,const UString &messages):
    board(b),index(i),sync(log),errors(messages),offset(messages.Len()),firstMessage(0) {
  if (!board) return;
  board->Start(i,start,size);
  CCriticalSectionLock lock(sync._cs);
  firstMessage=sync.Messages.Size();
}
Task::~Task() {
  if (!board) return;
  try {
    UString reason=errors.Ptr()+offset;
    {
      CCriticalSectionLock lock(sync._cs);
      for (unsigned i=firstMessage;i<sync.Messages.Size();++i) {
        reason.Add_LF(); reason+=sync.Messages[i];
      }
    }
    reason.Trim();
    board->Record(index,ok,skipped,retained,reason);
  } catch (...) {} // never mask an extraction error during stack unwinding
}
void Board::PrepareRetry() {
  // The previous worker has joined. Keep original indices for volume lookup
  // and protection against overwriting another selected archive.
  for (Row &r:s->jobs) {
    r.included=r.status==Failed || r.status==Skipped;
    if (r.included) { r.status=Waiting; r.reason.clear(); }
  }
  s->visible.clear();
  s->wnd=s->list=NULL;
  s->expanded=s->finished=false;
  s->dirty=true;
  Retry=false;
}
bool Board::HasProblems() const {
  for (const Row &r:s->jobs) if (Problem(r.status)) return true;
  return false;
}
void Board::Attach(HWND parent,HWND anchor,int unit) {
  State &v=*s;
  v.unit=unit;
  v.wnd=parent;
  WPARAM font=(WPARAM)SendMessageW(anchor,WM_GETFONT,0,0);
  auto add=[&](int id,LPCWSTR cls,DWORD style,LPCWSTR text=L"") {
    HWND h=CreateWindowExW(0,cls,text,WS_CHILD|style,0,0,0,0,parent,(HMENU)(INT_PTR)id,
        (HINSTANCE)GetWindowLongPtrW(parent,GWLP_HINSTANCE),NULL);
    SendMessageW(h,WM_SETFONT,font,FALSE);
    return h;
  };
  v.toggle=add(ToggleId,L"BUTTON",WS_VISIBLE|WS_TABSTOP,Tr(L"详细信息 ▼",L"Details ▼"));
  v.summary=add(SummaryId,L"STATIC",WS_VISIBLE|SS_CENTERIMAGE|SS_NOPREFIX);
  v.bar=add(BarId,PROGRESS_CLASSW,WS_VISIBLE|PBS_SMOOTH);
  v.current=add(CurrentId,L"STATIC",WS_VISIBLE|SS_CENTERIMAGE|SS_NOPREFIX|SS_PATHELLIPSIS);
  v.filter=add(FilterId,L"BUTTON",WS_TABSTOP|BS_AUTOCHECKBOX,
      Tr(L"仅显示失败和跳过项",L"Show only failed and skipped tasks"));
  SendMessageW(v.filter,BM_SETCHECK,v.problemsOnly?BST_CHECKED:BST_UNCHECKED,0);
  v.countLabel=add(CountId,L"STATIC",SS_RIGHT|SS_CENTERIMAGE|SS_NOPREFIX);
  v.list=add(ListId,WC_LISTVIEWW,LVS_REPORT|LVS_OWNERDATA|LVS_SHOWSELALWAYS|LVS_SINGLESEL|LVS_NOSORTHEADER|WS_BORDER|WS_TABSTOP);
  v.retry=add(RetryId,L"BUTTON",WS_TABSTOP,Tr(L"重试失败和跳过项",L"Retry failed / skipped"));
  v.folder=add(FolderId,L"BUTTON",WS_TABSTOP,Tr(L"打开所在文件夹",L"Open folder"));
  v.copy=add(CopyId,L"BUTTON",WS_TABSTOP,Tr(L"复制失败列表",L"Copy failures"));
  ListView_SetExtendedListViewStyle(v.list,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
  LPCWSTR titles[]={Tr(L"文件名",L"Archive"),Tr(L"状态",L"Status"),Tr(L"大小",L"Size"),
      Tr(L"源文件",L"Source"),Tr(L"原因",L"Reason")};
  for (int i=0;i<5;++i) {
    LVCOLUMNW c={}; c.mask=LVCF_TEXT; c.pszText=const_cast<LPWSTR>(titles[i]);
    SendMessageW(v.list,LVM_INSERTCOLUMNW,i,(LPARAM)&c);
  }
  RECT r;
  GetWindowRect(anchor,&r);
  MapWindowPoints(NULL,parent,(LPPOINT)&r,2);
  Layout(r.left,r.top,r.right-r.left,r.bottom-r.top);
  if (!v.rows.empty()) v.Expand(true);
}
void Board::Layout(int x,int y,int w,int h) {
  State &v=*s;
  if (!v.wnd || !v.list) return;
  v.region={x,y,x+w,y+h};
  v.Place();
}
void Board::State::Place() {
  State &v=*this;
  const int x=region.left,y=region.top,w=region.right-x,h=region.bottom-y;
  int u=v.unit,g=u/5,b=u*4;
  MoveWindow(v.toggle,x,y,b,u,TRUE);
  MoveWindow(v.summary,x+b+g,y,w-b-g,u,TRUE);
  MoveWindow(v.bar,x,y+u+g,b,u-g,TRUE);
  MoveWindow(v.current,x+b+g,y+u,w-b-g,u,TRUE);
  if (!v.expanded) return;
  MoveWindow(v.filter,x,y+2*u,w*3/5,u,TRUE);
  MoveWindow(v.countLabel,x+w*3/5,y+2*u,w-w*3/5,u,TRUE);
  MoveWindow(v.list,x,y+3*u+g,w,max(u,h-4*u-2*g),TRUE);
  const int widths[]={w*28/100,u*4,u*3,v.remove?u*3:0};
  int left=w-GetSystemMetrics(SM_CXVSCROLL)-4;
  for (int i=0;i<4;++i) { ListView_SetColumnWidth(v.list,i,widths[i]); left-=widths[i]; }
  ListView_SetColumnWidth(v.list,4,max(4*u,left));
  int k=(w-g*2)/3;
  MoveWindow(v.retry,x,y+h-u,k,u,TRUE);
  MoveWindow(v.folder,x+k+g,y+h-u,k,u,TRUE);
  MoveWindow(v.copy,x+2*(k+g),y+h-u,w-2*(k+g),u,TRUE);
}
void Board::State::Expand(bool show) {
  if (expanded==show) return;
  expanded=show;
  SetWindowTextW(toggle,show?Tr(L"收起详细信息 ▲",L"Less ▲"):Tr(L"详细信息 ▼",L"Details ▼"));
  RECT r; GetWindowRect(wnd,&r);
  MONITORINFO mi={}; mi.cbSize=sizeof(mi);
  GetMonitorInfoW(MonitorFromWindow(wnd,MONITOR_DEFAULTTONEAREST),&mi);
  int height=r.bottom-r.top;
  if (show) extra=max(0,min(8*unit,mi.rcWork.bottom-mi.rcWork.top-height));
  height+=show?extra:-extra;
  if (!IsZoomed(wnd))
    SetWindowPos(wnd,NULL,r.left,max(mi.rcWork.top,min(r.top,mi.rcWork.bottom-height)),
        r.right-r.left,height,SWP_NOZORDER|SWP_NOACTIVATE);
  Place();
  for (HWND h:{filter,countLabel,list,retry,folder,copy}) ShowWindow(h,show?SW_SHOWNA:SW_HIDE);
}
void Board::State::Update() {
  unsigned done=0,failed=0,skipped=0,waiting=0,kept=0;
  const int selected=Selected();
  int first=-1, target=-1;
  unsigned total=0;
  visible.clear();
  for (unsigned i=0;i<rows.size();++i) {
    const Row &r=rows[i];
    if (r.status==Merged) continue;
    ++total;
    if (first<0 && Problem(r.status)) first=(int)visible.size();
    if (!problemsOnly || Problem(r.status)) {
      if (selected==(int)i) target=(int)visible.size();
      visible.push_back(i);
    }
    switch (r.status) {
      case Waiting: ++waiting; break;
      case Done: ++done; break;
      case Failed: ++failed; break;
      case Skipped: ++skipped; break;
      case Kept: ++kept; break;
      default: break;
    }
  }
  issues=first>=0;
  canRetry=failed+skipped!=0;
  wstring msg=Tr(L"完成 ",L"Done ")+to_wstring(done+kept)+L"/"+to_wstring(total)
      +Tr(L"   失败 ",L"   Failed ")+to_wstring(failed)+Tr(L"   跳过 ",L"   Skipped ")+to_wstring(skipped)
      +Tr(L"   等待 ",L"   Waiting ")+to_wstring(waiting);
  SetWindowTextW(summary,msg.c_str());
  EnableWindow(copy,issues);
  EnableWindow(retry,finished && canRetry);
  const wstring shown=visible.empty() && problemsOnly?
      Tr(L"暂无失败或跳过项",L"No failed or skipped tasks"):
      Tr(L"显示 ",L"Showing ")+to_wstring(visible.size())+L" / "+to_wstring(total);
  SetWindowTextW(countLabel,shown.c_str());
  ListView_SetItemCountEx(list,(int)visible.size(),LVSICF_NOSCROLL);
  if (target<0 && (finished || problemsOnly)) target=first;
  if (target!=ListView_GetNextItem(list,-1,LVNI_SELECTED)) {
    ListView_SetItemState(list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
    if (target>=0) {
      ListView_SetItemState(list,target,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
      ListView_EnsureVisible(list,target,FALSE);
    }
  }
  EnableWindow(folder,Selected()>=0);
  if (expanded) InvalidateRect(list,NULL,TRUE);
}
void Board::Refresh(CProgressSync &sync) {
  State &v=*s;
  bool changed;
  UInt64 start,size=0,bytes;
  wstring path;
  {
    lock_guard<mutex> l(v.guard);
    changed=v.dirty;
    if (changed) {
      v.rows=v.jobs;
      v.dirty=false;
    }
    start=v.start;
    if (v.active>=0) {
      const Row &r=v.jobs[v.active];
      size=r.bytes; path=r.path;
    }
  }
  if (changed) v.Update();
  { CCriticalSectionLock lock(sync._cs); bytes=sync._completedBytes; }
  unsigned percent=0;
  if (!path.empty() && size && bytes>start && bytes!=(UInt64)-1)
    percent=bytes-start>=size?100:(unsigned)(100.0*(double)(bytes-start)/(double)size);
  if (v.finished) percent=100;
  SendMessageW(v.bar,PBM_SETPOS,percent,0);
  wstring line;
  if (v.finished) line=v.issues?Tr(L"有未完成的操作，双击查看详情",L"Some operations failed. Double-click for details."):
      Tr(L"全部完成",L"All done");
  else if (!path.empty()) line=to_wstring(percent)+L"%   "+path;
  SetWindowTextW(v.current,line.c_str());
}
bool Board::Finish(CProgressSync &sync) {
  State &v=*s;
  // Global errors (e.g. an interrupted worker) still use the standard dialog.
  for (const Row &r:v.jobs) if (r.status==Waiting || r.status==Running) return false;
  v.finished=true;
  Refresh(sync);
  if (!v.issues && sync.ThereIsMessage()) return false;
  if (v.issues) v.Expand(true);
  v.Update();
  return v.expanded;
}
bool Board::Click(unsigned id) {
  State &v=*s;
  switch (id) {
    case ToggleId: v.Expand(!v.expanded); v.Update(); break;
    case FilterId:
      v.problemsOnly=SendMessageW(v.filter,BM_GETCHECK,0,0)==BST_CHECKED;
      v.Update();
      break;
    case RetryId: Retry=v.finished && v.canRetry; break;
    case FolderId: {
      int i=v.Selected();
      if (i>=0 && i<(int)v.rows.size()) {
        const wstring &p=v.rows[i].path;
        const size_t sep=p.rfind(L'\\');
        if (sep!=wstring::npos)
          ShellExecuteW(v.wnd,L"open",p.substr(0,sep+1).c_str(),NULL,NULL,SW_SHOWNORMAL);
      }
      break;
    }
    case CopyId: {
      UString text;
      for (const Row &r:v.rows) if (Problem(r.status)) {
        text+=v.Describe(r).c_str(); text+=L"\r\n\r\n";
      }
      if (!text.IsEmpty()) NWindows::ClipboardSetText(v.wnd,text);
      break;
    }
    default: return false;
  }
  return true;
}
bool Board::Notify(LPNMHDR h) {
  if (!s->list || h->hwndFrom!=s->list) return false;
  if (h->code==LVN_ITEMCHANGED) {
    EnableWindow(s->folder,s->Selected()>=0);
    return false;
  }
  if (h->code==LVN_GETDISPINFOW) {
    LVITEMW &item=((NMLVDISPINFOW *)h)->item;
    if (!(item.mask&LVIF_TEXT) || item.iItem<0 || item.iItem>=(int)s->visible.size()) return false;
    const Row &r=s->rows[s->visible[item.iItem]];
    wchar_t bytes[64]={};
    const wchar_t *value=L"";
    switch (item.iSubItem) {
      case 0: value=PathFindFileNameW(r.path.c_str()); break;
      case 1: value=Label(r.status); break;
      case 2: StrFormatByteSizeW((LONGLONG)r.bytes,bytes,64); value=bytes; break;
      case 3: if (s->remove) value=Removal(r.status); break;
      case 4: value=r.reason.c_str(); break;
    }
    if (item.pszText && item.cchTextMax>0) {
      wcsncpy_s(item.pszText,(size_t)item.cchTextMax,value,_TRUNCATE);
      for (wchar_t *c=item.pszText;*c;++c) if (*c==L'\r' || *c==L'\n') *c=L' ';
    }
    return true;
  }
  if (h->code!=NM_DBLCLK) return false;
  const int pos=((NMITEMACTIVATE *)h)->iItem;
  if (pos<0 || pos>=(int)s->visible.size()) return false;
  const int i=(int)s->visible[pos];
  if (i>=0 && i<(int)s->rows.size())
    MessageBoxW(s->wnd,s->Describe(s->rows[i]).c_str(),Tr(L"任务详情",L"Task details"),MB_OK);
  return true;
}
}
#pragma warning(pop)
