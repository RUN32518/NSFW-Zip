// Archive image browsing. Use the original archive when the viewer understands it.
#include "StdAfx.h"
#pragma warning(push,3)
#include <algorithm>
#include <vector>
#include <string>
#include <Shlwapi.h>
#pragma warning(pop)
#include "../../../Common/ComTry.h"
#include "../Agent/Agent.h"
#include "ImagePreview.h"
#include "Desktop.h"
#include "PasswordDialog.h"
#include "ProgressDialog2.h"

using namespace NWindows;
using NDesk::Tr;
UString GetQuotedString(const UString &);

namespace {
using std::wstring;
struct Image {
  UInt32 id;
  UInt64 size;
  wstring path;
  wstring local;
};

static bool IsFile(IInArchive *arc,UInt32 i)
{
  bool value=false;
  for (PROPID id : {kpidIsDir,kpidIsAnti,kpidIsAltStream,kpidIsDeleted}) {
    if (Archive_GetItemBoolProp(arc,i,id,value)!=S_OK || value) return false;
  }
  return true;
}

static UString ResolveHoneyview()
{
  const UString manual=NDesk::ViewerPath();
  if (NDesk::IsHoneyview(manual)) return manual;
  return NDesk::FindHoneyview();
}

// Honeyview prompts for its own password, including when the names are
// encrypted. Only the archive and entry paths belong on the command line.
static UString HoneyviewTarget(const UString &source, UString path)
{
  if (!NImage::HasExt(source,L" zip cbz rar cbr 7z lzh tar ") || path.IsEmpty() ||
      path.Find(L'"')>=0 || path.Find(L'|')>=0 || path.Find(L':')>=0)
    return UString();
  path.Replace(L'/',L'\\');
  if (path[0]==L'\\' || path.Back()==L'\\' || path.IsPrefixedBy(L"..\\") ||
      wcsstr(path.Ptr(),L"\\..\\")) return UString();
  return source+L"|"+path;
}

static bool LaunchHoneyview(HWND window,CProcess &process,const UString &exe,const UString &target)
{
  if (process.Create(exe,GetQuotedString(target),NULL)==0) return true;
  ::MessageBoxW(window,Tr(L"无法启动 Honeyview。请在“工具 → 选项 → 预览”中检查路径。",
      L"Could not start Honeyview. Check its path in Tools > Options > Preview."),L"NSFW-Zip",MB_ICONERROR);
  return false;
}

// The destination is always generated locally. No path, link or stream name from
// an archive is passed to the filesystem. Enforce the advertised size on write.
class Output Z7_final: public ISequentialOutStream, public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_1(ISequentialOutStream)
  Z7_IFACE_COM7_IMP(ISequentialOutStream)
public:
  HANDLE file=INVALID_HANDLE_VALUE;
  UInt64 remaining=0;
  ~Output() {if (file!=INVALID_HANDLE_VALUE) CloseHandle(file);}
};
Z7_COM7F_IMF(Output::Write(const void *data,UInt32 size,UInt32 *processed))
{
  if (processed) *processed=0;
  if (size>remaining) return E_FAIL;
  DWORD done=0;
  if (!WriteFile(file,data,size,&done,NULL)) return HRESULT_FROM_WIN32(GetLastError());
  remaining-=done;
  if (processed) *processed=done;
  return done==size?S_OK:E_FAIL;
}

