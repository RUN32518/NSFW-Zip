// Archive thumbnails and Windows view controls.
#include "StdAfx.h"
#pragma warning(push,3)
#include <algorithm>
#include <atomic>
#include <map>
#include <thread>
#include <vector>
#include <wincodec.h>
#include <uxtheme.h>
#pragma warning(pop)
#include "../../../Common/AutoPtr.h"
#include "../../../Common/ComTry.h"
#include "../Agent/Agent.h"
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
const unsigned kMaxBytes=32u<<20;
const unsigned kMaxSlots=512;
const unsigned kBatch=128;
typedef std::vector<Byte> Bytes;

bool Decode(IWICImagingFactory *factory,Bytes &bytes,int side,Bytes &pixels)
{
  CMyComPtr<IWICStream> stream;
  CMyComPtr<IWICBitmapDecoder> decoder;
  CMyComPtr<IWICBitmapFrameDecode> frame;
  CMyComPtr<IWICBitmapScaler> scaler;
  CMyComPtr<IWICFormatConverter> converter;
  UINT w=0,h=0;
  if (bytes.empty() || FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(bytes.data(),(DWORD)bytes.size())) ||
      FAILED(factory->CreateDecoderFromStream(stream,NULL,WICDecodeMetadataCacheOnDemand,&decoder)) ||
      FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) ||
      !w || !h || w>65535 || h>65535 || (UInt64)w*h>64000000) return false;
  const UINT longest=(std::max)(w,h);
  w=(std::max)(1u,w*(UINT)side/longest);
  h=(std::max)(1u,h*(UINT)side/longest);
  if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
      FAILED(scaler->Initialize(frame,w,h,WICBitmapInterpolationModeFant)) ||
      FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(scaler,GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,NULL,0,WICBitmapPaletteTypeCustom))) return false;
  const UINT stride=(UINT)side*4;
  pixels.resize((size_t)side*stride);
  UINT off=(((UINT)side-h)/2)*stride+(((UINT)side-w)/2)*4;
  if (SUCCEEDED(converter->CopyPixels(NULL,stride,(UINT)pixels.size()-off,pixels.data()+off))) return true;
  pixels.clear();
  return false;
}

struct Job {
  UInt32 real;
  unsigned index;
  Bytes pixels;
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
  if (current && result==NArchive::NExtract::NOperationResult::kOK)
    Decode(factory,buffer->data,side,current->pixels);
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
    bool requested=false;
    UInt64 age=0;
  };
  std::vector<Entry> items;
  std::map<int,int> icons;
  std::vector<unsigned> cached;
  std::vector<Job> pending,batch;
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
  std::atomic<bool> cancel{false},finished{false};

  ~CThumbnailState() {
    cancel=true;
    if (thread.joinable()) thread.join();
    if (list) ImageList_Destroy(list);
    password.Wipe_and_Empty();
  }

  // Reopen a separate archive on the worker. The panel's own seek position
  // and extraction callbacks remain exclusive to interactive operations.
  void ReadBatch() {
    NDesk::SetThumbnailCodePages(names,passwords);
    Reader *cb=new Reader;
    CMyComPtr<IArchiveExtractCallback> callback=cb;
    cb->cancel=&cancel;
    cb->password=unlocked?&password:NULL;
    cb->side=side;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,
        IID_IWICImagingFactory,(void **)&cb->factory))) return;
    CAgent *agent=new CAgent;
    CMyComPtr<IInFolderArchive> owner=agent;
    if (owner->Open(NULL,path,L"",NULL,cb)!=S_OK || cancel) return;
    IInArchive *arc=agent->GetArchive();
    UInt32 count=0;
    if (!arc || arc->GetNumberOfItems(&count)!=S_OK) return;
    for (auto &job : batch) {
      if (job.real>=count) continue;
      UInt64 size=0;
      bool defined=false;
      if (agent->GetArc().GetItem_Size(job.real,size,defined)!=S_OK ||
          !defined || !size || size>kMaxBytes) continue;
      cb->jobs[job.real]=&job;
    }
    std::vector<UInt32> ids;
    for (auto &pair : cb->jobs) ids.push_back(pair.first);
    if (!ids.empty() && !cancel) arc->Extract(ids.data(),(UInt32)ids.size(),0,callback);
  }

  void Put(Job &job) {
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
    Entry &entry=items[job.index];
    if (cached.size()<kMaxSlots) {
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
        previous.requested=false;
        *old=job.index;
      }
    }
    DeleteObject(bmp);
  }
};

