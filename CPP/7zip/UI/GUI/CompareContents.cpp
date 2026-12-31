#include "StdAfx.h"
#pragma warning(push,3)
#include <atomic>
#include <string>
#include <thread>
#include "../../../Common/ComTry.h"
#include "../Common/ImageType.h"
#include "../Common/Thumbnail.h"
#include "InspectOpen.h"
#include "InspectRes.h"
#include "PlanConflict.h"
#include "../FileManager/PasswordDialog.h"

namespace NPlan {
namespace {
enum Outcome { Unavailable, SameBytes, Different, Cancelled, Changed };
const UINT askPassword=WM_APP+17, finished=WM_APP+18, previewReady=WM_APP+19, sizeDifferent=WM_APP+20;
using NThumbnail::Bytes;
using NThumbnail::kMaxBytes;

struct Picture {
  Bytes pixels;
  const wchar_t *status=NULL;
  const wchar_t *Label() const { return status?status:Text(L"正在加载...",L"Loading..."); }
  void Decode(Bytes &data,int side) {
    status=Text(L"图片损坏或格式不受支持",L"Invalid or unsupported image");
    CMyComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory,NULL,CLSCTX_INPROC_SERVER,
          IID_IWICImagingFactory,(void **)&factory)) ||
        !NThumbnail::Decode(factory,data,side,pixels)) return;
    // WIC supplies premultiplied BGRA. Composite transparency on white.
    for (size_t i=0;i<pixels.size();i+=4) {
      const unsigned white=255-pixels[i+3];
      for (unsigned k=0;k<3;k++) pixels[i+k]=(Byte)(pixels[i+k]+white);
    }
    status=Text(L"缩略图",L"Thumbnail");
  }
  void Draw(const DRAWITEMSTRUCT &item,int side) const {
    RECT r=item.rcItem;
    HDC dc=item.hDC;
    FillRect(dc,&r,(HBRUSH)GetStockObject(WHITE_BRUSH));
    FrameRect(dc,&r,GetSysColorBrush(COLOR_3DSHADOW));
    if (pixels.empty()) {
      SetTextColor(dc,RGB(65,65,65));
      SetBkMode(dc,TRANSPARENT);
      DrawTextW(dc,Label(),-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER|DT_NOPREFIX);
      return;
    }
    BITMAPINFO bi={};
    bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth=side;
    bi.bmiHeader.biHeight=-side;
    bi.bmiHeader.biPlanes=1;
    bi.bmiHeader.biBitCount=32;
    SetDIBitsToDevice(dc,(r.right-side)/2,(r.bottom-side)/2,side,side,
        0,0,0,side,pixels.data(),&bi,DIB_RGB_COLORS);
  }
};