class Extract Z7_final: public IArchiveExtractCallback,
    public ICryptoGetTextPassword, public CMyUnknownImp
{
  Z7_COM_UNKNOWN_IMP_2(IArchiveExtractCallback,ICryptoGetTextPassword)
  Z7_IFACE_COM7_IMP(IProgress)
  Z7_IFACE_COM7_IMP(IArchiveExtractCallback)
  Z7_IFACE_COM7_IMP(ICryptoGetTextPassword)
public:
  CProgressThreadVirt *task;
  const std::vector<Image> *items;
  CMyComPtr<ISequentialOutStream> current;
  Output *out=NULL;
  unsigned finished=0;
  bool defined=false;
  UString pass;
};
Z7_COM7F_IMF(Extract::SetTotal(UInt64 size))
{
  task->Sync.Set_NumBytesTotal(size);
  return task->Sync.CheckStop();
}
Z7_COM7F_IMF(Extract::SetCompleted(const UInt64 *pos))
{
  return task->Sync.Set_NumBytesCur(pos);
}
Z7_COM7F_IMF(Extract::GetStream(UInt32 i,ISequentialOutStream **stream,Int32 mode))
{
  COM_TRY_BEGIN
  *stream=NULL;
  RINOK(task->Sync.CheckStop())
  if (mode!=NArchive::NExtract::NAskMode::kExtract) return S_OK;
  if (finished>=items->size() || (*items)[finished].id!=i || out) return E_FAIL;
  const Image &item=(*items)[finished];
  task->Sync.Set_FilePath(item.path.c_str());
  out=new Output;
  current=out;
  out->remaining=item.size;
  out->file=CreateFileW(item.local.c_str(),GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_TEMPORARY,NULL);
  if (out->file==INVALID_HANDLE_VALUE) return HRESULT_FROM_WIN32(GetLastError());
  *stream=current;
  (*stream)->AddRef();
  return S_OK;
  COM_TRY_END
}
Z7_COM7F_IMF(Extract::PrepareOperation(Int32)) {return task->Sync.CheckStop();}
Z7_COM7F_IMF(Extract::SetOperationResult(Int32 result))
{
  if (!out) return S_OK; // Unselected entry in a solid block.
  if (result!=NArchive::NExtract::NOperationResult::kOK || out->remaining!=0)
    return HRESULT_FROM_WIN32(ERROR_INVALID_DATA);
  current.Release();
  out=NULL;
  ++finished;
  return S_OK;
}
Z7_COM7F_IMF(Extract::CryptoGetTextPassword(BSTR *password))
{
  COM_TRY_BEGIN
  if (!defined) {
    task->WaitCreating();
    CPasswordDialog dialog;
    if (dialog.Create(*task)!=IDOK) return E_ABORT;
    pass=dialog.Password;
    defined=true;
  }
  return StringToBstr(pass,password);
  COM_TRY_END
}

// Scan metadata once, before asking for permission. Extraction uses these
// exact entries, including the decision to skip unrelated encrypted files.
class ImageScan Z7_final: public CProgressThreadVirt
{
public:
  const CArc *arc;
  UInt32 selected;
  bool havePassword;
  bool skippedLocked=false;
  std::vector<Image> items;
  UInt64 total=0;

  HRESULT ProcessVirt() Z7_override
  {
    bool encrypted=false;
    RINOK(Archive_GetItemBoolProp(arc->Archive,selected,kpidEncrypted,encrypted))
    const bool includeLocked=encrypted || havePassword;
    UInt32 count=0;
    RINOK(arc->Archive->GetNumberOfItems(&count))
    Sync.Set_FilesProgressMode(true);
    RINOK(Sync.Set_NumFilesTotal(count))
    bool found=false;
    for (UInt32 i=0;i<count;i++) {
      if ((i&255)==0) {
        Sync.Set_NumFilesCur(i);
        RINOK(Sync.CheckStop())
      }
      UString path;
      RINOK(arc->GetItem_Path(i,path))
      if (!IsPreviewImage(path) || !IsFile(arc->Archive,i)) continue;
      // Do not unlock unrelated encrypted entries to preview a public image.
      bool locked=false;
      RINOK(Archive_GetItemBoolProp(arc->Archive,i,kpidEncrypted,locked))
      if (locked && !includeLocked) { skippedLocked=true; continue; }
      bool defined=false;
      UInt64 size=0;
      RINOK(arc->GetItem_Size(i,size,defined))
      if (!defined || size>~(UInt64)0-total) return E_FAIL;
      total+=size;
      if (i==selected) found=true;
      items.push_back({i,size,path.Ptr(),wstring()});
    }
    if (!found) return E_FAIL;
    Sync.Set_NumFilesCur(count);
    return Sync.CheckStop();
  }

