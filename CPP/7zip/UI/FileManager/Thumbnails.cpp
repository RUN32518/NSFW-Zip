// Archive thumbnails and Windows view controls.
#include "StdAfx.h"
#pragma warning(push,3)
#include <algorithm>
#include <atomic>
#include <map>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <deque>
#include <vector>
#include "../Common/Thumbnail.h"
#include <uxtheme.h>
#pragma warning(pop)
#include "../../../Common/AutoPtr.h"
#include "../../../Common/ComTry.h"
#include "../Agent/Agent.h"
#include "../../../Windows/FileDir.h"
#include "../../../Windows/PropVariant.h"
#include "ImagePreview.h"
#include "Desktop.h"

using namespace NWindows;

namespace {
int IconSize() { return GetSystemMetrics(SM_CXSMICON); }

LRESULT CALLBACK ViewProc(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR)
{
  if (msg==WM_MOUSEMOVE) {
    TRACKMOUSEEVENT track={sizeof(track),TME_LEAVE,w,0};
    TrackMouseEvent(&track);
    InvalidateRect(w,NULL,FALSE);
  }
  if (msg==WM_MOUSELEAVE) InvalidateRect(w,NULL,FALSE);
  return DefSubclassProc(w,msg,wp,lp);
}
}

void CPanel::CreateViewButtons()
{
  _tip=::CreateWindowExW(WS_EX_TOPMOST,TOOLTIPS_CLASSW,NULL,WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,
      CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,*this,NULL,NULL,NULL);
  SetWindowTheme(_tip,L"",L"");
  ::SendMessageW(_tip,TTM_SETTIPBKCOLOR,RGB(255,255,255),0);
  ::SendMessageW(_tip,TTM_SETTIPTEXTCOLOR,RGB(0,0,0),0);
  // Use the Windows 10 Explorer view icons from the system shell library.
  HMODULE shell=GetModuleHandleW(L"shell32.dll");
  for (unsigned i=0;i<2;i++) {
    const wchar_t *text=i?NDesk::Tr(L"查看大图标 (Ctrl+Shift+1)",L"Large icons (Ctrl+Shift+1)"):
        NDesk::Tr(L"查看详情 (Ctrl+Shift+4)",L"Details (Ctrl+Shift+4)");
    _viewIcons[i]=(HICON)LoadImageW(shell,MAKEINTRESOURCEW(i?63008:63011),IMAGE_ICON,IconSize(),IconSize(),0);
    if (!_viewIcons[i]) {
      HIMAGELIST list=ImageList_LoadImageW((HINSTANCE)HINST_COMMCTRL,MAKEINTRESOURCEW(IDB_VIEW_SMALL_COLOR),
          16,0,CLR_DEFAULT,IMAGE_BITMAP,LR_CREATEDIBSECTION);
      if (list) {
        _viewIcons[i]=ImageList_GetIcon(list,i?VIEW_LARGEICONS:VIEW_DETAILS,ILD_NORMAL);
        ImageList_Destroy(list);
      }
    }
    HWND w=_views[i]=::CreateWindowExW(0,L"BUTTON",text,WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,
        0,0,0,0,*this,(HMENU)(UINT_PTR)(6382+i),NULL,NULL);
    SetWindowSubclass(w,ViewProc,1,0);
    TOOLINFOW tool={};
    tool.cbSize=sizeof(tool);
    tool.uFlags=TTF_IDISHWND|TTF_SUBCLASS;
    tool.hwnd=*this;
    tool.uId=(UINT_PTR)w;
    tool.lpszText=const_cast<wchar_t *>(text);
    ::SendMessageW(_tip,TTM_ADDTOOLW,0,(LPARAM)&tool);
  }
  _unlock=::CreateWindowExW(0,L"BUTTON",NDesk::Tr(L"解锁缩略图",L"Unlock thumbnails"),
      WS_CHILD|BS_FLAT,0,0,0,0,*this,(HMENU)6384,NULL,NULL);
  ::SendMessageW(_unlock,WM_SETFONT,::SendMessageW(_statusBar,WM_GETFONT,0,0),0);
  ::SetWindowLongPtrW(_statusBar,GWL_STYLE,::GetWindowLongPtrW(_statusBar,GWL_STYLE)|CCS_NORESIZE|CCS_NOPARENTALIGN);
}

