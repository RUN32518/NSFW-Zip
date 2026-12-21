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

static bool HasExt(const wchar_t *name, const wchar_t *list)
{
  const wchar_t *dot=wcsrchr(name,L'.');
  if (!dot || !dot[1] || wcslen(dot)>8) return false;
  wstring key=L" ";
  for (++dot; *dot; ++dot) {
    wchar_t c=*dot;
    if (c>=L'A' && c<=L'Z') c=(wchar_t)(c+32);
    if ((c<L'a'||c>L'z') && (c<L'0'||c>L'9')) return false;
    key+=c;
  }
  key+=L" ";
  return wcsstr(list,key.c_str())!=NULL;
}
static bool IsImage(const wchar_t *name)
{
  return HasExt(name,L" jpg jpeg jpe jfif png apng gif bmp dib webp tif tiff ico avif heic heif jxl jp2 j2k jxr tga psd dds pcx dng cr2 cr3 nef arw raf orf rw2 pef ");
}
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
  if (NDesk::Read(L"UseImageViewer")) {
    const UString manual=NDesk::ViewerPath();
    if (NDesk::IsHoneyview(manual)) return manual;
  }
  return NDesk::FindHoneyview();
}

// Honeyview prompts for its own password, including when the names are
// encrypted. Only the archive and entry paths belong on the command line.
static UString HoneyviewTarget(const UString &source, UString path)
{
  if (!HasExt(source,L" zip cbz rar cbr 7z lzh tar ") || path.IsEmpty() ||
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

class Prepare Z7_final: public CProgressThreadVirt
{
public:
  const CArc *arc;
  UInt32 selected;
  wstring folder;
  UString first;
  UString password;
  bool havePassword;
  bool includeLocked;
  HRESULT ProcessVirt() Z7_override
  {
    UInt32 count=0;
    RINOK(arc->Archive->GetNumberOfItems(&count))
    std::vector<Image> items;
    UInt64 total=0;
    bool found=false;
    for (UInt32 i=0;i<count;i++) {
      if ((i&255)==0) {RINOK(Sync.CheckStop())}
      UString path;
      RINOK(arc->GetItem_Path(i,path))
      if (!IsImage(path) || !IsFile(arc->Archive,i)) continue;
      // Do not unlock unrelated encrypted entries to preview a public image.
      bool locked=false;
      RINOK(Archive_GetItemBoolProp(arc->Archive,i,kpidEncrypted,locked))
      if (locked && !includeLocked) continue;
      bool defined=false;
      UInt64 size=0;
      RINOK(arc->GetItem_Size(i,size,defined))
      if (!defined || size>~(UInt64)0-total) return E_FAIL;
      total+=size;
      if (i==selected) found=true;
      items.push_back({i,size,path.Ptr(),wstring()});
    }
    if (!found) return E_FAIL;
    ULARGE_INTEGER available;
    if (!GetDiskFreeSpaceExW(folder.c_str(),&available,NULL,NULL) || total>available.QuadPart)
      return HRESULT_FROM_WIN32(ERROR_DISK_FULL);
    if (total>((UInt64)512<<20) || items.size()>5000) {
      WaitCreating();
      wchar_t msg[256];
      swprintf_s(msg,L"%u %s · %.1f MB\n%s",(unsigned)items.size(),Tr(L"张图片",L"images"),
          (double)total/1048576,Tr(L"继续准备临时预览文件吗？",L"Prepare temporary previews?"));
      if (::MessageBoxW(*this,msg,L"NSFW-Zip",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)
        return E_ABORT;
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
      if (item.id==selected) first=item.local.c_str();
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
    RINOK(arc->Archive->Extract(indices.ConstData(),indices.Size(),0,callback))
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
  if (!IsImage(name)) return false;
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
  if (::MessageBoxW(window,Tr(L"无法直接将此压缩包交给 Honeyview。要将包内图片提取到临时目录吗？加密图片会以明文暂存。",
      L"Cannot open this archive directly in Honeyview. Extract images to a temporary folder? Decrypted images will be stored there."),
      L"NSFW-Zip",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) return true;
  bool encrypted=false;
  if (Archive_GetItemBoolProp(arc.Archive,(UInt32)real,kpidEncrypted,encrypted)!=S_OK) return true;
  if (!directory.Create(FTEXT("NZi"))) {
    ::MessageBoxW(window,Tr(L"无法创建临时预览目录。",L"Cannot create a temporary image folder."),L"NSFW-Zip",MB_ICONERROR);
    return true;
  }
  Prepare prep;
  // Keep the archive path in the file manager title while the progress window runs.
  prep.WaitMode=true;
  prep.arc=&arc;
  prep.selected=(UInt32)real;
  prep.folder=directory.GetPath().Ptr();
  prep.havePassword=link.UsePassword;
  prep.includeLocked=encrypted || link.UsePassword;
  prep.password=link.Password;
  if (prep.Create(UString(Tr(L"准备图片预览",L"Preparing image preview")),window)!=S_OK) {
    ::MessageBoxW(window,Tr(L"无法启动图片预览。",L"Cannot start image preview."),L"NSFW-Zip",MB_ICONERROR);
    return true;
  }
  if (prep.Result!=S_OK) return true;
  link.UsePassword=prep.havePassword;
  link.Password=prep.password;
  if (!LaunchHoneyview(window,process,exe,prep.first)) return true;
  selected=us2fs(prep.first);
  return true;
}
