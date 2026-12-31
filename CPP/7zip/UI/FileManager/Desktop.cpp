#include "StdAfx.h"
#pragma warning(push,3)
#include <commctrl.h>
#include <map>
#include <string>
#include <vector>
#include <algorithm>
#include "../../../Windows/Registry.h"
#include "../../../../C/NsfwZip.h"
#include "Desktop.h"
#include "LangUtils.h"

namespace NDesk {
using std::wstring;
using std::string;
using std::vector;
const wchar_t *Tr(const wchar_t *zh,const wchar_t *en) {
  return g_LangID.IsEqualTo_Ascii_NoCase("zh-cn")?zh:en;
}
UInt32 Read(const wchar_t *name,UInt32 fallback) {
  NWindows::NRegistry::CKey k;
  UInt32 value;
  if (!k.Open(HKEY_CURRENT_USER,TEXT(NSFWZIP_REGISTRY),KEY_READ) && !k.GetValue_UInt32_IfOk(name,value)) return value;
  return fallback;
}
bool Save(const wchar_t *name,UInt32 value) {
  NWindows::NRegistry::CKey k;
  return !k.Create(HKEY_CURRENT_USER,TEXT(NSFWZIP_REGISTRY)) && !k.SetValue(name,value);
}
bool ZipPath(const UString &path) {
  const int i=path.ReverseFind(L'.');
  if (i<0) return false;
  const UString ext=path.Ptr(i+1);
  if (ext.IsEqualTo_Ascii_NoCase("001")) {
    const UString base=path.Left((unsigned)i);
    const int dot=base.ReverseFind(L'.');
    if (dot<0) return false;
    const UString kind=base.Ptr(dot+1);
    return kind.IsEqualTo_Ascii_NoCase("zip") || kind.IsEqualTo_Ascii_NoCase("zipx");
  }
  for (auto s:{"zip","zipx","jar","cbz","apk","epub","z01"}) if (ext.IsEqualTo_Ascii_NoCase(s)) return true;
  return false;
}
UInt32 fileCP=0,passwordCP=0,detected=0;
bool menuPreview=false;
bool batch=false,reuse=false,skip=false,retry=false,allowSkip=false,zip=false;
UString archive;
UString retryMessage;
struct Code {UINT cp;const wchar_t *zh,*en;};
static const Code codes[]={
 {0,L"自动检测",L"Auto Detect"},{65001,L"UTF-8",L"UTF-8"},{1,L"系统默认编码",L"System default"},
 {936,L"简体中文 GBK (936)",L"Chinese GBK (936)"},{950,L"繁体中文 Big5 (950)",L"Chinese Big5 (950)"},
 {932,L"日语 Shift-JIS (932)",L"Japanese Shift-JIS (932)"},{949,L"韩语 (949)",L"Korean (949)"},
 {54936,L"GB18030",L"GB18030"},{51932,L"EUC-JP",L"EUC-JP"},{437,L"CP437",L"CP437"},
 {1252,L"Windows-1252",L"Windows-1252"},{1251,L"Windows-1251",L"Windows-1251"}};
bool ValidCP(UInt32 cp) {
  for (auto &c:codes) if (cp==c.cp) return cp<=1 || IsValidCodePage(cp);
  return false;
}
void FillCP(HWND box,bool password,UInt32 cp) {
  SendMessageW(box,CB_RESETCONTENT,0,0);
  int selected=0;
  for (auto &c:codes) {
    if (c.cp>1&&!IsValidCodePage(c.cp)) continue;
    auto label=password&&!c.cp?Tr(L"默认（遵循原版引擎）",L"Default (7-Zip engine)"):Tr(c.zh,c.en);
    const int i=(int)SendMessageW(box,CB_ADDSTRING,0,(LPARAM)label);
    SendMessageW(box,CB_SETITEMDATA,i,c.cp);
    if (c.cp==cp) selected=i;
  }
  SendMessageW(box,CB_SETCURSEL,selected,0);
}
UInt32 SelectedCP(HWND box) {
  const auto i=SendMessageW(box,CB_GETCURSEL,0,0);
  return i<0?0:(UInt32)SendMessageW(box,CB_GETITEMDATA,i,0);
}
static vector<string> samples;
static wstring Decode(const string &s,UINT cp) {
  if (cp==1) cp=GetACP();
  const int len=MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),NULL,0);
  if (!len) return {};
  wstring text(len,0);
  MultiByteToWideChar(cp,MB_ERR_INVALID_CHARS,s.data(),(int)s.size(),&text[0],len);
  return text;
}
static int Score(UINT cp) {
  int total=(cp==GetACP()?4:0);
  for (auto &s:samples) {
    auto u=Decode(s,cp);
    if (u.empty()) { total-=100; continue; }
    if (cp==CP_UTF8) total+=70;
    int han=0,kana=0,korean=0,other=0;
    for (wchar_t ch:u) {
      if (ch<128) continue;
      if (ch>=0x3041 && ch<=0x30ff) ++kana;
      else if (ch>=0xac00 && ch<=0xd7af) ++korean;
      else if (ch>=0x4e00 && ch<=0x9fff) {
        ++han;
        if (wcschr(L"的一是了在和有我个这人中为上大来国地到以说时要就出会可也你对生能而子那得于着下自之年过发后作里用道行所然家种事成方多去法学如都同现当没动面起看定天分还进好小部其些主样理心她本前开但因只从想实日军者意力它与长把机十民第公此已工使情明性知全三又关点正业外将两高间由问很最重并物手应战向头文体政美相见被利什二等产或新己制身果加西斯月话合回特代内信表化老给世位次度门任常海通教儿原东声提立及比员解水名真论处走义各入几口认条平系气题活尔更别打女变四神总何电数安少报才结反受目太量再感建务做接必场件计管期市直德资命山金指克许统区保至队形社便空决治展马科司五基眼书非则听白却界达光放强即像难且权思王象完设式色路记南品住告类求据程北边死张该交规万取拉格望觉术领共确传师观清今切院让识候带导争运笑飞风步改收根干每压测文件图片目录简体中文密码测试解压缩说明你好世界作品原画漫画章封面集資料檔案圖片繁體中文測試說明臺灣壓縮名稱資料夾日本語写真東京名前",ch)) total+=4;
      } else if (ch>=0xff61 && ch<=0xff9f) total-=3;
      else if ((ch>=0xe000&&ch<=0xf8ff)||ch==0xfffd||ch<160) total-=10;
      else ++other;
    }
    total+=han+ (cp==932||cp==51932 ? 6 : 1)*kana + (cp==949 ? 3 : 0)*korean;
    if (cp==949 && korean && han) total-=2*han;
    if (cp==1251||cp==1252||cp==437) total-=other;
  }
  return total;
}
static UINT guess;
static std::map<wstring,UINT> overrides;
static UINT batchCP=UINT_MAX;
void BeginEncodingBatch() {
  overrides.clear();
  batchCP=UINT_MAX;
}
void ClearSamples() {
  samples.clear();
  guess=0;
}
void CaptureSamples(AStringVector &names,UInt32 &automatic) {
  for (const auto &s:samples) names.Add(AString(s.c_str()));
  automatic=guess;
  ClearSamples();
}
static wstring Cell(unsigned i,UINT cp) {
  wstring t=Decode(samples[i],cp?cp:guess);
  return t.empty()?Tr(L"[无法解码]",L"[Invalid sequence]"):t;
}
static void ShowName(HWND h,int row) {
  if (row<0 || (size_t)row>=samples.size()) return;
  SetDlgItemTextW(h,110,Cell((unsigned)row,SelectedCP(GetDlgItem(h,IDC_FILE_CP))).c_str());
}
static const UINT pages[]={0,65001,936,932,950};
static INT_PTR CALLBACK Preview(HWND h,UINT msg,WPARAM wp,LPARAM lp) {
  const HWND box=GetDlgItem(h,IDC_FILE_CP),grid=GetDlgItem(h,IDC_CP_GRID);
  if (msg==WM_INITDIALOG) {
    SetWindowTextW(h,Tr(L"NSFW-Zip - 文件名编码对照预览",L"NSFW-Zip - Compare filename encodings"));
    FillCP(box,false,(UINT)lp);
    SetDlgItemTextW(h,IDOK,Tr(L"确定",L"OK")); SetDlgItemTextW(h,IDCANCEL,Tr(L"取消",L"Cancel"));
    SetDlgItemTextW(h,IDC_CP_SINGLE,Tr(L"仅对此压缩包生效",L"This archive only"));
    SetDlgItemTextW(h,IDC_CP_BATCH,Tr(L"对本次批量解压生效",L"This extraction batch"));
    CheckRadioButton(h,IDC_CP_SINGLE,IDC_CP_BATCH,IDC_CP_SINGLE);
    if (!batch) ShowWindow(GetDlgItem(h,IDC_CP_BATCH),SW_HIDE);
    SetDlgItemTextW(h,IDT_ARCHIVE,samples.empty()?Tr(L"没有需要解码的文件名样本。",L"No legacy filenames to decode."):archive.Ptr());
    wstring automatic=Tr(L"自动检测",L"Auto");
    if (guess) automatic+=L" ("+std::to_wstring(guess)+L")";
    const wchar_t *headers[]={automatic.c_str(),L"UTF-8",L"GBK",Tr(L"日语 CP932",L"CP932"),L"Big5"};
    ListView_SetExtendedListViewStyle(grid,LVS_EX_FULLROWSELECT|LVS_EX_GRIDLINES|LVS_EX_DOUBLEBUFFER|LVS_EX_LABELTIP);
    RECT r;
    GetClientRect(grid,&r);
    for (int col=0;col<5;++col) {
      LVCOLUMNW c={};
      c.mask=LVCF_TEXT|LVCF_WIDTH;
      c.pszText=const_cast<wchar_t *>(headers[col]);
      c.cx=(r.right-GetSystemMetrics(SM_CXVSCROLL)-2)/5;
      ListView_InsertColumn(grid,col,&c);
      for (int i=0;i<(int)samples.size();++i) {
        wstring t=Cell((unsigned)i,pages[col]);
        LVITEMW it={};
        it.mask=LVIF_TEXT; it.iItem=i; it.iSubItem=col; it.pszText=&t[0];
        if (col) ListView_SetItem(grid,&it);
        else ListView_InsertItem(grid,&it);
      }
    }
    if (!samples.empty()) {
      ListView_SetItemState(grid,0,LVIS_SELECTED|LVIS_FOCUSED,LVIS_SELECTED|LVIS_FOCUSED);
      ShowName(h,0);
    }
    return TRUE;
  }
  if (msg==WM_NOTIFY && ((NMHDR *)lp)->idFrom==IDC_CP_GRID && ((NMHDR *)lp)->code==LVN_COLUMNCLICK) {
    const unsigned column=(unsigned)((NMLISTVIEW *)lp)->iSubItem;
    if (column<Z7_ARRAY_SIZE(pages)) {
      FillCP(box,false,pages[column]);
      ShowName(h,ListView_GetNextItem(grid,-1,LVNI_FOCUSED));
    }
  }
  if (msg==WM_NOTIFY && ((NMHDR *)lp)->idFrom==IDC_CP_GRID && ((NMHDR *)lp)->code==LVN_ITEMCHANGED) {
    const NMLISTVIEW &event=*(NMLISTVIEW *)lp;
    if (event.uNewState&LVIS_SELECTED) ShowName(h,event.iItem);
  }
  if (msg==WM_COMMAND) {
    if (LOWORD(wp)==IDOK) {
      const UINT cp=SelectedCP(box);
      if (batch) {
        if (IsDlgButtonChecked(h,IDC_CP_BATCH)) batchCP=cp;
        else overrides[archive.Ptr()]=cp;
      }
      EndDialog(h,(INT_PTR)cp+1);return TRUE;
    }
    if (LOWORD(wp)==IDCANCEL) {EndDialog(h,0);return TRUE;}
    if (LOWORD(wp)==IDC_FILE_CP && HIWORD(wp)==CBN_SELCHANGE)
      ShowName(h,ListView_GetNextItem(grid,-1,LVNI_FOCUSED));
  }
  return FALSE;
}
static UINT ShowPreview(HWND owner,UINT current) {
  auto r=DialogBoxParamW(GetModuleHandleW(NULL),MAKEINTRESOURCEW(IDD_CP_PREVIEW),owner,Preview,current);
  return r<=0?UINT_MAX:(UINT)(r-1);
}
UInt32 ChooseCP(HWND owner,UInt32 current,const AStringVector *names,UInt32 automatic,const UString &path) {
  HMENU m=CreatePopupMenu();
  for (int i=0;i<7;++i) AppendMenuW(m,MF_STRING|(current==codes[i].cp?MF_CHECKED:0),i+1,Tr(codes[i].zh,codes[i].en));
  AppendMenuW(m,MF_STRING,8,Tr(L"对照预览及其他编码...",L"Compare and other encodings..."));
  POINT pt;GetCursorPos(&pt);
  int cmd=TrackPopupMenu(m,TPM_RETURNCMD,pt.x,pt.y,0,owner,NULL);
  DestroyMenu(m);
  if (cmd!=8) return cmd?codes[cmd-1].cp:UINT_MAX;
  samples.clear();
  if (names) FOR_VECTOR(i,*names) samples.emplace_back((*names)[i].Ptr());
  guess=automatic;
  archive=path;
  UINT result=ShowPreview(owner,current);
  ClearSamples();
  return result;
}