void CPanel::LayoutViewButtons(int width,int top,int height)
{
  const int button=height+2;
  int x=width-2*button;
  for (int i=0;i<2;i++) if (_views[i])
    ::SetWindowPos(_views[i],HWND_TOP,x+i*button,top,button,height,SWP_NOACTIVATE);
  if (_unlock && (::GetWindowLongPtrW(_unlock,GWL_STYLE)&WS_VISIBLE)) {
    const int w=8*IconSize();
    x-=w;
    ::MoveWindow(_unlock,x,top,w,height,TRUE);
  }
  _statusBar.Move(0,top,x>0?x:0,height);
}

bool CPanel::DrawViewButton(const DRAWITEMSTRUCT &item)
{
  if (!item.hwndItem || (item.hwndItem!=_views[0] && item.hwndItem!=_views[1])) return false;
  const int i=item.hwndItem==_views[1]?1:0;
  RECT r=item.rcItem;
  POINT cursor={};
  GetCursorPos(&cursor);
  const bool hot=WindowFromPoint(cursor)==item.hwndItem;
  const bool selected=GetListViewMode()==(i?0u:3u);
  HBRUSH fill=(HBRUSH)GetStockObject(DC_BRUSH);
  SetDCBrushColor(item.hDC,hot?RGB(204,232,255):selected?RGB(218,239,255):GetSysColor(COLOR_3DFACE));
  FillRect(item.hDC,&r,fill);
  if (selected || hot) {
    SetDCBrushColor(item.hDC,RGB(153,209,255));
    FrameRect(item.hDC,&r,fill);
  }
  const int size=IconSize();
  if (_viewIcons[i]) DrawIconEx(item.hDC,(r.right-size)/2,(r.bottom-size)/2,_viewIcons[i],size,size,0,NULL,DI_NORMAL);
  else ::DrawTextW(item.hDC,i?L"▣":L"☷",1,&r,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
  return true;
}

namespace {
// Only one entry is expanded at a time. Never write decrypted bytes to disk.
const unsigned kDefaultSlots=512;
const int kSizes[]={16,32,64,128,256};
const UINT kRefresh=6381;
const DWORD kRetainMs=30000;

using NThumbnail::Bytes;
using NThumbnail::Decode;
using NThumbnail::DecodeIssue;
using NThumbnail::kMaxBytes;

enum class ThumbStatus : Byte {
  Pending, Skip, Loading, Locked, FileLimit, Dimensions, Unsupported, Failed, Ready
};

struct Job {
  UInt32 real;
  unsigned index;
  Bytes pixels;
  ThumbStatus status=ThumbStatus::Failed;
};

// The decoder publishes each verified image as soon as it is available.
// Only the UI thread touches the list view and its image list.
struct Pipeline {
  std::mutex mutex;
  std::condition_variable wake;
  std::vector<Job> next;
  std::deque<Job> ready;
  std::atomic<bool> cancel{false},stop{false};
  bool busy=false;
  unsigned readyLimit=16;
  void Publish(Job &job) {
    std::unique_lock<std::mutex> guard(mutex);
    wake.wait(guard,[this]{return cancel || ready.size()<readyLimit;});
    if (!cancel) ready.push_back(std::move(job));
  }
};

class Buffer Z7_final: public ISequentialOutStream, public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_1(ISequentialOutStream)
  Z7_IFACE_COM7_IMP(ISequentialOutStream)
public:
  Bytes data;
  std::atomic<bool> *cancel;
};
Z7_COM7F_IMF(Buffer::Write(const void *src,UInt32 size,UInt32 *done))
{
  COM_TRY_BEGIN
  if (done) *done=0;
  if (*cancel || size>kMaxBytes-data.size()) return E_ABORT;
  if (size) data.insert(data.end(),(const Byte *)src,(const Byte *)src+size);
  if (done) *done=size;
  return S_OK;
  COM_TRY_END
}

class Reader Z7_final: public IArchiveExtractCallback, public IArchiveOpenCallback,
    public ICryptoGetTextPassword, public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_3(IArchiveExtractCallback,IArchiveOpenCallback,ICryptoGetTextPassword)
  Z7_IFACE_COM7_IMP(IProgress)
  Z7_IFACE_COM7_IMP(IArchiveOpenCallback)
  Z7_IFACE_COM7_IMP(IArchiveExtractCallback)
  Z7_IFACE_COM7_IMP(ICryptoGetTextPassword)
public:
  const UString *password;
  std::atomic<bool> *cancel;
  int side;
  Pipeline *pipe;
  std::map<UInt32,Job *> jobs;
  Job *current=NULL;
  CMyComPtr<ISequentialOutStream> output;
  Buffer *buffer=NULL;
  CMyComPtr<IWICImagingFactory> factory;
  HRESULT Check() const {return *cancel?E_ABORT:S_OK;}
};
Z7_COM7F_IMF(Reader::SetTotal(UInt64)) {return Check();}
Z7_COM7F_IMF(Reader::SetCompleted(const UInt64 *)) {return Check();}
Z7_COM7F_IMF(Reader::SetTotal(const UInt64 *,const UInt64 *)) {return Check();}
Z7_COM7F_IMF(Reader::SetCompleted(const UInt64 *,const UInt64 *)) {return Check();}
Z7_COM7F_IMF(Reader::PrepareOperation(Int32)) {return Check();}
Z7_COM7F_IMF(Reader::CryptoGetTextPassword(BSTR *out))
{
  if (!password || *cancel) return E_ABORT;
  return StringToBstr(*password,out);
}
Z7_COM7F_IMF(Reader::GetStream(UInt32 i,ISequentialOutStream **stream,Int32 mode))
{
  COM_TRY_BEGIN
  *stream=NULL;
  output.Release();
  current=NULL;
  RINOK(Check())
  if (mode!=NArchive::NExtract::NAskMode::kExtract) return S_OK;
  auto it=jobs.find(i);
  if (it==jobs.end()) return S_OK;
  current=it->second;
  buffer=new Buffer;
  buffer->cancel=cancel;
  output=buffer;
  *stream=output;
  (*stream)->AddRef();
  return S_OK;
  COM_TRY_END
}
Z7_COM7F_IMF(Reader::SetOperationResult(Int32 result))
{
  COM_TRY_BEGIN
  RINOK(Check())
  if (current && result==NArchive::NExtract::NOperationResult::kOK) {
    DecodeIssue issue;
    if (Decode(factory,buffer->data,side,current->pixels,&issue))
      current->status=ThumbStatus::Ready;
    else if (issue==DecodeIssue::Unsupported) current->status=ThumbStatus::Unsupported;
    else if (issue==DecodeIssue::Dimensions) current->status=ThumbStatus::Dimensions;
    pipe->Publish(*current);
  }
  current=NULL;
  output.Release();
  return Check();
  COM_TRY_END
}
}

