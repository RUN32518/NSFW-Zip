#include "StdAfx.h"
#pragma warning(push,3)
#include <atomic>
#include <string>
#include <thread>
#include "../../../Common/ComTry.h"
#include "InspectOpen.h"
#include "InspectRes.h"
#include "PlanConflict.h"
#include "../FileManager/PasswordDialog.h"

namespace NPlan {
namespace {
enum Outcome { Unavailable, SameBytes, Different, Cancelled, Changed };
const UINT askPassword=WM_APP+17, finished=WM_APP+18;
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
  std::thread thread;
  Job(const CompareSource &s,const wchar_t *path,const FILETIME &t,UInt64 n,
      const FILETIME &mt,const UInt64 *bytes):src(s),target(path),previous(t),diskSize(n),
      known(bytes!=NULL),expected(bytes?*bytes:0),modified(mt) {}
  HRESULT Open_CheckBreak() override { return stop ? E_ABORT : S_OK; }
  HRESULT Open_CryptoGetTextPassword(BSTR *out) override {
    if (stop) return E_ABORT;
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
  bool equal=true;
  UInt64 total=0;
  Byte buffer[65536];
};
Z7_COM7F_IMF(Stream::Write(const void *data,UInt32 size,UInt32 *written)) {
  if (written) *written=0;
  const Byte *p=(const Byte *)data;
  UInt32 left=size;
  while (left) {
    if (job->stop) return E_ABORT;
    DWORD n=left>sizeof(buffer)?(DWORD)sizeof(buffer):left, got=0;
    if (!ReadFile(file,buffer,n,&got,NULL)) return E_FAIL;
    if (got!=n || memcmp(buffer,p,n)) equal=false;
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
Outcome Job::Run() {
  File disk(target.c_str());
  BY_HANDLE_FILE_INFORMATION start={},end={};
  if (!disk.Info(start)) return Unavailable;
  if (Size(start)!=diskSize || CompareFileTime(&start.ftLastWriteTime,&previous)) return Changed;
  if (known && expected!=diskSize) return Different;
  Stream *stream=new Stream;
  CMyComPtr<ISequentialOutStream> sink=stream;
  stream->file=disk.handle;
  stream->job=this;
  if (!src.staged.IsEmpty()) {
    // AppleDouble detection may have already verified this member.
    File input(src.staged);
    BY_HANDLE_FILE_INFORMATION info={};
    if (!input.Info(info)) return Unavailable;
    Byte chunk[65536];
    for (;;) {
      DWORD got=0;
      if (stop || !ReadFile(input.handle,chunk,sizeof(chunk),&got,NULL)) return Unavailable;
      if (!got) break;
      if (sink->Write(chunk,got,NULL)!=S_OK) return Unavailable;
    }
  } else {
    // An ordinary overwrite may be inside an active decoder callback. Reopening
    // avoids reentrancy and leaves the extraction stream and its CRC state intact.
    CArchiveLink link;
    if (Open(link,src.codecs,src.archive)!=S_OK || link.Arcs.IsEmpty()) return Unavailable;
    const CArc &arc=link.Arcs.Back();
    UString path;
    if (arc.GetItem_Path(src.index,path)!=S_OK) return Unavailable;
    path.Replace(L'/',L'\\');
    UString member=src.member;
    member.Replace(L'/',L'\\');
    if (path!=member) return Unavailable;
    Reader *cb=new Reader;
    CMyComPtr<IArchiveExtractCallback> callback=cb;
    cb->job=this;
    cb->sink=sink;
    if (arc.Archive->Extract(&src.index,1,0,callback)!=S_OK || !cb->valid) return Unavailable;
  }
  if (known && stream->total!=expected) return Unavailable;
  File again(target.c_str());
  if (!again.Info(end) || start.dwVolumeSerialNumber!=end.dwVolumeSerialNumber ||
      start.nFileIndexHigh!=end.nFileIndexHigh || start.nFileIndexLow!=end.nFileIndexLow ||
      Size(end)!=diskSize || CompareFileTime(&end.ftLastWriteTime,&previous)) return Changed;
  return stream->equal && stream->total==diskSize ? SameBytes : Different;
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
    // Encrypted streams may request a password on the very first callback.
    ShowWindow(h,SW_SHOWNOACTIVATE);
    try {
      j->thread=std::thread([j] {
        Outcome result=Unavailable;
        try { result=j->Run(); } catch (...) {}
        PostMessageW(j->h,finished,result,0);
      });
    } catch (...) { PostMessageW(h,finished,Unavailable,0); }
    SetFocus(GetDlgItem(h,IDCANCEL));
    return FALSE;
  }
  if (!j) return FALSE;
  if (msg==askPassword) {
    if (j->stop) return TRUE;
    CPasswordDialog dialog;
    if (dialog.Create(h)!=IDOK) j->stop=true;
    else j->password=dialog.Password;
    dialog.Password.Wipe_and_Empty();
    return TRUE;
  }
  if (msg==finished) {
    if (j->thread.joinable()) j->thread.join();
    const int status=j->stop?(int)Cancelled:(int)wp;
    SetDlgItemTextW(h,IDC_COMPARE_RESULT,
        status==SameBytes?Text(L"文件内容相同",L"Identical contents"):
        status==Different?Text(L"文件内容不同",L"Different contents"):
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
      j->stop=true;
      EnableWindow(GetDlgItem(h,IDCANCEL),FALSE);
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
  DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(IDD_CONTENT_COMPARE),owner,CompareProc,(LPARAM)&job);
  if (job.thread.joinable()) { job.stop=true; job.thread.join(); }
  NDesk::batch=batch; NDesk::allowSkip=skip; NDesk::reuse=reuse;
}
}
#pragma warning(pop)
