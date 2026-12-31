#include "StdAfx.h"
#pragma warning(push,3)
#include <commctrl.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include "Desktop.h"
#include "../../../Windows/Handle.h"
#include "../../../Windows/PortableSettings.h"

namespace NDesk {
using std::wstring;
using std::vector;
struct Record {
  wstring fields[3];
  bool operator==(const Record &r) const {
    return fields[0]==r.fields[0] && fields[1]==r.fields[1] && fields[2]==r.fields[2];
  }
};
using Records = vector<Record>;

static wstring Path() {
  wchar_t buf[MAX_PATH];
#ifdef NSFWZIP_PORTABLE
  return NPortable::ConfigFile(buf,L"Passwords.dat") ? wstring(buf) : wstring();
#else
  if (FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,buf))) return {};
  const wstring dir=wstring(buf)+L"\\NSFW-Zip";
  CreateDirectoryW(dir.c_str(),NULL);
  return dir+L"\\Passwords.dat";
#endif
}
struct Blob {
  DATA_BLOB data = {};
  ~Blob() {
    if (data.pbData) {
      SecureZeroMemory(data.pbData,data.cbData);
      LocalFree(data.pbData);
    }
  }
};
// Keep the exact protected bytes as a per-window revision. An absent file
// has an empty revision. Never interpret an unreadable file as an empty vault.
static bool ReadVersion(const wstring &file,CByteBuffer &bytes) {
  bytes.Free();
  if (file.empty()) return false;
  HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
  if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
  NWindows::CHandle reader;
  reader.Attach(h);
  LARGE_INTEGER size;
  if (!GetFileSizeEx(h,&size) || size.QuadPart<=0 || size.QuadPart>16*1024*1024) return false;
  DWORD got=0;
  bytes.Alloc(size.LowPart);
  return ReadFile(h,bytes.NonConstData(),size.LowPart,&got,NULL) && got==size.LowPart;
}
static bool Decode(const CByteBuffer &bytes,Records &list) {
  if (!bytes.Size()) return true;
  DATA_BLOB in={(DWORD)bytes.Size(),bytes.NonConstData()};
  Blob plain;
  if (!CryptUnprotectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&plain.data)
      || plain.data.cbData%sizeof(wchar_t)) return false;
  auto cur=(const wchar_t *)plain.data.pbData;
  auto end=cur+plain.data.cbData/sizeof(wchar_t);
  if (end-cur<4 || wmemcmp(cur,L"NZV1",4)) return false;
  cur+=4;
  while (cur!=end) {
    Record r;
    for (auto &field:r.fields) {
      auto stop=wmemchr(cur,0,end-cur);
      if (!stop) return false;
      field.assign(cur,stop);
      cur=stop+1;
    }
    if (r.fields[1].empty()) return false;
    list.push_back(r);
  }
  return true;
}
static bool Store(const wstring &file,const Records &list) {
  wstring data=L"NZV1";
  for (auto &r:list) for (auto &field:r.fields) {data+=field;data.push_back(0);}
  if (data.size()>8000000) return false;
  DATA_BLOB in={(DWORD)(data.size()*sizeof(wchar_t)),(BYTE*)data.data()};
  Blob cipher;
  BOOL ok=CryptProtectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&cipher.data);
  SecureZeroMemory(in.pbData,in.cbData);
  if (!ok || cipher.data.cbData>16*1024*1024) return false;
  const wstring tmp=file+L"."+std::to_wstring(GetCurrentProcessId())+L".new";
  HANDLE h=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
  if (h==INVALID_HANDLE_VALUE) return false;
  DWORD wrote=0;
  ok=WriteFile(h,cipher.data.pbData,cipher.data.cbData,&wrote,NULL) &&
      wrote==cipher.data.cbData && FlushFileBuffers(h);
  CloseHandle(h);
  if (ok && MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return true;
  DeleteFileW(tmp.c_str());
  return false;
}
static bool ReadSafe(HWND owner,Records &list,CByteBuffer &version) {
  if (ReadVersion(Path(),version) && Decode(version,list)) return true;
  version.Free();
  MessageBoxW(owner,Tr(L"无法读取或解密密码记录。原文件已保留。请使用原 Windows 用户。",L"Cannot read or decrypt the vault. The original file is unchanged. Use the original Windows account."),L"NSFW-Zip",MB_ICONERROR);
  return false;
}
enum class SaveResult { Saved, Changed, Busy, Failed };
static SaveResult SaveVault(const CByteBuffer &version,const Records &list) {
  const wstring file=Path();
  if (file.empty()) return SaveResult::Failed;
  // Serialize the check and replacement, even for two first-time writers.
  // Never lock the data file itself across MoveFileExW.
  const wstring lock=file+L".lock";
  HANDLE h=CreateFileW(lock.c_str(),GENERIC_WRITE|DELETE,0,NULL,CREATE_NEW,
      FILE_ATTRIBUTE_TEMPORARY|FILE_FLAG_DELETE_ON_CLOSE,NULL);
  if (h==INVALID_HANDLE_VALUE) {
    const DWORD err=GetLastError();
    return err==ERROR_FILE_EXISTS || err==ERROR_SHARING_VIOLATION ? SaveResult::Busy : SaveResult::Failed;
  }
  NWindows::CHandle writer;
  writer.Attach(h);
  CByteBuffer current;
  if (!ReadVersion(file,current)) return SaveResult::Failed;
  if (current!=version) return SaveResult::Changed;
  return Store(file,list) ? SaveResult::Saved : SaveResult::Failed;
}