struct File {
  HANDLE handle;
  explicit File(const wchar_t *path):handle(CreateFileW(path,GENERIC_READ,
      FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,
      FILE_FLAG_OPEN_REPARSE_POINT|FILE_FLAG_SEQUENTIAL_SCAN,NULL)) {}
  ~File() { if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
  bool Info(BY_HANDLE_FILE_INFORMATION &i) const {
    return handle!=INVALID_HANDLE_VALUE && GetFileType(handle)==FILE_TYPE_DISK &&
        GetFileInformationByHandle(handle,&i) &&
        !(i.dwFileAttributes&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT));
  }
};
static UInt64 Size(const BY_HANDLE_FILE_INFORMATION &i) {
  return ((UInt64)i.nFileSizeHigh<<32)|i.nFileSizeLow;
}
struct Job: Inspection {
  HWND h=NULL;
  const CompareSource &src;
  wstring target;
  FILETIME previous;
  UInt64 diskSize;
  bool known;
  UInt64 expected;
  FILETIME modified;
  std::atomic<bool> stop{false};
  int side=0;
  Picture pictures[2]; // Owned by the window thread.
  bool closing=false, sizeReported=false, passwordCancelled=false;
  Picture pending;
  void Publish(unsigned index,Picture &picture) {
    // Synchronous handoff. Do not retain pointers to worker buffers in the UI.
    pending=std::move(picture);
    if (!stop) SendMessageW(h,previewReady,index,0);
  }
  void LoadDisk();
  bool ReadMember(ISequentialOutStream *sink);
  std::thread thread;
  Job(const CompareSource &s,const wchar_t *path,const FILETIME &t,UInt64 n,
      const FILETIME &mt,const UInt64 *bytes):src(s),target(path),previous(t),diskSize(n),
      known(bytes!=NULL),expected(bytes?*bytes:0),modified(mt) {}
  HRESULT Open_CheckBreak() override { return stop ? E_ABORT : S_OK; }
  HRESULT Open_CryptoGetTextPassword(BSTR *out) override {
    if (stop || passwordCancelled) return E_ABORT;
    if (password.IsEmpty()) SendMessageW(h,askPassword,0,0);
    return Inspection::Open_CryptoGetTextPassword(out);
  }
  Outcome Run();
};
class Stream Z7_final: public ISequentialOutStream, public CMyUnknownImp {
  Z7_COM_UNKNOWN_IMP_1(ISequentialOutStream)
  Z7_IFACE_COM7_IMP(ISequentialOutStream)
public:
  Job *job;
  HANDLE file;
  bool equal=true, capture=false, tooLarge=false;
  Bytes data;
  UInt64 total=0;
  Byte buffer[65536];
};
Z7_COM7F_IMF(Stream::Write(const void *src,UInt32 size,UInt32 *written)) {
  if (written) *written=0;
  const Byte *p=(const Byte *)src;
  UInt32 left=size;
  while (left) {
    if (job->stop) return E_ABORT;
    DWORD n=left>sizeof(buffer)?(DWORD)sizeof(buffer):left, got=0;
    if (file!=INVALID_HANDLE_VALUE) {
      if (!ReadFile(file,buffer,n,&got,NULL)) {
        if (!capture) return E_FAIL;
        file=INVALID_HANDLE_VALUE;
      } else if (got!=n || memcmp(buffer,p,n)) equal=false;
    }
    if (capture) {
      if (n>kMaxBytes-data.size()) { tooLarge=true; capture=false; }
      else {
        try { data.insert(data.end(),p,p+n); }
        catch (...) { capture=false; }
      }
      if (!capture && file==INVALID_HANDLE_VALUE) return E_ABORT;
    }
    left-=n;
    p+=n;
    total+=n;
  }
  if (written) *written=size;
  return S_OK;
}
class Reader Z7_final: public IArchiveExtractCallback, public ICryptoGetTextPassword, public CMyUnknownImp {
  Z7_COM_UNKNOWN_IMP_2(IArchiveExtractCallback,ICryptoGetTextPassword)
  Z7_IFACE_COM7_IMP(IProgress)
  Z7_IFACE_COM7_IMP(IArchiveExtractCallback)
  Z7_IFACE_COM7_IMP(ICryptoGetTextPassword)
public:
  Job *job;
  CMyComPtr<ISequentialOutStream> sink;
  bool selected=false,valid=false;
};
Z7_COM7F_IMF(Reader::SetTotal(UInt64)) { return job->Open_CheckBreak(); }
Z7_COM7F_IMF(Reader::SetCompleted(const UInt64 *)) { return job->Open_CheckBreak(); }
Z7_COM7F_IMF(Reader::PrepareOperation(Int32)) { return job->Open_CheckBreak(); }
Z7_COM7F_IMF(Reader::CryptoGetTextPassword(BSTR *out)) {
  COM_TRY_BEGIN
  return job->Open_CryptoGetTextPassword(out);
  COM_TRY_END
}
Z7_COM7F_IMF(Reader::GetStream(UInt32 i,ISequentialOutStream **out,Int32 mode)) {
  *out=NULL;
  selected=i==job->src.index && mode==NArchive::NExtract::NAskMode::kExtract;
  if (selected) { *out=sink; (*out)->AddRef(); }
  return job->Open_CheckBreak();
}
Z7_COM7F_IMF(Reader::SetOperationResult(Int32 result)) {
  if (result!=NArchive::NExtract::NOperationResult::kOK) return E_FAIL;
  if (selected) valid=true;
  return job->Open_CheckBreak();
}
static const wchar_t *TooLarge() {
  return Text(L"图片超过 32 MiB",L"Image exceeds 32 MiB");
}