// Bind on the thread that invokes both the password dialog and NZCodePage.
// Archive opening and standalone GUI jobs retain their own existing defaults.
static thread_local PasswordContext *panelPassword=NULL;
PasswordScope::PasswordScope(PasswordContext &context): previous(panelPassword) {
  panelPassword=context.path.IsEmpty()?NULL:&context;
}
PasswordScope::~PasswordScope() { panelPassword=previous; }
const UString &PasswordArchive() { return panelPassword?panelPassword->path:archive; }
bool PasswordIsZip() { return panelPassword?ZipPath(panelPassword->path):zip; }
UInt32 &PasswordCodePage() { return panelPassword?panelPassword->cp:passwordCP; }

// A background archive must never run the interactive detection dialog
// or change the active panel's encoding samples.
static thread_local bool thumbnailReader=false;
static thread_local UINT thumbnailNames,thumbnailPasswords;
void SetThumbnailCodePages(UINT names,UINT passwords) {
  thumbnailReader=true;
  thumbnailNames=names;
  thumbnailPasswords=passwords;
}

// Private optional callback queried only by the bundled ZIP handler. Unicode
// paths stay with 7-Zip. No password or archive bytes enter a command line.
extern "C" __declspec(dllexport) UINT WINAPI NZCodePage(const char *const *names,unsigned count) {
  if (thumbnailReader) {
    const UINT cp=names?thumbnailNames:thumbnailPasswords;
    return cp==1?GetACP():cp;
  }
  if (!names) {
    const UInt32 cp=PasswordCodePage();
    return cp==1?GetACP():cp;
  }
  samples.clear();
  size_t bytes=0;
  for (unsigned i=0;i<count && bytes<256*1024;++i) {
    samples.emplace_back(names[i]);
    bytes+=samples.back().size();
  }
  guess=0;
  UINT cp=fileCP;
  bool decided=cp!=0;
  if (batch && !menuPreview) {
    auto it=overrides.find(archive.Ptr());
    UINT request=it==overrides.end()?batchCP:it->second;
    if (request!=UINT_MAX) { cp=request; decided=true; }
  }
  if (!samples.empty()) {
    int best=INT_MIN,second=INT_MIN;
    for (auto &code:codes) {
      if (code.cp<=1 || !IsValidCodePage(code.cp) || code.cp==54936) continue;
      const int score=Score(code.cp);
      if (score>best) {second=best;best=score;guess=code.cp;}
      else if (score>second) second=score;
    }
    if (!cp) cp=guess;
    if (!menuPreview && !decided && cp!=65001 && best-second<=8*(int)samples.size() && Read(L"PreviewUncertain")) {
      UINT chosen=ShowPreview(NULL,cp);
      if (chosen==UINT_MAX) return UINT_MAX;
      if (chosen) cp=chosen;
    }
  }
  detected=cp;
  return cp==1?GetACP():cp;
}
}
#pragma warning(pop)

