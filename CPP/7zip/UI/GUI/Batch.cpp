#include "StdAfx.h"
#pragma warning(push,3)
#include <string>
#include <vector>
#include <algorithm>
#include <shlobj.h>
#include <shobjidl.h>
#include "../../../Windows/ErrorMsg.h"
#include "../../../Windows/FileDir.h"
#include "../FileManager/Desktop.h"
#include "Batch.h"
#include "PlannedExtract.h"

namespace NBatch {
using namespace std;
using NDesk::Tr;
using namespace NWindows;
static wstring Lower(wstring s) {
  if (!s.empty()) CharLowerBuffW(&s[0],(DWORD)s.size());
  return s;
}
static wstring Parent(const wstring &s) {
  return s.substr(0,s.rfind(L'\\')+1);
}
static bool Ends(const wstring &s,const wchar_t *suffix) {
  size_t n=wcslen(suffix);
  return s.size()>=n && s.compare(s.size()-n,n,suffix)==0;
}
static bool Digits(const wstring &s) {
  return !s.empty() && s.size()<=8 && s.find_first_not_of(L"0123456789")==wstring::npos;
}
// Identify likely continuations only for scheduling and diagnostics.
// The deletion list comes exclusively from handles used by the archive engine.
static wstring First(const wstring &name) {
  wstring s=Lower(name);
  size_t pos=s.rfind(L'.');
  if (pos==wstring::npos || pos<s.rfind(L'\\')) return {};
  wstring ext=s.substr(pos+1), base=s.substr(0,pos);
  if (ext==L"rar") {
    size_t p=base.rfind(L".part");
    if (p!=wstring::npos && p>base.rfind(L'\\')) {
      wstring n=base.substr(p+5);
      if (Digits(n) && _wtoi(n.c_str())>1)
        return name.substr(0,p+5)+wstring(n.size()-1,L'0')+L"1.rar";
    }
  }
  if (ext.size()>=3 && Digits(ext) && _wtoi(ext.c_str())>1)
    return name.substr(0,pos+1)+wstring(ext.size()-1,L'0')+L"1";
  if (ext.size()>=3 && Digits(ext.substr(1))) {
    if (ext[0]==L'z') return name.substr(0,pos)+L".zip";
    if (ext[0]==L'r') return name.substr(0,pos)+L".rar";
  }
  return {};
}

UString Leader(const UString &path) {
  return First(path.Ptr()).c_str();
}

struct Source {
  wstring path;
  BY_HANDLE_FILE_INFORMATION stamp={};
  bool valid=false;
  explicit Source(const wstring &p):path(p) {
    HANDLE h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
        NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h!=INVALID_HANDLE_VALUE) {
      valid=GetFileInformationByHandle(h,&stamp) && !(stamp.dwFileAttributes&
        (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_READONLY))
        && (stamp.nFileIndexHigh || stamp.nFileIndexLow);
      CloseHandle(h);
    }
  }
  DWORD Lock(HANDLE &h) const {
    h=INVALID_HANDLE_VALUE;
    if (!valid) return ERROR_ACCESS_DENIED;
    h=CreateFileW(path.c_str(),DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_DELETE,
        NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h==INVALID_HANDLE_VALUE) return GetLastError();
    BY_HANDLE_FILE_INFORMATION now;
    if (!GetFileInformationByHandle(h,&now)) return GetLastError();
    if (now.dwVolumeSerialNumber!=stamp.dwVolumeSerialNumber || now.nFileIndexHigh!=stamp.nFileIndexHigh ||
        now.nFileIndexLow!=stamp.nFileIndexLow || CompareFileTime(&now.ftCreationTime,&stamp.ftCreationTime) ||
        CompareFileTime(&now.ftLastWriteTime,&stamp.ftLastWriteTime) || now.nFileSizeHigh!=stamp.nFileSizeHigh ||
        now.nFileSizeLow!=stamp.nFileSizeLow || (now.dwFileAttributes&(FILE_ATTRIBUTE_READONLY|FILE_ATTRIBUTE_REPARSE_POINT)))
      return ERROR_FILE_INVALID;
    return 0;
  }
};

