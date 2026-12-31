#include "StdAfx.h"
#pragma warning(push,3)
#include <commctrl.h>
#include <map>
#include <memory>
#include <thread>
#include <chrono>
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
// Keep handles only for a completed tree. A cancelled fill must not replace
// the last usable expansion state with a partially populated tree.
struct TreeState {
  std::map<wstring,HTREEITEM> folders;
  std::map<wstring,bool> expanded;
};

// Only the dialog thread touches common controls. Yield between batches,
// including while expanding a large number of top-level folders.
struct TreeFill {
  HWND tree;
  const std::vector<PreviewLine> &lines;
  TreeState &state;
  const PreviewSelection *selection;
  std::vector<HTREEITEM> &outputs;
  HTREEITEM restore=NULL;
  std::map<wstring,HTREEITEM> folders;
  std::map<wstring,HTREEITEM>::iterator next;
  bool saving=true;
  size_t remaining;
  TreeFill(HWND t,const std::vector<PreviewLine> &rows,TreeState &saved,
      const PreviewSelection *left,std::vector<HTREEITEM> &right):
      tree(t),lines(rows),state(saved),selection(left),outputs(right),remaining(rows.size()) {}
  void Insert(const PreviewLine &line) {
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
      // Folders can be implicit. Files refer to a model row, so two
      // members with identical paths still have distinct identities.
      ins.item.lParam=folder ? (LPARAM)(key.size()-start) : -(LPARAM)(remaining+1);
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
        if (!parent) throw E_OUTOFMEMORY;
        if (folder) folders[key]=parent;
      }
      if (selection && (folder ? key==selection->folder : line.index==selection->file))
        restore=parent;
      if (end==wstring::npos) break;
      start=end+1;
    }
    if (!selection) outputs[remaining]=parent;
  }
  bool Step() {
    using namespace std::chrono;
    const auto end=steady_clock::now()+milliseconds(10);
    do {
      if (saving) {
        // Read only folders, only before a rebuild. TVM_EXPAND doesn't
        // always send TVN_ITEMEXPANDED on a previously expanded node.
        if (!state.folders.empty()) {
          const auto it=state.folders.begin();
          if (TreeView_GetChild(tree,it->second))
            state.expanded[it->first]=(TreeView_GetItemState(tree,it->second,TVIS_EXPANDED)&TVIS_EXPANDED)!=0;
          state.folders.erase(it);
          continue;
        }
        TreeView_DeleteAllItems(tree);
        if (!selection) outputs.assign(lines.size(),NULL);
        saving=false;
        next=folders.end();
      } else if (remaining) {
        Insert(lines[--remaining]);
        if (!remaining) next=folders.begin();
      } else if (next!=folders.end()) {
        const auto saved=state.expanded.find(next->first);
        if (saved!=state.expanded.end() ? saved->second :
            (lines.size()<500 || next->first.find(L'\\')==wstring::npos))
          TreeView_Expand(tree,next->second,TVE_EXPAND);
        ++next;
      } else {
        state.folders.swap(folders);
        TreeView_SelectItem(tree,restore ? restore : TreeView_GetRoot(tree));
        if (restore) TreeView_EnsureVisible(tree,restore);
        return true;
      }
    } while (steady_clock::now()<end);
    return false;
  }
};

// One reader per modal dialog. The UI can request cancellation but only
// accesses the archive and model after joining the previous worker.
struct Loader: Inspection {
  int current=-1;
  std::unique_ptr<CArchiveLink> link;
  PreviewOptions request;
  PreviewModel model;
  bool valid=false;
  HRESULT Open_CheckBreak() override { return model.stop ? E_ABORT : S_OK; }
  void Load(int sel,const UString &source) {
    valid=false;
    model.summary.clear();
    try {
      if (sel<0 || request.base.IsEmpty())
        throw wstring(Text(L"请选择压缩包和目标目录",L"Choose archive and destination"));
      if (sel!=current) {
        current=-1;
        link.reset();
        model.index.reset();
        model.original.clear();
        model.output.clear();
        model.originalDirty=model.outputDirty=true;
        const UString hint=NBatch::ContinuationHint(source);
        if (!hint.IsEmpty()) throw wstring(hint.Ptr());
        std::unique_ptr<CArchiveLink> candidate(new CArchiveLink);
        requested=false;
        if (Open(*candidate,request.codecs,source)!=S_OK || candidate->Arcs.IsEmpty())
          throw wstring(requested?Text(L"请返回解压窗口输入或检查密码",L"Enter or check the password in Extract"):
              Text(L"无法读取压缩包目录",L"Cannot read archive directory"));
        // The engine can read a partial directory even when a volume is missing.
        // Bundled RAR, RAR5 and ZIP handlers return this kpidError prefix.
        const char prefix[]="Missing volume : ";
        FOR_VECTOR(i,candidate->Arcs) {
          const UString &error=candidate->Arcs[i].ErrorInfo.ErrorMessage;
          if (error.IsPrefixedBy(prefix))
            throw wstring(Text(L"缺少分卷：",L"Missing volume: "))+error.Ptr((unsigned)sizeof(prefix)-1);
        }
        link.swap(candidate);
        current=sel;
      }
      model.Build(*link,source,request);
      valid=true;
    } catch (const wstring &e) { model.summary=e; }
      catch (...) { model.summary=Text(L"无法预览此压缩包",L"Cannot preview this archive"); }
  }
};