struct CThumbnailState {
  struct Entry {
    int original=0;
    int slot=-1;
    ThumbStatus status=ThumbStatus::Pending;
    UInt64 age=0;
  };
  std::vector<Entry> items;
  std::map<int,int> icons;
  std::vector<unsigned> cached;
  Pipeline pipe;
  bool attached=false, settled=false, solid=false;
  DWORD hiddenAt=0;
  int first=-1,last=-1,step=0;
  unsigned capacity=0, normalCapacity=0, pixelLimit=0;
  std::vector<unsigned> running;
  UInt64 clock=0;
  unsigned locked=kParentIndex;
  CMyComPtr<IArchiveFolderInternal> internal;
  CAgentFolder *folder=NULL;
  UString path,password;
  UINT names=0,passwords=0;
  bool unlocked=false;
  int side=0;
  HIMAGELIST system=NULL,list=NULL;
  DWORD spacing=0;
  std::thread thread;
  void Interrupt(bool quit) {
    {
      std::lock_guard<std::mutex> guard(pipe.mutex);
      if (quit) pipe.stop=true;
      pipe.cancel=true;
      pipe.next.clear();
      pipe.ready.clear();
    }
    pipe.wake.notify_all();
    for (unsigned index:running)
      if (items[index].slot<0) items[index].status=ThumbStatus::Pending;
    running.clear();
  }

  ~CThumbnailState() {
    Interrupt(true);
    if (thread.joinable()) thread.join();
    if (list) ImageList_Destroy(list);
    password.Wipe_and_Empty();
  }