static DWORD Setting(HKEY hive,const wstring &key,const wchar_t *value,DWORD fallback=0) {
  HKEY h;
  LONG r=RegOpenKeyExW(hive,key.c_str(),0,KEY_QUERY_VALUE,&h);
  if (r==ERROR_FILE_NOT_FOUND || r==ERROR_PATH_NOT_FOUND) return fallback;
  if (r) return 1;
  DWORD type,n=sizeof(DWORD),v;
  r=RegQueryValueExW(h,value,NULL,&type,(BYTE*)&v,&n);
  RegCloseKey(h);
  if (r==ERROR_FILE_NOT_FOUND) return fallback;
  return (!r && n==sizeof(v) && type==REG_DWORD)?v:1;
}

static HRESULT CanRecycle(const Source &file,UInt64 total) {
  const wstring &path=file.path;
  if (path.size()>=MAX_PATH || path.size()<3 || path[1]!=L':' || GetDriveTypeW(path.substr(0,3).c_str())!=DRIVE_FIXED)
    return E_NOTIMPL;
  SHQUERYRBINFO info={};
  info.cbSize=sizeof(info);
  if (FAILED(SHQueryRecycleBinW(path.substr(0,3).c_str(),&info))) return E_ACCESSDENIED;
  const wchar_t *policy=L"Software\\Microsoft\\Windows\\CurrentVersion\\Policies\\Explorer";
  if (Setting(HKEY_CURRENT_USER,policy,L"NoRecycleFiles") || Setting(HKEY_LOCAL_MACHINE,policy,L"NoRecycleFiles"))
    return E_ACCESSDENIED;
  wchar_t mount[MAX_PATH],volume[MAX_PATH];
  if (!GetVolumePathNameW(path.c_str(),mount,MAX_PATH) || mount[0]!=path[0] || wcslen(mount)!=3 ||
      !GetVolumeNameForVolumeMountPointW(mount,volume,MAX_PATH)) return E_NOTIMPL;
  wchar_t *guid=wcschr(volume,L'{'), *end=wcschr(volume,L'}');
  if (!guid || !end || end<guid) return E_NOTIMPL;
  end[1]=0;
  const wstring base=L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\BitBucket";
  const wstring key=base+L"\\Volume\\"+guid;
  if (Setting(HKEY_CURRENT_USER,key,L"NukeOnDelete",Setting(HKEY_CURRENT_USER,base,L"NukeOnDelete")))
    return E_ACCESSDENIED;
  const DWORD capacity=Setting(HKEY_CURRENT_USER,key,L"MaxCapacity",MAXDWORD);
  if (!capacity || total>((UInt64)capacity<<20)) return HRESULT_FROM_WIN32(ERROR_DISK_FULL);
  return S_OK;
}
static HRESULT Recycle(const wstring &path) {
  // Use FOFX_RECYCLEONDELETE and FOFX_EARLYFAILURE. No permanent fallback.
  HRESULT init=CoInitializeEx(NULL,COINIT_APARTMENTTHREADED);
  if (FAILED(init)) return init;
  struct Apartment { ~Apartment(){CoUninitialize();} } apartment;
  CMyComPtr<IFileOperation> op;
  RINOK(CoCreateInstance(CLSID_FileOperation,NULL,CLSCTX_INPROC_SERVER,IID_IFileOperation,(void**)&op))
  CMyComPtr<IShellItem> item;
  typedef HRESULT(WINAPI *CreateItem)(PCWSTR,IBindCtx*,REFIID,void**);
  const CreateItem create=Z7_GET_PROC_ADDRESS(CreateItem,GetModuleHandleW(L"shell32.dll"),"SHCreateItemFromParsingName");
  if (!create) return E_NOTIMPL;
  RINOK(create(path.c_str(),NULL,IID_IShellItem,(void**)&item))
  RINOK(op->SetOperationFlags(FOF_SILENT|FOF_NOCONFIRMATION|FOF_NOERRORUI|0x00080000|0x00100000))
  RINOK(op->DeleteItem(item,NULL))
  RINOK(op->PerformOperations())
  BOOL aborted=TRUE;
  RINOK(op->GetAnyOperationsAborted(&aborted))
  if (aborted || GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) return E_FAIL;
  return GetLastError()==ERROR_FILE_NOT_FOUND ? S_OK:E_FAIL;
}

