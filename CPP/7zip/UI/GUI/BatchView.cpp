// NSFW-Zip batch extraction, 2026-12-21
#include "StdAfx.h"
#pragma warning(push,3)
#include <string>
#include <vector>
#include <map>
#include <set>
#include <mutex>
#include <memory>
#include <condition_variable>
#include <deque>
#include <shellapi.h>
#include <shlwapi.h>
#include "../../../Windows/Clipboard.h"
#include "../FileManager/Desktop.h"
#include "../FileManager/ProgressDialog2.h"
#include "../FileManager/PasswordDialog.h"
#include "../Common/VolumeName.h"
#include "BatchView.h"

namespace NBatch {
using namespace std;
using NDesk::Tr;
using NWindows::NSynchronization::CCriticalSectionLock;
enum Status { Waiting, Running, Done, Failed, Skipped, Kept, Merged };
enum { ToggleId=6500, SummaryId, BarId, CurrentId, ListId, RetryId, FolderId, CopyId, FilterId, CountId };
enum { SourceDirId=6510, OutputDirId, SourcePathId, OutputPathId, ReasonId, SelectedId, PasswordId, AssignId };
struct Assignment {
  UString password;
  UInt32 codePage;
  ~Assignment() { password.Wipe_and_Empty(); }
};
struct SamplePoint { UInt64 ms, bytes; };
struct Row {
  wstring path, reason, output;
  bool passwordSkip=false, singleFile=false;
  UInt64 bytes=0;
  Status status=Waiting;
  bool included=true;
};
static bool Retryable(const Row &r) { return r.status==Failed || r.status==Skipped; }
static bool Assignable(const Row &r) { return Retryable(r) || r.status==Waiting; }
static wstring Parent(const wstring &path) {
  const size_t sep=path.rfind(L'\\');
  return sep==wstring::npos ? wstring() : path.substr(0,sep+1);
}
static bool Directory(const wstring &path) {
  if (path.empty()) return false;
  const DWORD attr=GetFileAttributesW(path.c_str());
  return attr!=INVALID_FILE_ATTRIBUTES && (attr&FILE_ATTRIBUTE_DIRECTORY)!=0;
}
static bool Problem(Status status) {
  return status==Failed || status==Skipped || status==Kept;
}
static const wchar_t *SourceFolderLabel() {
  return Tr(L"打开源包所在文件夹",L"Open source folder");
}
static const wchar_t *Label(Status status,bool assigned=false) {
  switch (status) {
    case Running: return Tr(L"解压中",L"Extracting");
    case Done: return Tr(L"完成",L"Done");
    case Failed: return assigned?Tr(L"失败 · 已指定密码",L"Failed · Password set"):Tr(L"失败",L"Failed");
    case Skipped: return assigned?Tr(L"跳过 · 已指定密码",L"Skipped · Password set"):Tr(L"跳过",L"Skipped");
    case Kept: return Tr(L"删除失败",L"Removal failed");
    default: return assigned?Tr(L"等待 · 已指定密码",L"Waiting · Password set"):Tr(L"等待",L"Waiting");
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
  // Secrets never enter a row, a snapshot, or the error clipboard.
  map<unsigned,shared_ptr<Assignment>> assignments;
  condition_variable assigned;
  bool assigning=false;
  UInt32 defaultCP=0;
  void Assign(const vector<unsigned> &ids);
  int active=-1;
  UInt64 start=0;
  bool dirty=true, remove=false;
  DWORD tick=GetTickCount();
  UInt64 elapsed=0;
  unsigned waits=0;
  void Advance() {
    const DWORD now=GetTickCount();
    if (!waits) elapsed+=now-tick;
    tick=now;
  }
  // Caller holds guard. Account for the preceding interval before changing
  // the nested wait count shared by prompts, assignment and manual pause.
  void ChangeWait(bool enter) {
    Advance();
    if (enter) ++waits;
    else if (waits) --waits;
  }
  // UI snapshot
  deque<SamplePoint> samples;
  vector<bool> retryMask;
  bool sounded=false;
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
  vector<unsigned> Selection() const {
    vector<unsigned> ids;
    for (int i=ListView_GetNextItem(list,-1,LVNI_SELECTED);
         i>=0 && i<(int)visible.size();i=ListView_GetNextItem(list,i,LVNI_SELECTED))
      ids.push_back(visible[i]);
    return ids;
  }
  void EnableFolder() const { EnableWindow(folder,ListView_GetSelectedCount(list)==1); }
  bool RetryMask(unsigned command, const vector<unsigned> &ids, vector<bool> &mask) const {
    if (!finished || !canRetry) return false;
    mask.assign(rows.size(),false);
    bool found=false;
    if (command==SelectedId) {
      for (unsigned i:ids) if (Retryable(rows[i])) { mask[i]=true; found=true; }
    } else {
      for (unsigned i=0;i<rows.size();++i)
        if (Retryable(rows[i]) && (command!=PasswordId || rows[i].passwordSkip)) {
          mask[i]=true; found=true;
        }
    }
    return found;
  }
  // Query by original task index, including after the worker has finished.
  // Only the on-screen list and details show assignment presence.
  bool HasAssignment(unsigned i) {
    if (!Assignable(rows[i])) return false;
    lock_guard<mutex> l(guard);
    return assignments.count(i)!=0;
  }
  wstring Describe(const Row &r,bool assigned=false) const {
    wstring text=r.path+L"\r\n"+Label(r.status,assigned);
    if (remove) text+=wstring(L"  ")+Removal(r.status);
    if (!r.output.empty()) text+=wstring(L"\r\n")+Tr(L"目标  ",L"Output  ")+r.output;
    if (!r.reason.empty()) text+=L"\r\n"+r.reason;
    return text;
  }
};
Board::Board():s(new State) {}
Board::~Board() { delete s; }
void GroupContinuations(const UStringVector &paths,CBoolVector &grouped) {
  set<wstring> names;
  grouped.ClearAndReserve(paths.Size());
  FOR_VECTOR(i,paths) {
    bool matched=false;
    for (const auto &leader:NVolume::FirstNames(paths[i].Ptr())) {
      // Index selected paths only, lazily. A neighbour on disk is not a task.
      if (names.empty()) {
        FOR_VECTOR(j,paths) names.insert(NVolume::Lower(paths[j].Ptr()));
      }
      if (names.count(NVolume::Lower(leader))) { matched=true; break; }
    }
    grouped.AddInReserved(matched);
  }
}
bool Board::Init(const UStringVector &paths,bool remove) {
  s->remove=remove;
  s->defaultCP=NDesk::passwordCP;
  CBoolVector grouped;
  GroupContinuations(paths,grouped);
  s->jobs.resize(paths.Size());
  unsigned count=0;
  FOR_VECTOR(i,paths) {
    Row &r=s->jobs[i];
    r.path=paths[i].Ptr();
    if (grouped[i]) r.status=Merged;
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
bool Board::PasswordFor(unsigned i,UString &password,UInt32 &cp) {
  lock_guard<mutex> l(s->guard);
  auto it=s->assignments.find(i);
  if (it==s->assignments.end()) return false;
  password=it->second->password;
  cp=it->second->codePage;
  return true;
}
void Board::ForgetPassword(unsigned i) {
  lock_guard<mutex> l(s->guard);
  s->assignments.erase(i);
}
void Board::Merge(unsigned i) {
  lock_guard<mutex> l(s->guard);
  if (!s->jobs[i].included) return;
  s->jobs[i].status=Merged;
  s->assignments.erase(i);
  s->dirty=true;
}
void Board::Start(unsigned i,UInt64 start,UInt64 size) {
  unique_lock<mutex> l(s->guard);
  // Opening the assignment dialog does not stop the running archive.
  // Exclude only time the worker actually spends waiting here.
  if (s->assigning) {
    s->ChangeWait(true);
    s->assigned.wait(l,[this]{ return !s->assigning; });
    s->ChangeWait(false);
  }
  s->active=(int)i;
  s->start=start;
  s->jobs[i].bytes=size;
  s->jobs[i].status=Running;
  s->dirty=true;
}
void Board::Record(unsigned i,const Task &task,const UString &reason) {
  lock_guard<mutex> l(s->guard);
  Row &r=s->jobs[i];
  r.status=task.skipped?Skipped:!task.ok?Failed:task.retained?Kept:Done;
  if (!Retryable(r)) s->assignments.erase(i);
  r.passwordSkip=task.passwordSkip;
  r.output=task.output.Ptr();
  r.singleFile=task.singleFile;
  while (r.output.size()>3 && r.output.back()==L'\\') r.output.pop_back();
  r.reason=reason.Ptr();
  if (r.passwordSkip)
    r.reason=wstring(Tr(L"已跳过密码输入",L"Password prompt skipped"))+L"\r\n"+r.reason;
  else if (task.skipped && r.reason.empty())
    r.reason=Tr(L"已跳过重名项目",L"Skipped an existing item");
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
    board->Record(index,*this,reason);
  } catch (...) {} // never mask an extraction error during stack unwinding
}
void Board::Wait(bool enter) {
  lock_guard<mutex> l(s->guard);
  s->ChangeWait(enter);
}

// Use active time only. The extraction engine reports compressed input bytes.
// Keep a trailing five-second window, resetting if a password retry rewinds it.
UInt64 Board::Sample(UInt64 completed,UInt64 &speed) {
  lock_guard<mutex> l(s->guard);
  s->Advance();
  speed=0;
  auto &q=s->samples;
  if (completed==(UInt64)-1) { q.clear(); return s->elapsed; }
  if (q.empty()) q.push_back({0,0});
  if (completed<q.back().bytes) {
    q.clear();
    q.push_back({s->elapsed,completed});
  }
  if (!s->waits && s->elapsed!=q.back().ms)
    q.push_back({s->elapsed,completed});
  while (q.size()>2 && q.back().ms-q[1].ms>=5000) q.pop_front();
  const UInt64 span=q.back().ms-q.front().ms;
  if (span>=500) speed=(UInt64)((double)(q.back().bytes-q.front().bytes)*1000.0/(double)span);
  return s->elapsed;
}
void Board::Completed() {
  if (s->sounded) return;
  for (const Row &r:s->jobs) if (r.status==Waiting || r.status==Running) return;
  s->sounded=true;
  if (NDesk::Read(L"BatchSound")) MessageBeep(MB_OK);
}
void Board::PrepareRetry() {
  // The previous worker has joined. Keep original indices for volume lookup
  // and protection against overwriting another selected archive.
  for (unsigned i=0;i<s->jobs.size();++i) {
    Row &r=s->jobs[i];
    r.included=s->retryMask[i] && Retryable(r);
    if (r.included) {
      r.status=Waiting;
      r.reason.clear();
      r.output.clear();
      r.singleFile=r.passwordSkip=false;
    }
  }
  s->retryMask.clear();
  s->tick=GetTickCount();
  s->elapsed=0;
  s->waits=0;
  s->samples.clear();
  s->sounded=false;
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
      Tr(L"仅显示异常任务",L"Show only tasks with issues"));
  SendMessageW(v.filter,BM_SETCHECK,v.problemsOnly?BST_CHECKED:BST_UNCHECKED,0);
  v.countLabel=add(CountId,L"STATIC",SS_RIGHT|SS_CENTERIMAGE|SS_NOPREFIX);
  v.list=add(ListId,WC_LISTVIEWW,LVS_REPORT|LVS_OWNERDATA|LVS_SHOWSELALWAYS|LVS_NOSORTHEADER|WS_BORDER|WS_TABSTOP);
  v.retry=add(RetryId,L"BUTTON",WS_TABSTOP,Tr(L"重试失败和跳过项",L"Retry failed / skipped"));
  v.folder=add(FolderId,L"BUTTON",WS_TABSTOP,SourceFolderLabel());
  v.copy=add(CopyId,L"BUTTON",WS_TABSTOP,Tr(L"复制异常列表",L"Copy issue list"));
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
  // Size for both states up front so assigning or clearing doesn't move columns.
  int statusWidth=u*4;
  for (Status status:{Waiting,Failed,Skipped}) {
    const int text=(int)SendMessageW(v.list,LVM_GETSTRINGWIDTHW,0,(LPARAM)Label(status,true));
    statusWidth=max(statusWidth,text+u/2);
  }
  const int widths[]={w*28/100,statusWidth,u*3,v.remove?u*3:0};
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
  const vector<unsigned> selected=Selection();
  const int focus=ListView_GetNextItem(list,-1,LVNI_FOCUSED);
  const int mark=ListView_GetSelectionMark(list);
  const auto original=[&](int i) { return i>=0 && i<(int)visible.size()?(int)visible[i]:-1; };
  const int oldFocus=original(focus),oldMark=original(mark);
  vector<int> positions;
  int first=-1,newFocus=-1,newMark=-1;
  size_t next=0;
  unsigned total=0;
  vector<unsigned> oldVisible;
  oldVisible.swap(visible);
  visible.reserve(rows.size());
  for (unsigned i=0;i<rows.size();++i) {
    const Row &r=rows[i];
    if (r.status==Merged) continue;
    ++total;
    if (first<0 && Problem(r.status)) first=(int)visible.size();
    if (!problemsOnly || Problem(r.status)) {
      while (next<selected.size() && selected[next]<i) ++next;
      if (next<selected.size() && selected[next]==i) positions.push_back((int)visible.size());
      if (oldFocus==(int)i) newFocus=(int)visible.size();
      if (oldMark==(int)i) newMark=(int)visible.size();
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
      +Tr(L"   失败 ",L"   Failed ")+to_wstring(failed)+Tr(L"   跳过 ",L"   Skipped ")+to_wstring(skipped);
  if (!finished) msg+=wstring(Tr(L"   等待 ",L"   Waiting "))+to_wstring(waiting);
  if (kept) msg+=wstring(Tr(L"   删除失败 ",L"   Removal failed "))+to_wstring(kept);
  SetWindowTextW(summary,msg.c_str());
  EnableWindow(copy,issues);
  EnableWindow(retry,finished && canRetry);
  const wstring shown=visible.empty() && problemsOnly?
      Tr(L"暂无异常任务",L"No tasks with issues"):
      Tr(L"显示 ",L"Showing ")+to_wstring(visible.size())+L" / "+to_wstring(total);
  SetWindowTextW(countLabel,shown.c_str());
  bool reveal=false;
  if (positions.empty() && (finished || problemsOnly) && first>=0) {
    positions.push_back(first);
    reveal=true;
  }
  if (newFocus<0 && !positions.empty()) newFocus=positions.front();
  if (newMark<0) newMark=newFocus;
  ListView_SetItemCountEx(list,(int)visible.size(),LVSICF_NOSCROLL);
  if (oldVisible!=visible || reveal) {
    ListView_SetItemState(list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
    for (int pos:positions) ListView_SetItemState(list,pos,LVIS_SELECTED,LVIS_SELECTED);
    if (newFocus>=0) ListView_SetItemState(list,newFocus,LVIS_FOCUSED,LVIS_FOCUSED);
    ListView_SetSelectionMark(list,newMark);
    if (reveal) ListView_EnsureVisible(list,first,FALSE);
  }
  EnableFolder();
  if (expanded) InvalidateRect(list,NULL,TRUE);
}
void Board::Refresh(CProgressSync &sync) {
  State &v=*s;
  bool changed;
  UInt64 start,size=0,bytes,total;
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
  { CCriticalSectionLock lock(sync._cs); bytes=sync._completedBytes; total=sync._totalBytes; }
  unsigned percent=0;
  if (!path.empty() && size && bytes>start && bytes!=(UInt64)-1)
    percent=bytes-start>=size?100:(unsigned)(100.0*(double)(bytes-start)/(double)size);
  if (v.finished) percent=100;
  SendMessageW(v.bar,PBM_SETPOS,percent,0);
  wstring line;
  if (v.finished) line=v.issues?Tr(L"有未完成的操作，双击查看详情",L"Some operations failed. Double-click for details."):
      Tr(L"全部完成",L"All done");
  else if (!path.empty()) line=wstring(Tr(L"当前包  ",L"Current  "))+
      (size ? to_wstring(percent)+L"%" : L"—")+L"   "+path;
  const bool known=total && total!=(UInt64)-1 && bytes!=(UInt64)-1;
  const unsigned overall=v.finished?100:!known?0:bytes>=total?100:(unsigned)(100.0*(double)bytes/(double)total);
  line=wstring(Tr(L"本轮  ",L"Round  "))+
      (known || v.finished?to_wstring(overall)+L"%":L"—")+L"     "+line;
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
void Board::State::Assign(const vector<unsigned> &ids) {
  // Freeze task starts while the user chooses a password. The active task
  // can still report progress, and no mutex is held across the modal loop.
  CPasswordDialog dialog;
  vector<unsigned> targets;
  {
    lock_guard<mutex> l(guard);
    if (assigning) return;
    for (unsigned i:ids) if (Assignable(jobs[i])) targets.push_back(i);
    if (targets.empty()) return;
    dialog.AssignmentCount=(unsigned)targets.size();
    assigning=true;
  }
  struct Resume {
    State &v;
    CPasswordDialog &dlg;
    ~Resume() {
      dlg.Password.Wipe_and_Empty();
      lock_guard<mutex> l(v.guard);
      v.assigning=false;
      v.assigned.notify_one();
    }
  } resume={*this,dialog};
  dialog.AssignmentCP=defaultCP;
  if (dialog.Create(wnd)!=IDOK) return;
  shared_ptr<Assignment> value;
  if (!dialog.Password.IsEmpty()) {
    value=make_shared<Assignment>();
    value->password=dialog.Password;
    value->codePage=dialog.AssignmentCP;
  }
  {
    lock_guard<mutex> l(guard);
    for (unsigned i:targets) if (Assignable(jobs[i])) {
      if (value) assignments[i]=value;
      else assignments.erase(i);
    }
  }
  InvalidateRect(list,NULL,FALSE);
}
bool Board::ContextMenu(HWND control,LPARAM point) {
  State &v=*s;
  if (control!=v.list || !v.expanded) return false;
  POINT pt={(short)LOWORD(point),(short)HIWORD(point)};
  if (point==-1) {
    int pos=ListView_GetNextItem(v.list,-1,LVNI_FOCUSED);
    if (pos<0) pos=ListView_GetNextItem(v.list,-1,LVNI_SELECTED);
    RECT r={};
    if (pos>=0 && ListView_GetItemRect(v.list,pos,&r,LVIR_BOUNDS)) {
      pt.x=r.left+v.unit; pt.y=r.bottom;
    } else pt.x=pt.y=v.unit;
    ClientToScreen(v.list,&pt);
  } else {
    LVHITTESTINFO hit={};
    hit.pt=pt;
    ScreenToClient(v.list,&hit.pt);
    const int pos=ListView_HitTest(v.list,&hit);
    if (pos>=0 && !ListView_GetItemState(v.list,pos,LVIS_SELECTED)) {
      ListView_SetItemState(v.list,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
      ListView_SetItemState(v.list,pos,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
      ListView_SetSelectionMark(v.list,pos);
    }
  }
  const vector<unsigned> ids=v.Selection();
  const Row *one=ids.size()==1?&v.rows[ids.front()]:NULL;
  bool outputs=!ids.empty(),reasons=!ids.empty(),assignable=false;
  for (unsigned i:ids) {
    if (Assignable(v.rows[i])) assignable=true;
    if (v.rows[i].output.empty()) outputs=false;
    if (v.rows[i].reason.empty()) reasons=false;
  }
  HMENU menu=CreatePopupMenu();
  if (!menu) return true;
  auto add=[&](UINT cmd,LPCWSTR text,bool enabled) {
    AppendMenuW(menu,MF_STRING|(enabled?0:MF_GRAYED),cmd,text);
  };
  add(SourceDirId,SourceFolderLabel(),one && Directory(Parent(one->path)));
  add(OutputDirId,Tr(L"打开解压后的文件夹",L"Open output folder"),
      one && Directory(one->singleFile?Parent(one->output):one->output));
  AppendMenuW(menu,MF_SEPARATOR,0,NULL);
  add(SourcePathId,Tr(L"复制源文件路径",L"Copy source path"),!ids.empty());
  add(OutputPathId,Tr(L"复制目标文件路径",L"Copy output path"),outputs);
  add(ReasonId,Tr(L"复制错误信息",L"Copy error message"),reasons);
  AppendMenuW(menu,MF_SEPARATOR,0,NULL);
  add(AssignId,Tr(L"为选中任务指定密码...",L"Assign password to selected tasks..."),assignable);
  vector<bool> mask;
  add(SelectedId,Tr(L"重试选中的任务",L"Retry selected tasks"),v.RetryMask(SelectedId,ids,mask));
  add(PasswordId,Tr(L"仅重试因密码跳过的任务",L"Retry password skips only"),v.RetryMask(PasswordId,ids,mask));
  // The modal menu pumps messages. Dispatch against the current snapshot, never a stale row pointer.
  const int cmd=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_NONOTIFY|TPM_RIGHTBUTTON,
      pt.x,pt.y,0,v.wnd,NULL);
  DestroyMenu(menu);
  if (cmd==AssignId && IsWindow(v.wnd)) v.Assign(ids);
  else if (cmd && IsWindow(v.wnd)) SendMessageW(v.wnd,WM_COMMAND,cmd,0);
  return true;
}
bool Board::Click(unsigned id) {
  State &v=*s;
  switch (id) {
    case ToggleId: v.Expand(!v.expanded); v.Update(); break;
    case FilterId:
      v.problemsOnly=SendMessageW(v.filter,BM_GETCHECK,0,0)==BST_CHECKED;
      v.Update();
      break;
    case AssignId: v.Assign(v.Selection()); break;
    case RetryId: case SelectedId: case PasswordId:
      Retry=v.RetryMask(id,v.Selection(),v.retryMask);
      break;
    case FolderId: case SourceDirId: case OutputDirId: {
      const vector<unsigned> ids=v.Selection();
      if (ids.size()!=1) break;
      const Row &r=v.rows[ids.front()];
      const wstring dir=id!=OutputDirId ? Parent(r.path) : r.singleFile?Parent(r.output):r.output;
      if (Directory(dir))
        ShellExecuteW(v.wnd,L"open",dir.c_str(),NULL,NULL,SW_SHOWNORMAL);
      break;
    }
    case SourcePathId: case OutputPathId: case ReasonId: {
      UString text;
      for (unsigned i:v.Selection()) {
        const Row &r=v.rows[i];
        const wstring &value=id==ReasonId?r.reason:id==SourcePathId?r.path:r.output;
        if (value.empty()) return true;
        if (!text.IsEmpty()) text+=L"\r\n";
        text+=value.c_str();
      }
      if (!text.IsEmpty()) NWindows::ClipboardSetText(v.wnd,text);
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
  if (h->code==LVN_ITEMCHANGED || h->code==LVN_ODSTATECHANGED) {
    s->EnableFolder();
    return false;
  }
  if (h->code==LVN_GETDISPINFOW) {
    LVITEMW &item=((NMLVDISPINFOW *)h)->item;
    if (!(item.mask&LVIF_TEXT) || item.iItem<0 || item.iItem>=(int)s->visible.size()) return false;
    const unsigned index=s->visible[item.iItem];
    const Row &r=s->rows[index];
    wchar_t bytes[64]={};
    const wchar_t *value=L"";
    switch (item.iSubItem) {
      case 0: value=PathFindFileNameW(r.path.c_str()); break;
      case 1: value=Label(r.status,s->HasAssignment(index)); break;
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
    MessageBoxW(s->wnd,s->Describe(s->rows[i],s->HasAssignment(i)).c_str(),Tr(L"任务详情",L"Task details"),MB_OK);
  return true;
}
}
#pragma warning(pop)
