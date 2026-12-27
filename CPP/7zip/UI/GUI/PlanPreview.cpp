#include "StdAfx.h"
#pragma warning(push,3)
#include <commctrl.h>
#include <map>
#include <memory>
#include <shlwapi.h>
#include "InspectOpen.h"
#include "PreviewModel.h"
#include "InspectRes.h"
#include "PlanConflict.h"
#include "ExtractDialogRes.h"
#include "BatchView.h"
#pragma warning(pop)

namespace NPlan {
namespace {
void FillTree(HWND tree,const std::vector<PreviewLine> &lines) {
  std::map<wstring,HTREEITEM> folders;
  SendMessageW(tree,WM_SETREDRAW,FALSE,0);
  TreeView_DeleteAllItems(tree);
  for (auto itLine=lines.rbegin();itLine!=lines.rend();++itLine) {
    const auto &line=*itLine;
    HTREEITEM parent=TVI_ROOT;
    size_t start=0;
    while (start<line.path.size()) {
      const size_t end=line.path.find(L'\\',start);
      const wstring key=line.path.substr(0,end);
      const bool folder=end!=wstring::npos || line.dir;
      auto it=folders.find(key);
      wstring text=line.path.substr(start,end-start);
      if (end==wstring::npos && !line.note.empty()) text+=L"  ["+line.note+L"]";
      TVINSERTSTRUCTW ins={};
      ins.hParent=parent;
      // Prepending in reverse avoids a quadratic scan of large sibling lists.
      ins.hInsertAfter=TVI_FIRST;
      ins.item.mask=TVIF_TEXT|TVIF_STATE|TVIF_PARAM;
      ins.item.lParam=(LPARAM)(key.size()-start);
      ins.item.pszText=const_cast<wchar_t *>(text.c_str());
      ins.item.stateMask=TVIS_BOLD;
      if (folder) ins.item.state=TVIS_BOLD;
      if (folder && it!=folders.end()) {
        parent=it->second;
        if (end==wstring::npos && !line.note.empty()) {
          ins.item.hItem=parent;
          TreeView_SetItem(tree,&ins.item);
        }
      } else {
        parent=TreeView_InsertItem(tree,&ins);
        if (folder) folders[key]=parent;
      }
      if (end==wstring::npos) break;
      start=end+1;
    }
  }
  for (const auto &item:folders)
    if (lines.size()<500 || item.first.find(L'\\')==wstring::npos)
      TreeView_Expand(tree,item.second,TVE_EXPAND);
  TreeView_SelectItem(tree,TreeView_GetRoot(tree));
  SendMessageW(tree,WM_SETREDRAW,TRUE,0);
  InvalidateRect(tree,NULL,TRUE);
}
struct View {
  PreviewOptions &params;
  HWND h=NULL;
  bool ready=false, filling=false;
  wstring outputBase;
  void Selection(HWND tree,HTREEITEM item) {
    wstring path;
    while (item) {
      wchar_t buf[1024]={};
      TVITEMW info={};
      info.mask=TVIF_TEXT|TVIF_PARAM;
      info.hItem=item;
      info.pszText=buf;
      info.cchTextMax=1024;
      if (!TreeView_GetItem(tree,&info)) return;
      path=wstring(buf).substr(0,(size_t)info.lParam)+(path.empty()?L"":L"\\")+path;
      item=TreeView_GetParent(tree,item);
    }
    if (tree==GetDlgItem(h,IDC_PREVIEW_OUTPUT) && !outputBase.empty())
      path=outputBase+(outputBase.back()==L'\\'?L"":L"\\")+path;
    Put(IDC_PREVIEW_DEST,path.c_str());
  }
  int current=-1;
  Inspection reader;
  std::unique_ptr<CArchiveLink> link;
  explicit View(PreviewOptions &p):params(p) {}
  void Put(int id,const wchar_t *s) { SetDlgItemTextW(h,id,s); }
  int Sel(int id) { return (int)SendDlgItemMessageW(h,id,CB_GETCURSEL,0,0); }
  void Init(HWND owner) {
    SetWindowTextW(h,Text(L"解压结果预览",L"Extraction preview"));
    Put(IDC_PREVIEW_LABEL1,Text(L"压缩包内",L"Archive"));
    Put(IDC_PREVIEW_LABEL2,Text(L"预计输出",L"Estimated output"));
    Put(IDC_PREVIEW_CLEAN,Text(L"过滤系统元数据",L"Filter system metadata"));
    Put(IDOK,Text(L"应用",L"Apply"));
    Put(IDCANCEL,Text(L"取消",L"Cancel"));
    const auto &archives=*params.archives;
    FOR_VECTOR(i,archives) {
      UString first=NBatch::Leader(archives[i]);
      bool grouped=false;
      if (!first.IsEmpty()) FOR_VECTOR(j,archives) if (archives[j].IsEqualTo_NoCase(first)) { grouped=true; break; }
      if (grouped) continue;
      SendDlgItemMessageW(h,IDC_PREVIEW_SOURCE,CB_ADDSTRING,0,(LPARAM)archives[i].Ptr());
    }
    SendDlgItemMessageW(h,IDC_PREVIEW_SOURCE,CB_SETCURSEL,0,0);
    for (int i=0;i<6;++i) {
      wchar_t label[256]={};
      SendDlgItemMessageW(owner,IDC_PLAN_MODE,CB_GETLBTEXT,i,(LPARAM)label);
      SendDlgItemMessageW(h,IDC_PREVIEW_MODE,CB_ADDSTRING,0,(LPARAM)label);
    }
    SendDlgItemMessageW(h,IDC_PREVIEW_MODE,CB_SETCURSEL,params.mode,0);
    SendDlgItemMessageW(h,IDC_PREVIEW_FOLDER,EM_SETLIMITTEXT,1023,0);
    Put(IDC_PREVIEW_FOLDER,params.base.Ptr());
    CheckDlgButton(h,IDC_PREVIEW_CLEAN,params.clean?BST_CHECKED:BST_UNCHECKED);
    reader.password=params.password;
    ready=true;
  }
  void Update() {
    KillTimer(h,1);
    EnableWindow(GetDlgItem(h,IDOK),FALSE);
    Mode prior=params.mode;
    params.mode=(Mode)Sel(IDC_PREVIEW_MODE);
    EnableWindow(GetDlgItem(h,IDC_PREVIEW_CLEAN),params.mode>=Rename);
    params.clean=IsDlgButtonChecked(h,IDC_PREVIEW_CLEAN)==BST_CHECKED;
    wchar_t folder[1024]={};
    GetDlgItemTextW(h,IDC_PREVIEW_FOLDER,folder,1024);
    params.base=folder;
    params.base.Trim();
    if (!params.suggestedBase.IsEmpty() && prior!=params.mode) {
      if (prior==Ordinary && params.base==params.originalBase) params.base=params.suggestedBase;
      else if (params.mode==Ordinary && params.base==params.suggestedBase) params.base=params.originalBase;
      ready=false;
      Put(IDC_PREVIEW_FOLDER,params.base.Ptr());
      ready=true;
    }
    PreviewModel model;
    try {
      const int sel=Sel(IDC_PREVIEW_SOURCE);
      if (sel<0 || params.base.IsEmpty()) throw wstring(Text(L"请选择压缩包和目标目录",L"Choose archive and destination"));
      wchar_t source[32768]={};
      if (SendDlgItemMessageW(h,IDC_PREVIEW_SOURCE,CB_GETLBTEXTLEN,sel,0)>=32768)
        throw wstring(Text(L"压缩包路径过长",L"Archive path too long"));
      SendDlgItemMessageW(h,IDC_PREVIEW_SOURCE,CB_GETLBTEXT,sel,(LPARAM)source);
      if (sel!=current) {
        current=-1;
        link.reset(new CArchiveLink);
        reader.requested=false;
        if (reader.Open(*link,params.codecs,source)!=S_OK || link->Arcs.IsEmpty())
          throw wstring(reader.requested?Text(L"请返回解压窗口输入或检查密码",L"Enter or check the password in Extract"):
              Text(L"无法读取压缩包目录",L"Cannot read archive directory"));
        current=sel;
      }
      model.Build(*link,source,params);
      EnableWindow(GetDlgItem(h,IDOK),TRUE);
    } catch (const wstring &e) { model.summary=e; }
      catch (...) { model.summary=Text(L"无法预览此压缩包",L"Cannot preview this archive"); }
    outputBase=model.basePath;
    filling=true;
    Put(IDC_PREVIEW_DEST,model.destination.c_str());
    Put(IDC_PREVIEW_STATS,model.summary.c_str());
    FillTree(GetDlgItem(h,IDC_PREVIEW_ORIGINAL),model.original);
    FillTree(GetDlgItem(h,IDC_PREVIEW_OUTPUT),model.output);
    filling=false;
  }
};
INT_PTR CALLBACK PreviewProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) try {
  View *v=(View *)GetWindowLongPtrW(h,DWLP_USER);
  if (msg==WM_INITDIALOG) {
    SetWindowLongPtrW(h,DWLP_USER,lp);
    v=(View *)lp; v->h=h; v->Init(GetParent(h)); v->Update();
    return TRUE;
  }
  if (!v || !v->ready) return FALSE;
  if (msg==WM_NOTIFY && !v->filling && (wp==IDC_PREVIEW_OUTPUT || wp==IDC_PREVIEW_ORIGINAL)) {
    const auto *n=(const NMTREEVIEWW *)lp;
    if (n->hdr.code==TVN_SELCHANGEDW) v->Selection(n->hdr.hwndFrom,n->itemNew.hItem);
    if (n->hdr.code==NM_SETFOCUS) v->Selection(n->hdr.hwndFrom,TreeView_GetSelection(n->hdr.hwndFrom));
  }
  if (msg==WM_TIMER && wp==1) { v->Update(); return TRUE; }
  if (msg!=WM_COMMAND) return FALSE;
  switch (LOWORD(wp)) {
    case IDCANCEL: EndDialog(h,IDCANCEL); return TRUE;
    case IDOK:
      v->Update();
      if (IsWindowEnabled(GetDlgItem(h,IDOK))) EndDialog(h,IDOK);
      return TRUE;
    case IDC_PREVIEW_FOLDER:
      if (HIWORD(wp)==EN_CHANGE) {
        EnableWindow(GetDlgItem(h,IDOK),FALSE);
        SetTimer(h,1,250,NULL);
      }
      return TRUE;
    case IDC_PREVIEW_MODE: case IDC_PREVIEW_SOURCE:
      if (HIWORD(wp)!=CBN_SELCHANGE) return FALSE;
      break;
    case IDC_PREVIEW_CLEAN: break;
    default:return FALSE;
  }
  v->Update();
  return TRUE;
} catch (...) { EndDialog(h,IDCANCEL); return TRUE; }
}
bool Preview(HWND owner,PreviewOptions &options) {
  InspectSettings settings;
  NDesk::fileCP=options.fileCP;
  NDesk::passwordCP=options.passwordCP;
  View view(options);
  return DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(IDD_PLAN_PREVIEW),
      owner,PreviewProc,(LPARAM)&view)==IDOK;
}
}