  // Reopen a separate archive on the worker. The panel's own seek position
  // and extraction callbacks remain exclusive to interactive operations.
  void ReadLoop() {
    NDesk::SetThumbnailCodePages(names,passwords);
    Reader *cb=new Reader;
    CMyComPtr<IArchiveExtractCallback> callback=cb;
    cb->cancel=&pipe.stop;
    cb->pipe=&pipe;
    cb->password=unlocked?&password:NULL;
    cb->side=side;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,
        IID_IWICImagingFactory,(void **)&cb->factory))) return;
    CAgent *agent=new CAgent;
    CMyComPtr<IInFolderArchive> owner=agent;
    // Supply the same volume resolver as the main panel, with no interactive UI.
    FString prefix,leaf;
    if (!NFile::NDir::GetFullPathAndSplit(us2fs(path),prefix,leaf)) return;
    COpenCallbackImp *volumes=new COpenCallbackImp;
    CMyComPtr<IArchiveOpenCallback> open=volumes;
    if (volumes->Init2(prefix,leaf)!=S_OK) return;
    volumes->ReOpenCallback=cb;
    const HRESULT hr=owner->Open(NULL,path,L"",NULL,open);
    volumes->ReOpenCallback=NULL;
    if (hr!=S_OK || pipe.stop) return;
    cb->cancel=&pipe.cancel;
    IInArchive *arc=agent->GetArchive();
    UInt32 count=0;
    if (!arc || arc->GetNumberOfItems(&count)!=S_OK) return;
    for (;;) {
      std::vector<Job> batch;
      {
        std::unique_lock<std::mutex> guard(pipe.mutex);
        pipe.busy=false;
        pipe.wake.wait(guard,[this]{return pipe.stop || !pipe.next.empty();});
        if (pipe.stop) return;
        pipe.busy=true;
        pipe.cancel=false;
        batch.swap(pipe.next);
      }
      cb->jobs.clear();
      for (auto &job : batch) {
        if (pipe.cancel) break;
        if (job.real>=count) continue;
        UInt64 size=0;
        bool defined=false;
        if (agent->GetArc().GetItem_Size(job.real,size,defined)!=S_OK || !defined || !size) continue;
        if (size>kMaxBytes) {
          job.status=ThumbStatus::FileLimit;
          pipe.Publish(job);
          continue;
        }
        cb->jobs[job.real]=&job;
      }
      // One sorted Extract call lets solid archives share decompression work.
      std::vector<UInt32> ids;
      for (auto &pair : cb->jobs) ids.push_back(pair.first);
      if (!ids.empty() && !pipe.cancel) arc->Extract(ids.data(),(UInt32)ids.size(),0,callback);
      cb->current=NULL;
      cb->output.Release();
    }
  }

  void Submit(std::vector<Job> &jobs) {
    if (jobs.empty() || pipe.stop) return;
    for (auto &job:jobs) running.push_back(job.index);
    {
      std::lock_guard<std::mutex> guard(pipe.mutex);
      pipe.next.swap(jobs);
    }
    if (!thread.joinable()) {
      try {
        thread=std::thread([this] {
          const HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
          if (SUCCEEDED(hr)) {
            try { ReadLoop(); } catch (...) {}
            CoUninitialize();
          }
          pipe.stop=true;
        });
      } catch (...) { pipe.stop=true; }
    }
    pipe.wake.notify_all();
  }

  void Put(Job &job) {
    Entry &entry=items[job.index];
    if (job.status!=ThumbStatus::Ready) {
      entry.status=job.status;
      return;
    }
    entry.status=ThumbStatus::Failed;
    if (job.pixels.empty()) return;
    BITMAPINFO bi={};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=side;
    bi.bmiHeader.biHeight=-side;
    bi.bmiHeader.biPlanes=1;
    bi.bmiHeader.biBitCount=32;
    void *bits=NULL;
    HBITMAP bmp=CreateDIBSection(NULL,&bi,DIB_RGB_COLORS,&bits,NULL,0);
    if (!bmp) return;
    memcpy(bits,job.pixels.data(),job.pixels.size());
    if (cached.size()<capacity) {
      entry.slot=ImageList_Add(list,bmp,NULL);
      if (entry.slot>=0) cached.push_back(job.index);
    } else {
      auto old=std::min_element(cached.begin(),cached.end(),[this](unsigned a,unsigned b){
        return items[a].age<items[b].age;
      });
      Entry &previous=items[*old];
      if (ImageList_Replace(list,previous.slot,bmp,NULL)) {
        entry.slot=previous.slot;
        previous.slot=-1;
        previous.status=ThumbStatus::Pending;
        *old=job.index;
      }
    }
    if (entry.slot>=0) entry.status=ThumbStatus::Ready;
    DeleteObject(bmp);
  }
};