static HRESULT RemoveGroup(const vector<Source> &files,bool permanent,unsigned &removed,wstring &failed) {
  if (!permanent) {
    UInt64 total=0;
    for (const auto &file:files) {
      failed=file.path;
      total+=((UInt64)file.stamp.nFileSizeHigh<<32)|file.stamp.nFileSizeLow;
      RINOK(CanRecycle(file,total))
    }
  }
  // A single deadline covers all volumes and all sharing violations.
  DWORD start=GetTickCount();
  for (;;) {
    struct Locks {
      vector<HANDLE> handles;
      ~Locks() { for (HANDLE h:handles) if (h!=INVALID_HANDLE_VALUE) CloseHandle(h); }
    } locks;
    DWORD err=0;
    for (size_t i=removed;i<files.size();++i) {
      failed=files[i].path;
      HANDLE h;
      err=files[i].Lock(h);
      locks.handles.push_back(h);
      if (err) break;
    }
    if (!err) {
      typedef BOOL(WINAPI *SetInfo)(HANDLE,int,void*,DWORD);
      const SetInfo set=Z7_GET_PROC_ADDRESS(SetInfo,GetModuleHandleW(L"kernel32.dll"),"SetFileInformationByHandle");
      size_t offset=0;
      for (;removed<files.size();++removed,++offset) {
        failed=files[removed].path;
        if (!permanent) {
          // Recycle is path based. Recheck identity immediately before the shell call.
          HANDLE h;
          err=files[removed].Lock(h);
          if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
          if (err) break;
          HRESULT hr=Recycle(failed);
          if (hr==HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) || hr==HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION)) {
            err=HRESULT_CODE(hr); break;
          }
          if (hr!=S_OK) return hr;
        } else {
          BOOL yes=TRUE;
          if (!set) return E_NOTIMPL;
          if (!set(locks.handles[offset],4,&yes,sizeof(yes))) { err=GetLastError();break; }
        }
        CloseHandle(locks.handles[offset]);
        locks.handles[offset]=INVALID_HANDLE_VALUE;
      }
      if (!err) return S_OK;
    }
    const DWORD elapsed=GetTickCount()-start;
    if ((err!=ERROR_SHARING_VIOLATION && err!=ERROR_LOCK_VIOLATION) || elapsed>=2000)
      return HRESULT_FROM_WIN32(err);
    for (HANDLE h:locks.handles) if (h!=INVALID_HANDLE_VALUE) CloseHandle(h);
    locks.handles.clear();
    Sleep(elapsed>1800?2000-elapsed:200);
  }
}

struct Jobs::State {
  const CExtractOptions &opt;
  vector<unsigned> order;
  vector<wstring> paths;
  vector<Source> group;
  wstring primary,common,actual,tar;
  NFile::NDir::CTempDir temp;
  bool allowed=true,same=true;
  unsigned started=0,done=0,deleted=0,blocked=0;
  explicit State(const CExtractOptions &o):opt(o){}
  void Clear() {
    if (!tar.empty()) { NFile::NDir::DeleteFileAlways(tar.c_str());tar.clear(); }
    temp.Remove();
  }
  ~State(){Clear();}
};

Jobs::Jobs(const UStringVector &paths,const CExtractOptions &o):state(new State(o)) {
  FOR_VECTOR(i,paths) state->paths.push_back(paths[i].Ptr());
  for (unsigned pass=0;pass<2;pass++)
    FOR_VECTOR(i,paths) if (First(state->paths[i]).empty()==(pass==0)) state->order.push_back(i);
}
Jobs::~Jobs(){delete state;}
unsigned Jobs::Index(unsigned pos) const { return state->order.empty()?pos:state->order[pos]; }