void CPanel::StopThumbnails()
{
  CThumbnailState *s=_thumbs;
  if (!s) return;
  ::KillTimer(*this,6381);
  if (::IsWindow(_listView)) {
    _listView.SetRedraw(false);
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
  _thumbs=NULL;
  delete s;
  if (_unlock && (::GetWindowLongPtrW(_unlock,GWL_STYLE)&WS_VISIBLE)) {
    ::ShowWindow(_unlock,SW_HIDE);
    RECT r={};
    ::GetClientRect(*this,&r);
    ChangeWindowSize(r.right,r.bottom);
  }
}

void CPanel::StartThumbnails()
{
  if (_thumbs || _listViewMode!=0 || !_folder || _parentFolders.IsEmpty()) return;
  const CFolderLink &link=_parentFolders.Back();
  if (link.IsVirtual || link.FilePath.IsEmpty()) return;
  CMyUniquePtr<CThumbnailState> holder(new CThumbnailState);
  CThumbnailState &s=*holder.get();
  if (_folder->QueryInterface(IID_IArchiveFolderInternal,(void **)&s.internal)!=S_OK ||
      !s.internal || s.internal->GetAgentFolder(&s.folder)!=S_OK || !s.folder) return;
  const int count=ListView_GetItemCount((HWND)_listView);
  if (count<=0) return;
  s.items.resize((size_t)count+1);
  s.path=fs2us(link.FilePath);
  s.unlocked=link.UsePassword;
  if (s.unlocked) s.password=link.Password;
  s.names=NDesk::fileCP?NDesk::fileCP:NDesk::detected;
  s.passwords=NDesk::passwordCP;
  s.side=4*IconSize();
  s.list=ImageList_Create(s.side,s.side,ILC_COLOR32,8,16);
  if (!s.list) return;
  _listView.SetRedraw(false);
  for (int i=0;i<count;i++) {
    LVITEMW item={};
    item.mask=LVIF_IMAGE|LVIF_PARAM;
    item.iItem=i;
    if (!ListView_GetItem((HWND)_listView,&item)) continue;
    unsigned key=(unsigned)item.lParam;
    if (key==kParentIndex) key=(unsigned)count;
    if (key>(unsigned)count) continue;
    s.items[key].original=item.iImage;
    item.mask=LVIF_IMAGE;
    item.iImage=I_IMAGECALLBACK;
    ListView_SetItem((HWND)_listView,&item);
  }
  s.system=ListView_GetImageList((HWND)_listView,LVSIL_NORMAL);
  _thumbs=holder.release();
  _listView.SetImageList(s.list,LVSIL_NORMAL);
  s.spacing=(DWORD)ListView_SetIconSpacing((HWND)_listView,6*IconSize(),7*IconSize());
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
  if (!entry.requested && index!=kParentIndex && s.pending.size()<kBatch) {
    entry.requested=true;
    if (IsPreviewImage(GetItemName(index))) {
      const int real=s.folder->GetRealIndex(index);
      bool locked=false;
      if (real>=0 && Archive_GetItemBoolProp(s.folder->_agentSpec->GetArchive(),(UInt32)real,kpidEncrypted,locked)==S_OK) {
        if (!locked || s.unlocked)
          s.pending.push_back(Job{(UInt32)real,index,{}});
        else s.locked=index;
        ::SetTimer(*this,6381,80,NULL);
      }
    }
  }
  auto it=s.icons.find(entry.original);
  if (it!=s.icons.end()) return it->second;
  HICON icon=ImageList_GetIcon(s.system,entry.original,ILD_TRANSPARENT);
  if (!icon) return 0;
  int slot=ImageList_AddIcon(s.list,icon);
  ::DestroyIcon(icon);
  s.icons[entry.original]=slot;
  return slot;
}

void CPanel::UpdateThumbnails()
{
  CThumbnailState *s=_thumbs;
  if (!s || !_processNotify) return;
  if (s->locked!=kParentIndex && !(::GetWindowLongPtrW(_unlock,GWL_STYLE)&WS_VISIBLE)) {
    ::ShowWindow(_unlock,SW_SHOWNOACTIVATE);
    RECT r={};
    ::GetClientRect(*this,&r);
    ChangeWindowSize(r.right,r.bottom);
  }
  if (s->thread.joinable()) {
    if (!s->finished) return;
    s->thread.join();
    for (auto &job : s->batch) s->Put(job);
    s->batch.clear();
    _listView.InvalidateRect(NULL,false);
  }
  if (s->pending.empty()) { ::KillTimer(*this,6381); return; }
  s->pending.swap(s->batch);
  s->finished=false;
  try {
    s->thread=std::thread([s] {
      const HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
      if (SUCCEEDED(hr)) {
        try { s->ReadBatch(); } catch (...) {}
        CoUninitialize();
      }
      s->finished=true;
    });
  } catch (...) { s->batch.clear(); }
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