bool CPanel::ZoomIcons(int delta)
{
  if (!_folder) return false;
  if (!_zoom) _zoom=NDesk::Read(L"ThumbnailSize",64);
  _wheelDelta+=delta;
  int steps=_wheelDelta/WHEEL_DELTA;
  _wheelDelta%=WHEEL_DELTA;
  if (!steps) return true;
  int level=0;
  while (level<4 && (unsigned)kSizes[level]<_zoom) ++level;
  level=(std::max)(0,(std::min)(4,level+steps));
  const unsigned size=(unsigned)kSizes[level];
  if (_zoom!=size || _listViewMode!=0) {
    const int focus=_listView.GetFocusedItem();
    StopThumbnails();
    _zoom=size;
    NDesk::Save(L"ThumbnailSize",size);
    SetListViewMode(0);
    if (focus>=0) _listView.EnsureVisible(focus,false);
  }
  return true;
}

void CPanel::StopThumbnails(bool retain)
{
  CThumbnailState *s=_thumbs;
  if (!s) return;
  if (!s->attached && retain) return;
  s->Interrupt(!retain);
  if (s->attached && ::IsWindow(_listView)) {
    _listView.SetRedraw(false);
    CDisableNotify freeze(*this);
    _listView.SetExtendedListViewStyle(LVS_EX_INFOTIP,0);
    _listView.SetImageList(s->system,LVSIL_NORMAL);
    ListView_SetIconSpacing((HWND)_listView,LOWORD(s->spacing),HIWORD(s->spacing));
    const int count=ListView_GetItemCount((HWND)_listView);
    for (int i=0;i<count;i++) {
      unsigned key=GetRealItemIndex(i);
      if (key==kParentIndex) key=(unsigned)s->items.size()-1;
      if (key>=s->items.size()) continue;
      LVITEMW item={};
      item.mask=LVIF_IMAGE;
      item.iItem=i;
      item.iImage=s->items[key].original;
      ListView_SetItem((HWND)_listView,&item);
    }
    _listView.SetRedraw(true);
  }
  s->attached=false;
  if (retain) {
    s->hiddenAt=GetTickCount();
    ::SetTimer(*this,kRefresh,kRetainMs,NULL);
  } else {
    ::KillTimer(*this,kRefresh);
    _thumbs=NULL;
    delete s;
  }
  if (_unlock && (::GetWindowLongPtrW(_unlock,GWL_STYLE)&WS_VISIBLE)) {
    ::ShowWindow(_unlock,SW_HIDE);
    RECT r={};
    ::GetClientRect(*this,&r);
    ChangeWindowSize(r.right,r.bottom);
  }
}

bool CPanel::SetThumbnailCallback(LVITEMW &item)
{
  // lParam follows the entry through sorting. The parent row uses the
  // extra slot at the end, even when the parent link is hidden.
  unsigned key=(unsigned)item.lParam;
  if (key==kParentIndex) key=(unsigned)_thumbs->items.size()-1;
  if (key>=_thumbs->items.size()) return false;
  _thumbs->items[key].original=item.iImage;
  item.iImage=I_IMAGECALLBACK;
  return true;
}