bool Jobs::Begin(unsigned index,UString &errors) {
  auto &s=*state;
  s.Clear();
  s.started++;
  if (!errors.IsEmpty() && errors.Back()!=L'\n') errors.Add_LF();
  s.opt.ActualFolder.Empty();
  s.opt.OutputBase.Empty();
  s.opt.CompoundName.Empty();
  s.allowed=true;
  s.group.clear();
  if (s.opt.StdInMode) return true;
  s.primary=s.paths[index];
  wstring leader=First(s.primary);
  if (!leader.empty() && !s.opt.TestMode) {
    errors+=Tr(L"请从首卷开始，或检查是否缺卷",L"Start from the first volume or check missing volumes");
    errors+=L"\n";errors+=s.primary.c_str();errors+=L"\n";errors+=leader.c_str();errors.Add_LF();
    return false;
  }
  if (s.opt.DeleteSource) s.group.emplace_back(s.primary);
  return true;
}

void Jobs::OpenFailed(UString &errors) {
  if (!errors.IsEmpty() && errors.Back()!=L'\n') errors.Add_LF();
  errors+=Tr(L"无法打开压缩包，请检查文件是否缺失、缺卷或损坏",L"Cannot open archive. Check for missing files, missing volumes or damage");
  errors.Add_LF(); errors+=state->primary.c_str(); errors.Add_LF();
}
void Jobs::Volumes(const CArchiveLink &link) {
  State &s=*state;
  if (!s.opt.DeleteSource || s.opt.StdInMode) return;
  while (s.group.size()>1) s.group.pop_back();
  FOR_VECTOR(i,link.VolumePaths) {
    wstring p=link.VolumePaths[i].Ptr();
    if (Lower(p)==Lower(s.primary)) continue;
    if (Lower(First(p))!=Lower(s.primary)) { s.allowed=false; continue; }
    bool duplicate=false;
    for (auto &v:s.group) if (Lower(v.path)==Lower(p)) duplicate=true;
    if (!duplicate) s.group.emplace_back(p);
  }
  FOR_VECTOR(i,link.Arcs)
    if (link.Arcs[i].ErrorInfo.IsThereErrorOrWarning()) s.allowed=false;
}

HRESULT Jobs::Expand(const CArchiveLink &outer,CArchiveLink &inner,COpenOptions &open,
    IOpenCallbackUI *callback,IFolderArchiveExtractCallback *ui,CArchiveExtractCallback *ecs,UString &error) {
  auto &s=*state;
  if (s.opt.StdInMode || s.opt.TestMode) return S_OK;
  const wstring name=s.primary.substr(s.primary.rfind(L'\\')+1),lower=Lower(name);
  const CArc &arc=outer.Arcs.Back();
  auto format=[&](const CArc &a,const char *type) {
    return a.FormatIndex>=0 && open.codecs->Formats[(unsigned)a.FormatIndex].Name.IsEqualTo_Ascii_NoCase(type);
  };
  // A split wrapper alone is not proof that a .7z.001/.zip.001 set is complete.
  if (format(arc,"Split") && (Ends(lower,L".7z.001") || Ends(lower,L".zip.001"))) {
    error=Tr(L"缺卷或分卷内容无效",L"Missing or invalid volumes"); return E_FAIL;
  }
  if (format(arc,"Split")) s.allowed=false;
  for (const auto ext:{L".tar.gz",L".tar.bz2",L".tar.xz",L".tgz",L".tbz2",L".txz"}) {
    if (!Ends(lower,ext)) continue;
    if (!format(arc,"gzip") && !format(arc,"bzip2") && !format(arc,"xz")) return S_OK;
    s.opt.CompoundName=name.substr(0,name.size()-wcslen(ext)).c_str();
    if (!s.temp.Create(L"NSFW-Tar")) return GetLastError_noZero_HRESULT();
    s.tar=wstring(s.temp.GetPath().Ptr())+L"\\content.tar";
    HRESULT hr=NPlan::DecodeTar(arc,s.temp.GetPath(),s.opt,ui,ecs);
    if (hr!=S_OK) return hr;
    COpenOptions op=open;
    op.filePath=s.tar.c_str();
    op.callback=NULL; op.callbackSpec=NULL; op.stream=NULL;
    hr=inner.Open_Strict(op,callback);
    if (hr!=S_OK || inner.Arcs.IsEmpty() || !format(inner.Arcs.Back(),"tar") ||
        inner.Arcs.Back().ErrorInfo.IsThereErrorOrWarning()) {
      error=Tr(L"内部 TAR 无效",L"Invalid inner TAR");
      return hr==E_ABORT?hr:E_FAIL;
    }
    break;
  }
  return S_OK;
}