struct VaultState {
  CByteBuffer version;
  Records list;
  int selected=-1;
  bool rendering=false;
  bool modified=false;
  bool Changed() const {
    if (!modified) return false;
    Records original;
    return !Decode(version,original) || original!=list;
  }
};
static void ShowFields(HWND h,const VaultState &state) {
  for (int j=0;j<3;++j)
    SetDlgItemTextW(h,102+j,state.selected<0 ? L"" : state.list[state.selected].fields[j].c_str());
}
static void Render(HWND h,VaultState &state,int sel,bool keepEdit=false) {
  state.rendering=true;
  Records &list=state.list;
  HWND view=GetDlgItem(h,101);
  ListView_DeleteAllItems(view);
  for (int i=0;i<(int)list.size();++i) {
    LVITEMW item={};
    item.iItem=i;item.mask=LVIF_TEXT;
    for (int j=0;j<3;++j) {
      item.iSubItem=j;item.pszText=(LPWSTR)list[i].fields[j].c_str();
      SendMessageW(view,j?LVM_SETITEMW:LVM_INSERTITEMW,0,(LPARAM)&item);
    }
  }
  if (sel>=0 && sel<(int)list.size()) {
    ListView_SetItemState(view,sel,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
    ListView_EnsureVisible(view,sel,FALSE);
  }
  state.selected=sel;
  if (!keepEdit) ShowFields(h,state);
  state.rendering=false;
}
static Record Input(HWND h) {
  Record r;
  for (int j=0;j<3;++j) {
    wchar_t buf[32768];
    GetDlgItemTextW(h,102+j,buf,32768);
    r.fields[j]=buf;
    SecureZeroMemory(buf,sizeof(buf));
  }
  return r;
}
static bool Pending(HWND h,const VaultState &state) {
  const Record input=Input(h);
  return state.selected<0 ? !(input==Record()) : !(input==state.list[state.selected]);
}
static bool ApplyInput(HWND h,VaultState &state,bool add) {
  const Record r=Input(h);
  if (r.fields[1].empty()) {
    MessageBoxW(h,Tr(L"请输入密码。",L"Enter a password."),L"NSFW-Zip",MB_ICONWARNING);
    return false;
  }
  Records &list=state.list;
  for (int k=0;k<(int)list.size();++k) if ((add || state.selected!=k) && list[k]==r) {
    MessageBoxW(h,Tr(L"已有完全相同的记录。",L"This entry already exists."),L"NSFW-Zip",MB_ICONWARNING);
    return false;
  }
  if (add) {
    state.selected=(int)list.size();
    list.push_back(r);
  } else list[state.selected]=r;
  state.modified=true;
  return true;
}
static bool ResolveInput(HWND h,VaultState &state) {
  const bool add=state.selected<0;
  const int answer=MessageBoxW(h,add ?
      Tr(L"将输入的内容添加为新记录吗？\n选择“否”放弃输入，选择“取消”继续编辑。",
         L"Add a new entry?\nChoose No to discard the input or Cancel to keep editing.") :
      Tr(L"将修改应用到所选记录吗？\n选择“否”放弃修改。若要另存为新记录，请选择“取消”，然后点击“添加”。",
         L"Update the selected entry?\nChoose No to discard the edit. To create a separate entry, choose Cancel and then Add."),
      L"NSFW-Zip",MB_YESNOCANCEL|MB_ICONQUESTION|MB_DEFBUTTON3);
  if (answer==IDNO) { ShowFields(h,state); return true; }
  return answer==IDYES && ApplyInput(h,state,add);
}
static const UINT kSelectionChanged=WM_APP+1;
static INT_PTR CALLBACK VaultProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
  if (msg==WM_INITDIALOG) {
    SetWindowLongPtrW(h,DWLP_USER,lp);
    SetWindowTextW(h,Tr(L"NSFW-Zip - 密码管理器",L"NSFW-Zip - Password Manager"));
    HWND view=GetDlgItem(h,101);
    ListView_SetExtendedListViewStyle(view,LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
    RECT rc;GetClientRect(view,&rc);
    int id=111;
    for (auto s:{Tr(L"名称",L"Name"),Tr(L"密码",L"Password"),Tr(L"备注",L"Note")}) {
      const wstring caption = wstring(s) + Tr(L"：", L":");
      SetDlgItemTextW(h,id,caption.c_str());
      LVCOLUMNW col={};col.mask=LVCF_WIDTH|LVCF_TEXT;col.cx=(rc.right-GetSystemMetrics(SM_CXVSCROLL))/3;col.pszText=(LPWSTR)s;
      SendMessageW(view,LVM_INSERTCOLUMNW,id++-111,(LPARAM)&col);
    }
    id=105;
    for (auto s:{Tr(L"添加",L"Add"),Tr(L"修改",L"Update"),Tr(L"删除",L"Delete"),Tr(L"上移",L"Up"),Tr(L"下移",L"Down")})
      SetDlgItemTextW(h,id++,s);
    SetDlgItemTextW(h,IDOK,Tr(L"确定",L"OK"));
    SetDlgItemTextW(h,IDCANCEL,Tr(L"取消",L"Cancel"));
    Render(h,*(VaultState*)lp,-1);
    return TRUE;
  }
  auto ptr=(VaultState*)GetWindowLongPtrW(h,DWLP_USER);
  if (!ptr) return FALSE;
  VaultState &state=*ptr;
  if (msg==WM_NOTIFY && ((NMHDR*)lp)->idFrom==101 && ((NMHDR*)lp)->code==LVN_ITEMCHANGED) {
    auto *m=(NMLISTVIEW*)lp;
    // Wait for the single-selection list to finish deselecting the old row.
    if (!state.rendering && ((m->uNewState^m->uOldState)&LVIS_SELECTED))
      PostMessageW(h,kSelectionChanged,0,0);
    return FALSE;
  }
  if (msg!=WM_COMMAND && msg!=WM_CLOSE && msg!=kSelectionChanged) return FALSE;
  const int id=msg==WM_CLOSE ? IDCANCEL : LOWORD(wp);
  if (msg==WM_COMMAND && id!=IDOK && id!=IDCANCEL && (id<105 || id>109)) return FALSE;
  if (!IsWindowEnabled(h) || state.rendering) return TRUE;
  if (id==IDCANCEL) {
    if ((Pending(h,state) || state.Changed()) && MessageBoxW(h,
        Tr(L"放弃本次未保存的输入和列表修改，关闭密码管理器吗？",
           L"Discard all unsaved input and list changes and close Password Manager?"),
        L"NSFW-Zip",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) return TRUE;
    EndDialog(h,0);
    return TRUE;
  }
  HWND view=GetDlgItem(h,101);
  const int sel=ListView_GetNextItem(view,-1,LVNI_SELECTED);
  if (sel!=state.selected) {
    if (Pending(h,state)) {
      // Keep the record being edited highlighted while asking about it.
      state.rendering=true;
      ListView_SetItemState(view,-1,0,LVIS_SELECTED|LVIS_FOCUSED);
      if (state.selected>=0)
        ListView_SetItemState(view,state.selected,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
      state.rendering=false;
      if (!ResolveInput(h,state)) {
        SetFocus(view);
        return TRUE;
      }
      Render(h,state,sel);
    } else {
      state.selected=sel;
      ShowFields(h,state);
    }
  }
  if (msg==kSelectionChanged) return TRUE;
  if (id==IDOK) {
    if (Pending(h,state)) {
      if (!ResolveInput(h,state)) return TRUE;
      Render(h,state,state.selected);
    }
    const SaveResult result=state.Changed()?SaveVault(state.version,state.list):SaveResult::Saved;
    if (result==SaveResult::Saved) EndDialog(h,1);
    else if (result==SaveResult::Changed)
      MessageBoxW(h,Tr(L"密码库已在其他窗口更改。本次修改未保存。请保留需要的编辑内容，重新打开密码管理器后再修改。",
          L"The vault changed in another window. Your changes were not saved. Keep any edits you need, then reopen Password Manager and reapply them."),L"NSFW-Zip",MB_ICONWARNING);
    else if (result==SaveResult::Busy)
      MessageBoxW(h,Tr(L"密码库正在写入，请稍后重试。",L"The vault is busy. Please try again."),L"NSFW-Zip",MB_ICONWARNING);
    else MessageBoxW(h,Tr(L"密码记录未保存。请检查文件和目录的读写权限。",L"Vault not saved. Check file and folder permissions."),L"NSFW-Zip",MB_ICONERROR);
    return TRUE;
  }
  if (id!=105 && sel<0) return TRUE;
  if (id==105 || id==106) {
    if (ApplyInput(h,state,id==105)) Render(h,state,state.selected);
  } else if (id==107) {
    if (Pending(h,state) && MessageBoxW(h,Tr(L"删除所选记录并放弃当前输入吗？",
        L"Delete the selected entry and discard the current edit?"),L"NSFW-Zip",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)
      return TRUE;
    state.list.erase(state.list.begin()+sel);
    state.modified=true;
    Render(h,state,-1);
  } else {
    const int j=sel+(id==108?-1:1);
    if (j>=0 && j<(int)state.list.size()) {
      std::swap(state.list[sel],state.list[j]);
      state.modified=true;
      Render(h,state,j,true);
    }
  }
  return TRUE;
}
void Manager(HWND owner) {
  VaultState state;
  if (ReadSafe(owner,state.list,state.version))
    DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(IDD_VAULT),owner,VaultProc,(LPARAM)&state);
}
HWND EditOf(HWND box) { return FindWindowExW(box,NULL,L"Edit",NULL); }
bool DrawPassword(const DRAWITEMSTRUCT &item) {
  if (item.itemID==(UINT)-1) return true;
  HWND box=item.hwndItem;
  int n=(int)SendMessageW(box,CB_GETLBTEXTLEN,item.itemID,0);
  if (n<0) return false;
  vector<wchar_t> text((size_t)n+1);
  SendMessageW(box,CB_GETLBTEXT,item.itemID,(LPARAM)text.data());
  const bool selected=(item.itemState&ODS_SELECTED)!=0;
  HDC dc=item.hDC;
  const int saved=SaveDC(dc);
  SetBkMode(dc,TRANSPARENT);
  SetTextColor(dc,GetSysColor(selected?COLOR_HIGHLIGHTTEXT:COLOR_WINDOWTEXT));
  FillRect(dc,&item.rcItem,GetSysColorBrush(selected?COLOR_HIGHLIGHT:COLOR_WINDOW));
  RECT r=item.rcItem;
  r.left+=4;
  const UINT flags=DT_LEFT|DT_NOPREFIX|DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS;
  const int split=(int)item.itemData;
  if (split>0 && split<n) {
    r.right=r.left+(r.right-r.left)/2-4;
    DrawTextW(dc,text.data(),split,&r,flags);
    r.left=r.right+8;
    r.right=item.rcItem.right;
    DrawTextW(dc,text.data()+split+1,n-split-1,&r,flags);
  } else DrawTextW(dc,text.data(),n,&r,flags);
  if (item.itemState&ODS_FOCUS) DrawFocusRect(dc,&item.rcItem);
  RestoreDC(dc,saved);
  return true;
}
static void Populate(HWND box,const Records &list) {
  SendMessageW(box,CB_RESETCONTENT,0,0);
  for (size_t i=0;i<list.size();++i) {
    const Record &r=list[i];
    wstring label=r.fields[0].empty()?r.fields[1]:r.fields[0];
    const size_t split=label.size();
    if (!r.fields[2].empty()) label+=L"\t"+r.fields[2];
    const LRESULT index=SendMessageW(box,CB_ADDSTRING,0,(LPARAM)label.c_str());
    if (index!=(LRESULT)i || SendMessageW(box,CB_SETITEMDATA,index,(LPARAM)split)==CB_ERR) {
      SendMessageW(box,CB_RESETCONTENT,0,0);
      break;
    }
  }
  SendMessageW(box,CB_SETDROPPEDWIDTH,400,0);
  SendMessageW(box,CB_SETCURSEL,(WPARAM)-1,0);
}
void FillPasswords(HWND box,CByteBuffer &version) {
  Records list;
  UString previous;
  HWND edit=EditOf(box);
  const int n=GetWindowTextLengthW(edit);
  GetWindowTextW(edit,previous.GetBuf((unsigned)n),n+1);
  previous.ReleaseBuf_CalcLen((unsigned)n);
  if (!ReadSafe(GetParent(box),list,version)) list.clear();
  Populate(box,list);
  SetWindowTextW(edit,previous);
}
bool PickPassword(HWND owner,HWND box,CByteBuffer &version) {
  const int i=(int)SendMessageW(box,CB_GETCURSEL,0,0);
  if (i<0) return true;
  SendMessageW(box,CB_SETCURSEL,(WPARAM)-1,0);
  HWND edit=EditOf(box);
  SetWindowTextW(edit,L"");
  CByteBuffer current;
  Records list;
  if (!ReadSafe(owner,list,current)) return false;
  if (version!=current || i>=(int)list.size()) {
    version=current;
    Populate(box,list);
    MessageBoxW(owner,Tr(L"密码库已更改。请从更新后的列表中重新选择密码。",
        L"The vault has changed. Select a password again from the updated list."),L"NSFW-Zip",MB_ICONWARNING);
    SetFocus(edit);
    return false;
  }
  SetWindowTextW(edit,list[i].fields[1].c_str());
  SendMessageW(edit,EM_SETSEL,0,-1);
  return true;
}
}
#pragma warning(pop)