void CPanel::StartThumbnails(int pendingRows)
{
  if (_listViewMode!=0 || !_folder || (_thumbs && _thumbs->attached)) return;
  const int existing=ListView_GetItemCount((HWND)_listView);
  const int count=pendingRows ? pendingRows : existing;
  if (count<=0) return;
  if (!_zoom) _zoom=NDesk::Read(L"ThumbnailSize",64);
  if (_zoom!=16 && _zoom!=32 && _zoom!=64 && _zoom!=128 && _zoom!=256) _zoom=64;
  if (!_thumbs) {
    CMyUniquePtr<CThumbnailState> holder(new CThumbnailState);
    CThumbnailState &fresh=*holder.get();
    if (!_parentFolders.IsEmpty()) {
      const CFolderLink &link=_parentFolders.Back();
      if (!link.IsVirtual && !link.FilePath.IsEmpty() &&
          _folder->QueryInterface(IID_IArchiveFolderInternal,(void **)&fresh.internal)==S_OK &&
          fresh.internal && fresh.internal->GetAgentFolder(&fresh.folder)==S_OK && fresh.folder) {
        IInArchive *arc=fresh.folder->_agentSpec->GetArchive();
        NCOM::CPropVariant solid;
        fresh.solid=arc && arc->GetArchiveProperty(kpidSolid,&solid)==S_OK &&
            solid.vt==VT_BOOL && solid.boolVal!=VARIANT_FALSE;
        fresh.path=fs2us(link.FilePath);
        fresh.unlocked=link.UsePassword;
        if (fresh.unlocked) fresh.password=link.Password;
        fresh.names=link.Encoding;
        fresh.passwords=link.PasswordCP;
      }
    }
    fresh.items.resize((size_t)count+1);
    fresh.side=MulDiv((int)_zoom,IconSize(),16);
    const unsigned slots=_zoom<=32?4096u:kDefaultSlots;
    fresh.pixelLimit=(80u<<20)/(4*fresh.side*fresh.side);
    fresh.normalCapacity=fresh.capacity=(std::min)(slots,fresh.pixelLimit);
    // Allow the preceding page to pass through the worker without waiting
    // for multiple UI timer ticks. Bound extra queued pixels to 4 MiB.
    if (fresh.solid)
      fresh.pipe.readyLimit=(std::max)(16u,(std::min)(64u,(4u<<20)/(4*fresh.side*fresh.side)));
    fresh.list=ImageList_Create(fresh.side,fresh.side,ILC_COLOR32,8,8);
    if (!fresh.list) return;
    _thumbs=holder.release();
  }
  CThumbnailState &s=*_thumbs;
  s.attached=true;
  s.first=s.last=-1;
  s.step=s.side+3*IconSize();
  if (!pendingRows) _listView.SetRedraw(false);
  for (int i=0;i<existing;i++) {
    LVITEMW item={};
    item.mask=LVIF_IMAGE|LVIF_PARAM;
    item.iItem=i;
    if (!ListView_GetItem((HWND)_listView,&item)) continue;
    if (!SetThumbnailCallback(item)) continue;
    item.mask=LVIF_IMAGE;
    ListView_SetItem((HWND)_listView,&item);
  }
  s.system=ListView_GetImageList((HWND)_listView,LVSIL_NORMAL);
  CDisableNotify freeze(*this);
  if (!_parentFolders.IsEmpty()) _listView.SetExtendedListViewStyle(LVS_EX_INFOTIP,LVS_EX_INFOTIP);
  _listView.SetImageList(s.list,LVSIL_NORMAL);
  const int cell=(std::max)(5*IconSize(),s.side+2*IconSize());
  s.spacing=(DWORD)ListView_SetIconSpacing((HWND)_listView,cell,s.step);
  if (s.folder) ::SetTimer(*this,kRefresh,40,NULL);
  else ::KillTimer(*this,kRefresh);
  // RefreshListCtrl sorts and lays out pending rows at the final spacing.
  if (pendingRows) return;
  ListView_Arrange((HWND)_listView,LVA_DEFAULT);
  _listView.SetRedraw(true);
  _listView.InvalidateRect(NULL,true);
}

int CPanel::ThumbnailIcon(unsigned index)
{
  CThumbnailState &s=*_thumbs;
  unsigned key=index==kParentIndex?(unsigned)s.items.size()-1:index;
  if (key>=s.items.size()) return 0;
  auto &entry=s.items[key];
  entry.age=++s.clock;
  if (entry.slot>=0) return entry.slot;
  if (entry.status==ThumbStatus::Pending && index!=kParentIndex) s.settled=false;
  auto it=s.icons.find(entry.original);
  if (it!=s.icons.end()) return it->second;
  HICON icon=ImageList_GetIcon(s.system,entry.original,ILD_TRANSPARENT);
  if (!icon) return 0;
  int slot=ImageList_AddIcon(s.list,icon);
  ::DestroyIcon(icon);
  s.icons[entry.original]=slot;
  return slot;
}