  wstring Summary() const
  {
    wchar_t space[64];
    if (total<1024)
      swprintf_s(space,L"%u %s",(unsigned)total,Tr(L"字节",total==1?L"byte":L"bytes"));
    else {
      double size=(double)total/1024;
      const wchar_t *unit=L"KiB";
      if (size>=1024) { size/=1024; unit=L"MiB"; }
      if (size>=1024) { size/=1024; unit=L"GiB"; }
      swprintf_s(space,L"%.2f %s",size,unit);
    }
    wstring text=Tr(L"将临时提取 ",L"Extracting ");
    text+=std::to_wstring(items.size());
    text+=Tr(L" 张图片，预计占用 ",items.size()==1 ?
        L" image will need about " : L" images will need about ");
    text+=space;
    return text+Tr(L"。",L" of temporary space.");
  }
};

class Prepare Z7_final: public CProgressThreadVirt
{
public:
  ImageScan &scan;
  wstring folder;
  UString first;
  UString password;
  NDesk::PasswordContext passwordContext;
  bool havePassword;
  explicit Prepare(ImageScan &s): scan(s),havePassword(s.havePassword) {}

  HRESULT ProcessVirt() Z7_override
  {
    NDesk::PasswordScope scope(passwordContext);
    std::vector<Image> &items=scan.items;
    ULARGE_INTEGER available;
    if (!GetDiskFreeSpaceExW(folder.c_str(),&available,NULL,NULL) || scan.total>available.QuadPart)
      return HRESULT_FROM_WIN32(ERROR_DISK_FULL);
    if (scan.total>((UInt64)512<<20) || items.size()>5000) {
      const wstring msg=scan.Summary()+Tr(L"\n准备预览可能需要较长时间，是否继续？",
          L"\nPreparing previews may take a while. Continue?");
      bool proceed=false;
      RunPrompt([&](HWND owner) {
        proceed=::MessageBoxW(owner,msg.c_str(),L"NSFW-Zip",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES;
      });
      if (!proceed) return E_ABORT;
    }
    std::stable_sort(items.begin(),items.end(),[](const Image &a,const Image &b) {
      const size_t ai=a.path.find_last_of(L"\\/"), bi=b.path.find_last_of(L"\\/");
      if ((ai==wstring::npos)!=(bi==wstring::npos)) return ai==wstring::npos;
      return StrCmpLogicalW(a.path.c_str(),b.path.c_str())<0;
    });
    unsigned ordinal=0;
    for (Image &item:items) {
      wchar_t number[20];
      swprintf_s(number,L"%010u - ",++ordinal);
      wstring leaf=item.path.substr(item.path.find_last_of(L"/\\")+1);
      if (leaf.size()>92) leaf=leaf.substr(leaf.size()-92);
      for (wchar_t &c:leaf)
        if (c<32 || wcschr(L":*?\"<>|",c) || (c>=0x202a && c<=0x202e)) c=L'_';
      item.local=folder+L"\\"+number+leaf;
      if (item.id==scan.selected) first=item.local.c_str();
    }
    // The engine needs ascending item indices, independent of display order.
    std::sort(items.begin(),items.end(),[](const Image &a,const Image &b){return a.id<b.id;});
    CUIntVector indices;
    for (const Image &item:items) indices.Add(item.id);
    Extract *cb=new Extract;
    CMyComPtr<IArchiveExtractCallback> callback=cb;
    cb->task=this;
    cb->items=&items;
    cb->defined=havePassword;
    cb->pass=password;
    RINOK(scan.arc->Archive->Extract(indices.ConstData(),indices.Size(),0,callback))
    if (cb->finished!=items.size()) return E_FAIL;
    havePassword=cb->defined;
    password=cb->pass;
    return S_OK;
  }
};
}