bool Jobs::Finish(bool complete,UString &errors) {
  auto &s=*state;
  if (!errors.IsEmpty() && errors.Back()!=L'\n') errors.Add_LF();
  if (!complete) {
    if (s.opt.DeleteSource) {
      errors+=Tr(L"解压不完整，已保留源文件",L"Incomplete extraction, source retained");
      errors+=L"\n";errors+=s.primary.c_str();errors.Add_LF();
    }
    return true;
  }
  ++s.done;
  s.actual=s.opt.ActualFolder.Ptr();
  while (s.actual.size()>3 && s.actual.back()==L'\\') s.actual.pop_back();
  wstring base=s.opt.OutputBase.Ptr();
  while (base.size()>3 && base.back()==L'\\') base.pop_back();
  if (s.done==1) s.common=base;
  else if (Lower(base)!=Lower(s.common)) s.same=false;
  if (!s.opt.DeleteSource) return true;
  unsigned removed=0;
  wstring failed=s.primary;
  const bool permanent=NDesk::Read(L"PermanentDelete")==1;
  HRESULT hr=s.allowed && !s.group.empty()?RemoveGroup(s.group,permanent,removed,failed):E_ACCESSDENIED;
  if (hr==S_OK) { ++s.deleted; return true; }
  ++s.blocked;
  errors+=Tr(L"解压成功，源文件未全部删除",L"Extracted, source removal incomplete");
  errors+=L"\n";errors+=failed.c_str();errors+=L"\n";
  if (!s.allowed) errors+=Tr(L"存在校验警告或无法确认完整分卷组",L"Archive warning or unconfirmed volume set");
  else if (hr==HRESULT_FROM_WIN32(ERROR_SHARING_VIOLATION) || hr==HRESULT_FROM_WIN32(ERROR_LOCK_VIOLATION))
    errors+=Tr(L"源文件被占用，已停止重试",L"Source in use. Stopped retrying");
  else if (!permanent && hr==E_NOTIMPL)
    errors+=Tr(L"回收站不可用",L"Recycle Bin unavailable");
  else errors+=NError::MyFormatMessage(hr);
  errors.Add_LF();
  for (unsigned i=0;i<s.group.size();i++) {
    errors+=i<removed?Tr(L"已删除  ",L"Removed  "):Tr(L"保留  ",L"Retained  ");
    errors+=s.group[i].path.c_str();errors.Add_LF();
  }
  return false;
}
void Jobs::Report(UString &errors) {
  auto &s=*state;
  if (!errors.IsEmpty() && errors.Back()!=L'\n') errors.Add_LF();
  if (s.opt.DeleteSource && (!errors.IsEmpty() || s.done!=s.started)) {
    errors+=Tr(L"任务 ",L"Tasks "); errors.Add_UInt32(s.started);
    errors+=Tr(L"  解压成功 ",L"  Extracted ");errors.Add_UInt32(s.done);
    errors+=Tr(L"  删除成功 ",L"  Removed ");errors.Add_UInt32(s.deleted);
    errors+=Tr(L"  删除失败 ",L"  Removal failed ");errors.Add_UInt32(s.blocked);errors.Add_LF();
  }
  if (s.done && s.done==s.started && s.same && !s.opt.TestMode && NDesk::Read(L"OpenOutput")==1) {
    const wstring &dir=s.done==1?s.actual:s.common;
    if (!dir.empty() && NFile::NFind::DoesDirExist(dir.c_str()))
      ShellExecuteW(NULL,L"open",dir.c_str(),NULL,NULL,SW_SHOWNORMAL);
  }
}
}
#pragma warning(pop)