void Job::LoadDisk() {
  Picture picture;
  picture.status=Text(L"无法读取磁盘图片",L"Cannot read existing image");
  try {
    File input(target.c_str());
    BY_HANDLE_FILE_INFORMATION info={};
    if (input.Info(info) && Size(info)==diskSize && !CompareFileTime(&info.ftLastWriteTime,&previous)) {
      if (diskSize>kMaxBytes) picture.status=TooLarge();
      else {
        Bytes data((size_t)diskSize);
        size_t pos=0;
        while (pos<data.size() && !stop) {
          DWORD got=0;
          if (!ReadFile(input.handle,data.data()+pos,(DWORD)(std::min)(data.size()-pos,
              (size_t)65536),&got,NULL) || !got) break;
          pos+=got;
        }
        if (!stop && pos==data.size()) picture.Decode(data,side);
      }
    }
  } catch (...) {}
  Publish(0,picture);
}

bool Job::ReadMember(ISequentialOutStream *sink) {
  if (!src.staged.IsEmpty()) {
    // AppleDouble detection may have already verified this member.
    File input(src.staged);
    BY_HANDLE_FILE_INFORMATION info={};
    if (!input.Info(info)) return false;
    Byte chunk[65536];
    for (;;) {
      DWORD got=0;
      if (stop || !ReadFile(input.handle,chunk,sizeof(chunk),&got,NULL)) return false;
      if (!got) break;
      if (sink->Write(chunk,got,NULL)!=S_OK) return false;
    }
  } else {
    // An ordinary overwrite may be inside an active decoder callback. Reopening
    // avoids reentrancy and leaves the extraction stream and its CRC state intact.
    CArchiveLink link;
    if (Open(link,src.codecs,src.archive)!=S_OK || link.Arcs.IsEmpty()) return false;
    const CArc &arc=link.Arcs.Back();
    UString path;
    if (arc.GetItem_Path(src.index,path)!=S_OK) return false;
    path.Replace(L'/',L'\\');
    UString member=src.member;
    member.Replace(L'/',L'\\');
    if (path!=member) return false;
    Reader *cb=new Reader;
    CMyComPtr<IArchiveExtractCallback> callback=cb;
    cb->job=this;
    cb->sink=sink;
    if (arc.Archive->Extract(&src.index,1,0,callback)!=S_OK || !cb->valid) return false;
  }
  return true;
}