void CPanel::ThumbnailTip(NMLVGETINFOTIPW &tip)
{
  CThumbnailState *s=_thumbs;
  if (!s || !s->attached || _listViewMode!=0 || _parentFolders.IsEmpty() ||
      !tip.pszText || tip.cchTextMax<=1 || tip.iItem<0 || tip.iSubItem!=0) return;
  LPARAM key;
  if (!_listView.GetItemParam((unsigned)tip.iItem,key)) return;
  const unsigned index=(unsigned)key;
  if (index==kParentIndex || index>=s->items.size()-1) return;
  ThumbStatus status=s->items[index].status;
  if (status==ThumbStatus::Pending) {
    if (!IsPreviewImage(GetItemName(index)) || IsItem_Folder(index)) return;
    if (!s->folder) status=ThumbStatus::Failed;
  }
  if (s->pipe.stop && (status==ThumbStatus::Pending || status==ThumbStatus::Loading))
    status=ThumbStatus::Failed;
  using NDesk::Tr;
  const wchar_t *text;
  switch (status) {
    case ThumbStatus::Pending: text=Tr(L"缩略图等待加载",L"Thumbnail queued"); break;
    case ThumbStatus::Loading: text=Tr(L"正在加载缩略图…",L"Loading thumbnail..."); break;
    case ThumbStatus::Locked:
      text=Tr(L"图片已加密，请点击「解锁缩略图」",L"Encrypted image. Click Unlock thumbnails."); break;
    case ThumbStatus::FileLimit:
      text=Tr(L"文件超过 32 MiB，无法显示缩略图",L"No thumbnail. The file exceeds 32 MiB."); break;
    case ThumbStatus::Dimensions:
      text=Tr(L"图片尺寸或像素总数超出缩略图限制",L"Image dimensions exceed the thumbnail limit."); break;
    case ThumbStatus::Unsupported:
      text=Tr(L"无法识别图片格式，系统可能不支持该格式或文件已损坏",
          L"Unrecognized image. The format may be unsupported or the file damaged."); break;
    case ThumbStatus::Failed:
      text=s->folder ? Tr(L"缩略图加载失败",L"Failed to load thumbnail.")
                     : Tr(L"此压缩包无法提供缩略图",L"Thumbnails are unavailable for this archive."); break;
    case ThumbStatus::Skip:
    case ThumbStatus::Ready:
    default: return;
  }
  // Preserve the list view's existing text for a truncated file name.
  UString message=tip.pszText;
  if (!message.IsEmpty()) message+=L"\r\n";
  message+=text;
  lstrcpynW(tip.pszText,message,tip.cchTextMax);
}

