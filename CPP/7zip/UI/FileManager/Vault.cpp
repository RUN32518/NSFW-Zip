#include "StdAfx.h"
#pragma warning(push,3)
#include <commctrl.h>
#include <wincrypt.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include "Desktop.h"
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
static bool Load(Records &list) {
  const wstring file=Path();
  if (file.empty()) return false;
  HANDLE h=CreateFileW(file.c_str(),GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
  if (h==INVALID_HANDLE_VALUE) return GetLastError()==ERROR_FILE_NOT_FOUND;
  DWORD len=GetFileSize(h,NULL), got=0;
  if (!len || len>16*1024*1024) { CloseHandle(h); return false; }
  vector<BYTE> bytes(len);
  const BOOL ok=ReadFile(h,bytes.data(),len,&got,NULL);
  CloseHandle(h);
  DATA_BLOB in={len,bytes.data()};
  Blob plain;
  if (!ok || got!=len || !CryptUnprotectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&plain.data)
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
static bool Store(const Records &list) {
  wstring data=L"NZV1";
  for (auto &r:list) for (auto &field:r.fields) {data+=field;data.push_back(0);}
  if (data.size()>8000000) return false;
  DATA_BLOB in={(DWORD)(data.size()*sizeof(wchar_t)),(BYTE*)data.data()};
  Blob cipher;
  BOOL ok=CryptProtectData(&in,NULL,NULL,NULL,NULL,CRYPTPROTECT_UI_FORBIDDEN,&cipher.data);
  SecureZeroMemory(in.pbData,in.cbData);
  const wstring file=Path();
  if (!ok || file.empty()) return false;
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
static bool ReadSafe(HWND owner,Records &list) {
  if (Load(list)) return true;
  MessageBoxW(owner,Tr(L"无法读取或解密密码记录。原文件已保留。请使用原 Windows 用户。",L"Cannot read or decrypt the vault. The original file is unchanged. Use the original Windows account."),L"NSFW-Zip",MB_ICONERROR);
  return false;
}
static void Render(HWND h,Records &list,int sel) {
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
  } else for (int j=0;j<3;++j) SetDlgItemTextW(h,102+j,L"");
}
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
    Render(h,*(Records*)lp,-1);
    return TRUE;
  }
  auto ptr=(Records*)GetWindowLongPtrW(h,DWLP_USER);
  if (!ptr) return FALSE;
  Records &list=*ptr;
  if (msg==WM_NOTIFY && ((NMHDR*)lp)->idFrom==101 && ((NMHDR*)lp)->code==LVN_ITEMCHANGED) {
    auto *m=(NMLISTVIEW*)lp;
    if (m->iItem>=0 && m->iItem<(int)list.size() && (m->uNewState&LVIS_SELECTED))
      for (int j=0;j<3;++j) SetDlgItemTextW(h,102+j,list[m->iItem].fields[j].c_str());
  }
  if (msg!=WM_COMMAND) return FALSE;
  int id=LOWORD(wp), i=ListView_GetNextItem(GetDlgItem(h,101),-1,LVNI_SELECTED);
  if (id==IDCANCEL) { EndDialog(h,0); return TRUE; }
  if (id==IDOK) {
    if (Store(list)) EndDialog(h,1);
    else MessageBoxW(h,Tr(L"密码记录未保存。请检查目录写入权限。",L"Vault not saved. Check directory permissions."),L"NSFW-Zip",MB_ICONERROR);
    return TRUE;
  }
  if (id<105 || id>109 || (id!=105 && i<0)) return FALSE;
  if (id==105 || id==106) {
    Record r;
    for (int j=0;j<3;++j) {
      wchar_t buf[32768];
      GetDlgItemTextW(h,102+j,buf,32768);
      r.fields[j]=buf;
      SecureZeroMemory(buf,sizeof(buf));
    }
    if (r.fields[1].empty()) {
      MessageBoxW(h,Tr(L"请输入密码。",L"Enter a password."),L"NSFW-Zip",MB_ICONWARNING);
      return TRUE;
    }
    for (int k=0;k<(int)list.size();++k) if ((id==105||i!=k)&&list[k]==r) {
      MessageBoxW(h,Tr(L"已有完全相同的记录。",L"This entry already exists."),L"NSFW-Zip",MB_ICONWARNING);
      return TRUE;
    }
    if (id==105) {i=(int)list.size();list.push_back(r);} else list[i]=r;
  } else if (id==107) {list.erase(list.begin()+i);i=-1;}
  else {
    int j=i+(id==108?-1:1);
    if (j>=0 && j<(int)list.size()) {std::swap(list[i],list[j]);i=j;}
  }
  Render(h,list,i);
  return TRUE;
}
void Manager(HWND owner) {
  Records list;
  if (ReadSafe(owner,list)) DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(IDD_VAULT),owner,VaultProc,(LPARAM)&list);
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
void FillPasswords(HWND box) {
  Records list;
  UString previous;
  HWND edit=EditOf(box);
  const int n=GetWindowTextLengthW(edit);
  GetWindowTextW(edit,previous.GetBuf((unsigned)n),n+1);
  previous.ReleaseBuf_CalcLen((unsigned)n);
  SendMessageW(box,CB_RESETCONTENT,0,0);
  if (ReadSafe(GetParent(box),list)) for (auto &r:list) {
    wstring label=r.fields[0].empty()?r.fields[1]:r.fields[0];
    const size_t split=label.size();
    if (!r.fields[2].empty()) label+=L"\t"+r.fields[2];
    const LRESULT index=SendMessageW(box,CB_ADDSTRING,0,(LPARAM)label.c_str());
    if (index>=0) SendMessageW(box,CB_SETITEMDATA,index,(LPARAM)split);
  }
  SendMessageW(box,CB_SETDROPPEDWIDTH,400,0);
  SendMessageW(box,CB_SETCURSEL,(WPARAM)-1,0);
  SetWindowTextW(edit,previous);
}
void PickPassword(HWND owner,HWND box) {
  const int i=(int)SendMessageW(box,CB_GETCURSEL,0,0);
  Records list;
  if (i>=0 && ReadSafe(owner,list) && i<(int)list.size()) {
    SendMessageW(box,CB_SETCURSEL,(WPARAM)-1,0);
    SetWindowTextW(EditOf(box),list[i].fields[1].c_str());
    SendMessageW(EditOf(box),EM_SETSEL,0,-1);
  }
}
}
#pragma warning(pop)