struct View {
  PreviewOptions &params;
  HWND h=NULL;
  bool ready=false, busy=false, pending=false, closing=false;
  DWORD due=0;
  Loader reader;
  std::thread worker;
  std::atomic<bool> done{false};
  std::unique_ptr<TreeFill> fill;
  int sourceIndex=-1;
  bool resetTrees=false;
  TreeState original,output;
  PreviewSelection selected;
  std::vector<HTREEITEM> outputs;
  ~View() {
    reader.model.stop=true;
    if (worker.joinable()) worker.join();
  }
  wstring outputBase;
  wstring ItemPath(HWND tree,HTREEITEM item,PreviewSelection *choice=NULL) {
    wstring path;
    while (item) {
      wchar_t buf[1024]={};
      TVITEMW info={};
      info.mask=TVIF_TEXT|TVIF_PARAM;
      info.hItem=item;
      info.pszText=buf;
      info.cchTextMax=1024;
      if (!TreeView_GetItem(tree,&info)) return L"";
      if (info.lParam<0) {
        const auto &rows=tree==GetDlgItem(h,IDC_PREVIEW_ORIGINAL) ?
            reader.model.original : reader.model.output;
        const auto &line=rows.at((size_t)(-info.lParam-1));
        if (choice) choice->file=line.index;
        return line.path;
      }
      path=wstring(buf).substr(0,(size_t)info.lParam)+(path.empty()?L"":L"\\")+path;
      item=TreeView_GetParent(tree,item);
    }
    if (choice) choice->folder=path;
    return path;
  }
  void Selection(HWND tree,HTREEITEM item) {
    if (!item) return;
    const bool left=tree==GetDlgItem(h,IDC_PREVIEW_ORIGINAL);
    if (left) selected=PreviewSelection();
    wstring path=ItemPath(tree,item,left ? &selected : NULL);
    if (!left && !outputBase.empty())
      path=outputBase+(outputBase.back()==L'\\'?L"":L"\\")+path;
    Put(IDC_PREVIEW_DEST,path.c_str());
  }
  void Restore(const PreviewModel &model) {
    HWND right=GetDlgItem(h,IDC_PREVIEW_OUTPUT);
    HTREEITEM item=model.target<outputs.size() ? outputs[model.target] : NULL;
    TreeView_SelectItem(right,item);
    if (item) {
      TreeView_EnsureVisible(right,item);
      Selection(right,item);
    } else if (model.filtered) {
      HWND left=GetDlgItem(h,IDC_PREVIEW_ORIGINAL);
      const wstring path=ItemPath(left,TreeView_GetSelection(left));
      Put(IDC_PREVIEW_DEST,(path+Text(L"  [已过滤，不会输出]",L"  [Filtered out, no output]")).c_str());
    }
  }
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
    CBoolVector grouped;
    NBatch::GroupContinuations(archives,grouped);
    FOR_VECTOR(i,archives) {
      if (grouped[i]) continue;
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
    reader.request.codecs=params.codecs;
    reader.request.archives=params.archives;
    reader.request.suffix=params.suffix;
    reader.request.noPaths=params.noPaths;
    reader.request.eliminate=params.eliminate;
    ready=true;
  }
  void Queue(bool typing=false) {
    reader.model.stop=true;
    busy=pending=true;
    fill.reset();
    const int source=Sel(IDC_PREVIEW_SOURCE);
    if (sourceIndex!=source) {
      sourceIndex=source;
      resetTrees=true;
      selected=PreviewSelection();
    }
    due=GetTickCount()+(typing ? 250 : 0);
    ShowWindow(GetDlgItem(h,IDC_PREVIEW_ORIGINAL),SW_HIDE);
    ShowWindow(GetDlgItem(h,IDC_PREVIEW_OUTPUT),SW_HIDE);
    Put(IDC_PREVIEW_DEST,L"");
    Put(IDC_PREVIEW_STATS,Text(L"正在生成预览…",L"Preparing preview…"));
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
    if (!SetTimer(h,1,10,NULL)) throw E_FAIL;
  }
  void Start() {
    pending=false;
    const int sel=Sel(IDC_PREVIEW_SOURCE);
    wchar_t source[32768]={};
    if (SendDlgItemMessageW(h,IDC_PREVIEW_SOURCE,CB_GETLBTEXTLEN,sel,0)>=32768) {
      Error(Text(L"压缩包路径过长",L"Archive path too long"));
      return;
    }
    SendDlgItemMessageW(h,IDC_PREVIEW_SOURCE,CB_GETLBTEXT,sel,(LPARAM)source);
    reader.model.stop=false;
    done=false;
    try {
      // Snapshot the three editable options without copying the password on each edit.
      reader.request.mode=params.mode;
      reader.request.base=params.base;
      reader.request.clean=params.clean;
      reader.model.selected=selected;
      if (resetTrees) {
        original=TreeState();
        output=TreeState();
        reader.model.originalDirty=reader.model.outputDirty=true;
        resetTrees=false;
      }
      worker=std::thread([this,sel,path=UString(source)] {
        reader.Load(sel,path);
        done=true;
      });
    } catch (...) { Error(Text(L"无法生成预览",L"Cannot prepare preview")); }
  }
  void Error(const wchar_t *message) {
    KillTimer(h,1);
    reader.valid=false;
    Put(IDC_PREVIEW_STATS,message);
  }
  void Cancel() {
    closing=true;
    reader.model.stop=true;
    if (!worker.joinable()) EndDialog(h,IDCANCEL);
    else Put(IDC_PREVIEW_STATS,Text(L"正在取消…",L"Cancelling…"));
  }
  void Tick() {
    if (!busy) return;
    if (worker.joinable()) {
      if (!done) return;
      worker.join();
      if (closing) { EndDialog(h,IDCANCEL); return; }
    }
    if (pending) {
      if ((LONG)(GetTickCount()-due)>=0) Start();
      return;
    }
    auto &model=reader.model;
    if (!reader.valid) { Error(model.summary.c_str()); return; }
    if (model.originalDirty || model.outputDirty) {
      const bool left=model.originalDirty;
      if (!fill) {
        Put(IDC_PREVIEW_STATS,Text(L"正在显示目录…",L"Loading folders…"));
        fill.reset(new TreeFill(GetDlgItem(h,left ? IDC_PREVIEW_ORIGINAL : IDC_PREVIEW_OUTPUT),
            left ? model.original : model.output,left ? original : output,
            left ? &selected : NULL,outputs));
      }
      if (!fill->Step()) return;
      fill.reset();
      if (left) model.originalDirty=false;
      else model.outputDirty=false;
      if (model.outputDirty) return;
    }
    KillTimer(h,1);
    outputBase=model.basePath;
    Put(IDC_PREVIEW_DEST,model.destination.c_str());
    Put(IDC_PREVIEW_STATS,model.summary.c_str());
    ShowWindow(GetDlgItem(h,IDC_PREVIEW_ORIGINAL),SW_SHOWNA);
    ShowWindow(GetDlgItem(h,IDC_PREVIEW_OUTPUT),SW_SHOWNA);
    if (selected.Active()) Restore(model);
    busy=false;
    EnableWindow(GetDlgItem(h,IDOK),TRUE);
  }
};
INT_PTR CALLBACK PreviewProc(HWND h,UINT msg,WPARAM wp,LPARAM lp) try {
  View *v=(View *)GetWindowLongPtrW(h,DWLP_USER);
  if (msg==WM_INITDIALOG) {
    SetWindowLongPtrW(h,DWLP_USER,lp);
    v=(View *)lp; v->h=h; v->Init(GetParent(h)); v->Queue();
    return TRUE;
  }
  if (!v || !v->ready) return FALSE;
  if (msg==WM_CLOSE) { v->Cancel(); return TRUE; }
  if (msg==WM_TIMER && wp==1) { v->Tick(); return TRUE; }
  if (v->closing) return FALSE;
  if (msg==WM_NOTIFY && !v->busy && (wp==IDC_PREVIEW_OUTPUT || wp==IDC_PREVIEW_ORIGINAL)) {
    const auto *n=(const NMTREEVIEWW *)lp;
    if (n->hdr.code==TVN_SELCHANGEDW) v->Selection(n->hdr.hwndFrom,n->itemNew.hItem);
    if (n->hdr.code==NM_SETFOCUS) v->Selection(n->hdr.hwndFrom,TreeView_GetSelection(n->hdr.hwndFrom));
  }
  if (msg!=WM_COMMAND) return FALSE;
  switch (LOWORD(wp)) {
    case IDCANCEL: v->Cancel(); return TRUE;
    case IDOK:
      if (!v->busy && IsWindowEnabled(GetDlgItem(h,IDOK))) EndDialog(h,IDOK);
      return TRUE;
    case IDC_PREVIEW_FOLDER:
      if (HIWORD(wp)==EN_CHANGE) v->Queue(true);
      return TRUE;
    case IDC_PREVIEW_MODE: case IDC_PREVIEW_SOURCE:
      if (HIWORD(wp)!=CBN_SELCHANGE) return FALSE;
      break;
    case IDC_PREVIEW_CLEAN: break;
    default:return FALSE;
  }
  v->Queue();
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