bool CImagePreview::Open(HWND window,IFolderFolder *folder,unsigned index,const UString &name,
    CFolderLink &link,bool outer,CProcess &process)
{
  if (!IsPreviewImage(name)) return false;
  CMyComPtr<IArchiveFolderInternal> internal;
  CAgentFolder *af=NULL;
  if (folder->QueryInterface(IID_IArchiveFolderInternal,(void **)&internal)!=S_OK ||
      !internal || internal->GetAgentFolder(&af)!=S_OK || !af) return false;
  const int real=af->GetRealIndex(index);
  if (real<0) return false;
  const CArc &arc=af->_agentSpec->GetArc();
  const UString exe=ResolveHoneyview();
  if (exe.IsEmpty()) {
    ::MessageBoxW(window,Tr(L"找不到 Honeyview。请在“工具 → 选项 → 预览”中指定 Honeyview.exe。",
        L"Honeyview was not found. Select Honeyview.exe in Tools > Options > Preview."),L"NSFW-Zip",MB_ICONWARNING);
    return true;
  }
  UString path;
  if (outer && !link.IsVirtual && arc.GetItem_Path((UInt32)real,path)==S_OK) {
    const UString target=HoneyviewTarget(fs2us(link.FilePath),path);
    if (!target.IsEmpty()) {
      LaunchHoneyview(window,process,exe,target);
      return true;
    }
  }
  ImageScan scan;
  scan.WaitMode=true;
  scan.arc=&arc;
  scan.selected=(UInt32)real;
  scan.havePassword=link.UsePassword;
  if (scan.Create(UString(Tr(L"统计预览图片",L"Counting images for preview")),window)!=S_OK) {
    ::MessageBoxW(window,Tr(L"无法统计预览图片。",L"Cannot count images for preview."),L"NSFW-Zip",MB_ICONERROR);
    return true;
  }
  if (scan.Result!=S_OK) return true;
  wstring msg=Tr(L"Honeyview 无法直接打开此压缩包。\n",L"Honeyview cannot open this archive directly.\n");
  msg+=scan.Summary();
  if (scan.skippedLocked)
    msg+=Tr(L"\n未解锁的加密图片将跳过。",L"\nLocked images will be skipped.");
  msg+=Tr(L"\n\n临时图片以明文保存，包括解密后的图片。请在看图期间保持文件管理器打开。"
          L"\n关闭 Honeyview 后会清理临时文件。复用已有窗口时，可能要等到文件管理器退出才会清理。"
          L"\n\n是否继续？",
          L"\n\nTemporary files are stored unencrypted, including any decrypted images. "
          L"Keep the file manager open while viewing.\nTemporary files are removed when Honeyview closes. "
          L"If it reuses a window, files may remain until the file manager exits.\n\nContinue?");
  if (::MessageBoxW(window,msg.c_str(),L"NSFW-Zip",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)
    return true;
  if (!directory.Create(FTEXT("NZi"))) {
    ::MessageBoxW(window,Tr(L"无法创建临时预览目录。",L"Cannot create a temporary image folder."),L"NSFW-Zip",MB_ICONERROR);
    return true;
  }
  Prepare prep(scan);
  // Keep the archive path in the file manager title while the progress window runs.
  prep.WaitMode=true;
  prep.folder=directory.GetPath().Ptr();
  prep.password=link.Password;
  prep.passwordContext=link.GetPasswordContext();
  if (prep.Create(UString(Tr(L"准备图片预览",L"Preparing image preview")),window)!=S_OK) {
    ::MessageBoxW(window,Tr(L"无法启动图片预览。",L"Cannot start image preview."),L"NSFW-Zip",MB_ICONERROR);
    return true;
  }
  if (prep.Result!=S_OK) return true;
  link.UsePassword=prep.havePassword;
  link.Password=prep.password;
  link.PasswordCP=prep.passwordContext.cp;
  if (!LaunchHoneyview(window,process,exe,prep.first)) return true;
  selected=us2fs(prep.first);
  return true;
}