namespace NDesk {
bool IsHoneyview(const UString &path)
{
  if (path.Len()<4 || path[1]!=L':' || path[2]!=L'\\') return false;
  const wchar_t *leaf=wcsrchr(path.Ptr(),L'\\');
  return !_wcsicmp(leaf+1,L"Honeyview.exe") &&
      !(GetFileAttributesW(path)&FILE_ATTRIBUTE_DIRECTORY);
}

// Use Honeyview's own installation record, independent of image associations.
// Never search the archive directory or the process working directory.
UString FindHoneyview()
{
  const HKEY roots[]={HKEY_LOCAL_MACHINE,HKEY_CURRENT_USER};
  const REGSAM views[]={KEY_WOW64_64KEY,KEY_WOW64_32KEY};
  for (HKEY root:roots)
    for (REGSAM view:views)
      for (unsigned i=0;i<3;i++) {
        NWindows::NRegistry::CKey key;
        UString path;
        if (key.Open(root,i!=1 ?
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\Honeyview" :
            L"Software\\Microsoft\\Windows\\CurrentVersion\\App Paths\\Honeyview.exe",
            KEY_QUERY_VALUE|view) || key.QueryValue(i==0?L"DisplayIcon":i==1?L"":L"InstallLocation",path)) continue;
        path.Trim();
        if (path.IsEmpty()) continue;
        if (path[0]==L'"') {
          const wchar_t *end=wcschr(path.Ptr(1),L'"');
          if (!end) continue;
          path=path.Mid(1,(unsigned)(end-path.Ptr())-1);
        } else {
          const int comma=path.ReverseFind(L',');
          if (comma>0 && !wcscmp(path.Ptr((unsigned)comma),L",0"))
            path=path.Left((unsigned)comma);
        }
        if (i==2 && !path.IsEmpty()) {
          if (path.Back()!=L'\\') path.Add_PathSepar();
          path+=L"Honeyview.exe";
        }
        if (IsHoneyview(path)) return path;
      }
  return UString();
}

bool UseHoneyview()
{
  // A saved user choice wins over the last installation probe. If a detected
  // installation disappears, automatically resume the 7-Zip open path.
  const UInt32 choice=Read(L"UseHoneyview",2);
  if (choice!=2) return choice!=0;
  return Read(L"HoneyviewDetected")!=0 && !FindHoneyview().IsEmpty();
}

UString ViewerPath()
{
  NWindows::NRegistry::CKey key;
  UString path;
  if (!key.Open(HKEY_CURRENT_USER,L"" NSFWZIP_REGISTRY,KEY_READ))
    key.QueryValue(L"ImageViewerPath",path);
  return path;
}
bool SaveViewerPath(const UString &path)
{
  NWindows::NRegistry::CKey key;
  return !key.Create(HKEY_CURRENT_USER,L"" NSFWZIP_REGISTRY) &&
      !key.SetValue(L"ImageViewerPath",path.Ptr());
}
}