Outcome Job::Run() {
  File disk(target.c_str());
  BY_HANDLE_FILE_INFORMATION start={},end={};
  const bool readable=disk.Info(start);
  const bool changed=readable && (Size(start)!=diskSize || CompareFileTime(&start.ftLastWriteTime,&previous));
  const bool mismatch=known && expected!=diskSize;
  const bool compare=readable && !changed && !mismatch;
  const bool capture=side && (!known || expected<=kMaxBytes);
  // Both thumbnails can be slow, and the incoming one can require a password.
  // Report the verified size difference first, then recheck the target even
  // when the user stops loading the previews.
  const bool report=side && readable && !changed && mismatch;
  if (report && !stop) SendMessageW(h,sizeDifferent,0,0);
  if (side && !stop) LoadDisk();
  if (stop && !report) return Cancelled;

  // Collect incoming image data from the same verified stream used for comparison.
  // A failed preview must not override a known size difference or byte result.
  bool valid=false, same=false, diskError=false;
  Picture picture;
  picture.status=capture ? Text(L"无法读取包内图片",L"Cannot read incoming image") : TooLarge();
  if (!stop && (compare || capture)) {
    Stream *stream=new Stream;
    CMyComPtr<ISequentialOutStream> sink=stream;
    stream->file=compare?disk.handle:INVALID_HANDLE_VALUE;
    stream->job=this;
    stream->capture=capture;
    valid=ReadMember(sink) && (!known || stream->total==expected);
    diskError=compare && stream->file==INVALID_HANDLE_VALUE;
    same=stream->equal && stream->total==diskSize;
    if (passwordCancelled) picture.status=Text(L"已取消输入密码",L"Password cancelled");
    else if (stream->tooLarge) picture.status=TooLarge();
    else if (valid && stream->capture && !stop) {
      try { picture.Decode(stream->data,side); } catch (...) {}
    }
  }
  if (side) Publish(1,picture);
  if (!readable) return Unavailable;
  File again(target.c_str());
  if (changed || !again.Info(end) || start.dwVolumeSerialNumber!=end.dwVolumeSerialNumber ||
      start.nFileIndexHigh!=end.nFileIndexHigh || start.nFileIndexLow!=end.nFileIndexLow ||
      Size(end)!=diskSize || CompareFileTime(&end.ftLastWriteTime,&previous)) return Changed;
  if (mismatch) return Different;
  if (passwordCancelled) return Cancelled;
  if (!valid || diskError) return Unavailable;
  return same ? SameBytes : Different;
}
static const wchar_t *SizeDifference() {
  return Text(L"文件内容不同（大小不同）",L"Different contents (different sizes)");
}
static wstring Description(const wchar_t *name,const FILETIME &ft,const UInt64 *size) {
  const wchar_t *slash=wcsrchr(name,L'\\');
  wstring s=slash ? slash+1 : name;
  s+=L"\r\n";
  s+=size?std::to_wstring(*size)+Text(L" 字节",L" bytes"):Text(L"大小未知",L"Unknown size");
  FILETIME local;
  SYSTEMTIME t;
  if ((ft.dwLowDateTime||ft.dwHighDateTime) && FileTimeToLocalFileTime(&ft,&local) && FileTimeToSystemTime(&local,&t)) {
    wchar_t buf[48];
    swprintf_s(buf,L"\r\n%04u-%02u-%02u  %02u:%02u:%02u",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
    s+=buf;
  } else s+=Text(L"\r\n修改时间未知",L"\r\nUnknown modification time");
  if (slash) s+=L"\r\n"+wstring(name,(size_t)(slash-name)+1);
  return s;
}
static INT_PTR CALLBACK CompareProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
  Job *j=(Job *)GetWindowLongPtrW(h,DWLP_USER);
  if (msg==WM_INITDIALOG) {
    j=(Job *)lp;
    j->h=h;
    SetWindowLongPtrW(h,DWLP_USER,lp);
    SetWindowTextW(h,Text(L"比较文件内容",L"Compare contents"));
    SetDlgItemTextW(h,IDC_COMPARE_LEFT,Text(L"磁盘上的文件",L"Existing file"));
    SetDlgItemTextW(h,IDC_COMPARE_RIGHT,Text(L"压缩包内的文件",L"Incoming file"));
    SetDlgItemTextW(h,IDC_COMPARE_OLD,Description(j->target.c_str(),j->previous,&j->diskSize).c_str());
    SetDlgItemTextW(h,IDC_COMPARE_NEW,Description(j->src.member,j->modified,j->known?&j->expected:NULL).c_str());
    SetDlgItemTextW(h,IDC_COMPARE_RESULT,Text(L"正在比较...",L"Comparing..."));
    SetDlgItemTextW(h,IDCANCEL,Text(L"取消",L"Cancel"));
    if (HWND left=GetDlgItem(h,IDC_COMPARE_DISK_IMAGE)) {
      RECT r;
      GetClientRect(left,&r);
      j->side=(int)(std::max)(1L,(std::min)(r.right,r.bottom)-6);
      for (int id : {IDC_COMPARE_DISK_IMAGE,IDC_COMPARE_MEMBER_IMAGE})
        SetDlgItemTextW(h,id,j->pictures[0].Label());
    }
    // Encrypted streams may request a password on the very first callback.
    ShowWindow(h,SW_SHOWNOACTIVATE);
    try {
      j->thread=std::thread([j] {
        Outcome result=Unavailable;
        const HRESULT hr=j->side ? CoInitializeEx(NULL,COINIT_MULTITHREADED) : E_FAIL;
        try { result=j->Run(); } catch (...) {}
        if (SUCCEEDED(hr)) CoUninitialize();
        PostMessageW(j->h,finished,result,0);
      });
    } catch (...) { PostMessageW(h,finished,Unavailable,0); }
    SetFocus(GetDlgItem(h,IDCANCEL));
    return FALSE;
  }
  if (!j) return FALSE;
  if (msg==WM_DRAWITEM && (wp==IDC_COMPARE_DISK_IMAGE || wp==IDC_COMPARE_MEMBER_IMAGE)) {
    j->pictures[wp==IDC_COMPARE_MEMBER_IMAGE].Draw(*(DRAWITEMSTRUCT *)lp,j->side);
    return TRUE;
  }
  if (msg==sizeDifferent) {
    if (!j->stop) {
      j->sizeReported=true;
      SetDlgItemTextW(h,IDC_COMPARE_RESULT,SizeDifference());
      SetDlgItemTextW(h,IDCANCEL,Text(L"取消预览",L"Cancel preview"));
    }
    return TRUE;
  }
  if (msg==previewReady && wp<2) {
    Picture &picture=j->pictures[wp];
    picture=std::move(j->pending);
    HWND control=GetDlgItem(h,wp?IDC_COMPARE_MEMBER_IMAGE:IDC_COMPARE_DISK_IMAGE);
    SetWindowTextW(control,picture.status);
    InvalidateRect(control,NULL,FALSE);
    return TRUE;
  }
  if (msg==askPassword) {
    if (j->stop) return TRUE;
    CPasswordDialog dialog;
    if (dialog.Create(h)!=IDOK) j->passwordCancelled=true;
    else j->password=dialog.Password;
    dialog.Password.Wipe_and_Empty();
    return TRUE;
  }
  if (msg==finished) {
    if (j->thread.joinable()) j->thread.join();
    const int status=j->stop && !j->sizeReported ? (int)Cancelled : (int)wp;
    if (j->closing) { EndDialog(h,IDCANCEL); return TRUE; }
    if (j->side) for (unsigned i=0;i<2;i++) {
      Picture &picture=j->pictures[i];
      if (status==Changed && !i) {
        picture.pixels.clear();
        picture.status=Text(L"磁盘文件已变化",L"Existing file changed");
      } else if (picture.pixels.empty() && (j->stop || !picture.status))
        picture.status=j->stop?Text(L"已取消",L"Cancelled"):Text(L"无法加载图片",L"Cannot load image");
      HWND control=GetDlgItem(h,i?IDC_COMPARE_MEMBER_IMAGE:IDC_COMPARE_DISK_IMAGE);
      SetWindowTextW(control,picture.status);
      InvalidateRect(control,NULL,FALSE);
    }
    SetDlgItemTextW(h,IDC_COMPARE_RESULT,
        status==SameBytes?Text(L"文件内容相同",L"Identical contents"):
        status==Different?(j->sizeReported?SizeDifference():Text(L"文件内容不同",L"Different contents")):
        status==Cancelled?Text(L"已取消",L"Cancelled"):
        status==Changed?Text(L"无法比较，目标文件已变化",L"Cannot compare. The destination changed."):
        Text(L"无法比较，请检查文件占用、密码或压缩包完整性。",L"Cannot compare. Check file access, password and archive integrity."));
    SetDlgItemTextW(h,IDCANCEL,Text(L"关闭",L"Close"));
    EnableWindow(GetDlgItem(h,IDCANCEL),TRUE);
    return TRUE;
  }
  if (msg==WM_CLOSE || (msg==WM_COMMAND && (LOWORD(wp)==IDCANCEL || LOWORD(wp)==IDOK))) {
    if (!j->thread.joinable()) EndDialog(h,IDCANCEL);
    else {
      if (msg==WM_CLOSE) j->closing=true;
      j->stop=true;
      EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);
      if (!j->sizeReported)
        SetDlgItemTextW(h,IDC_COMPARE_RESULT,Text(L"正在取消...",L"Cancelling..."));
    }
    return TRUE;
  }
  return FALSE;
}
}
void CompareSource::Show(HWND owner,const wchar_t *target,const FILETIME &modified,UInt64 size,
    const FILETIME &incomingTime,const UInt64 *incomingSize) const {
  InspectSettings settings;
  // Reopen the same ZIP with any per-archive or batch choice already resolved.
  if (NDesk::detected) NDesk::fileCP=NDesk::detected;
  Job job(*this,target,modified,size,incomingTime,incomingSize);
  if (password) job.password=*password;
  const bool batch=NDesk::batch, skip=NDesk::allowSkip, reuse=NDesk::reuse;
  NDesk::batch=NDesk::allowSkip=false;
  const int dialog=IsPreviewImage(target) || IsPreviewImage(member) ? IDD_IMAGE_COMPARE : IDD_CONTENT_COMPARE;
  DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(dialog),owner,CompareProc,(LPARAM)&job);
  if (job.thread.joinable()) { job.stop=true; job.thread.join(); }
  NDesk::batch=batch; NDesk::allowSkip=skip; NDesk::reuse=reuse;
}
}
#pragma warning(pop)