void CPanel::UpdateThumbnails()
{
  CThumbnailState *s=_thumbs;
  if (!s || !_processNotify) return;
  if (!s->attached) {
    if ((DWORD)(GetTickCount()-s->hiddenAt)>=kRetainMs) StopThumbnails();
    return;
  }
  if (!s->folder || s->pipe.stop) return;
  HWND list=_listView;
  RECT area={};
  ::GetClientRect(list,&area);
  if (!area.bottom || !area.right || !::IsWindowVisible(list)) return;
  const int count=ListView_GetItemCount(list);
  // LVA_DEFAULT arranges rows in display order. Locate the current page
  // without walking thousands of off-screen items on every scroll event.
  auto at=[list,count](int y) {
    int lo=0,hi=count;
    while (lo<hi) {
      const int mid=lo+(hi-lo)/2;
      RECT r={};
      if (!ListView_GetItemRect(list,mid,&r,LVIR_BOUNDS)) break;
      if (r.bottom<=y) lo=mid+1;
      else hi=mid;
    }
    return lo;
  };
  const int first=at(0);
  const int last=at(area.bottom+s->step-1);
  if (first==s->first && last==s->last && s->settled) return;
  s->settled=false;
  if (s->first>=0 && (last<=s->first || first>=s->last)) s->Interrupt(false);
  s->first=first;
  s->last=last;

  std::deque<Job> ready;
  bool idle;
  {
    std::lock_guard<std::mutex> guard(s->pipe.mutex);
    ready.swap(s->pipe.ready);
    idle=!s->pipe.busy && s->pipe.next.empty();
  }
  if (!ready.empty()) {
    s->pipe.wake.notify_all();
    for (auto &job:ready) s->Put(job);
    if (last>first) ListView_RedrawItems(list,first,last-1);
  }
  if (!idle || last<=first) return;
  // Some entries never reach SetOperationResult (empty files, read errors,
  // aborted solid blocks). Only a completed, non-interrupted batch can fail them.
  for (unsigned index:s->running)
    if (s->items[index].status==ThumbStatus::Loading) s->items[index].status=ThumbStatus::Failed;
  s->running.clear();
  std::vector<Job> jobs;
  const int page=last-first;
  unsigned visibleSlots=0;
  UInt32 low=0,high=0;
  bool combine=false;
  auto request=[&](int row,bool visible) {
    const unsigned index=GetRealItemIndex(row);
    if (index==kParentIndex || index>=s->items.size()-1) return;
    auto &entry=s->items[index];
    if (visible) {
      entry.age=++s->clock;
      if (entry.slot>=0) ++visibleSlots;
    }
    if (entry.status!=ThumbStatus::Pending) return;
    if (!IsPreviewImage(GetItemName(index)) || IsItem_Folder(index)) {
      entry.status=ThumbStatus::Skip;
      return;
    }
    const int real=s->folder->GetRealIndex(index);
    if (combine && (high-low>(UInt32)page*2 ||
        (Int64)real+page<low || (Int64)real>(Int64)high+page)) return;
    entry.status=ThumbStatus::Failed;
    bool encrypted=false;
    if (real<0 || Archive_GetItemBoolProp(s->folder->_agentSpec->GetArchive(),
        (UInt32)real,kpidEncrypted,encrypted)!=S_OK) return;
    if (encrypted && !s->unlocked) {
      s->locked=index;
      entry.status=ThumbStatus::Locked;
    }
    else {
      entry.status=ThumbStatus::Loading;
      jobs.push_back(Job{(UInt32)real,index,{}});
      if (visible) ++visibleSlots;
    }
  };
  // Count resident and newly requested images, not list positions. A dense
  // page may borrow extra slots within the pixel budget, but read-ahead may not.
  for (int row=first;row<last && visibleSlots<s->pixelLimit;row++) request(row,true);
  s->capacity=(std::max)(s->normalCapacity,visibleSlots);
  // A separate read-ahead request replays the solid block from the start.
  // Include nearby indices in the same sorted extraction. Distant rows
  // (e.g. sorted by size) still wait for the visible page.
  if ((jobs.empty() || s->solid) && s->normalCapacity>(unsigned)page) {
    if (!jobs.empty()) {
      combine=true;
      low=high=jobs.front().real;
      for (const auto &job:jobs) {
        low=(std::min)(low,job.real);
        high=(std::max)(high,job.real);
      }
    }
    unsigned remaining=s->normalCapacity-(unsigned)page;
    for (int i=0;i<page && remaining;i++) {
      if (last+i<count) { request(last+i,false); --remaining; }
      if (remaining && first>i) { request(first-i-1,false); --remaining; }
    }
  }
  if (s->locked!=kParentIndex && !(::GetWindowLongPtrW(_unlock,GWL_STYLE)&WS_VISIBLE)) {
    ::ShowWindow(_unlock,SW_SHOWNOACTIVATE);
    RECT r={};
    ::GetClientRect(*this,&r);
    ChangeWindowSize(r.right,r.bottom);
  }
  s->settled=jobs.empty();
  s->Submit(jobs);
}

void CPanel::UnlockThumbnails()
{
  if (!_thumbs || _thumbs->locked==kParentIndex || _parentFolders.IsEmpty()) return;
  CCopyToOptions options;
  options.testMode=true;
  options.thumbnailUnlock=true;
  options.showErrorMessages=true;
  CRecordVector<UInt32> indices;
  indices.Add(_thumbs->locked);
  UStringVector messages;
  bool defined=false;
  UString password;
  CDisableTimerProcessing guard(*this);
  CThumbnailState *state=_thumbs;
  if (CopyTo(options,indices,&messages,defined,password)==S_OK && messages.IsEmpty() && defined &&
      _thumbs==state && !_parentFolders.IsEmpty()) {
    CFolderLink &link=_parentFolders.Back();
    link.Password=password;
    link.UsePassword=true;
    StopThumbnails();
    StartThumbnails();
  }
}
