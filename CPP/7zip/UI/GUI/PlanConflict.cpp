#include "StdAfx.h"
#pragma warning(push, 3)
#include "PlanConflict.h"
#include "PlanConflictRes.h"
#include "InspectRes.h"

namespace NPlan {
static wstring Describe(const Info &info)
{
  wstring s = info.known ? std::to_wstring(info.size) + Text(L" 字节", L" bytes") :
      Text(L"大小未知", L"Unknown size");
  SYSTEMTIME t;
  FILETIME local;
  if ((info.time.dwLowDateTime || info.time.dwHighDateTime) &&
      FileTimeToLocalFileTime(&info.time, &local) && FileTimeToSystemTime(&local, &t))
  {
    wchar_t stamp[64];
    swprintf_s(stamp, L"     %04u-%02u-%02u  %02u:%02u:%02u",
        t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    s += stamp;
  }
  else s += Text(L"     修改时间未知", L"     Unknown date");
  return s;
}

static INT_PTR CALLBACK DialogProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
  if (msg == WM_INITDIALOG)
  {
    Conflict &c = *reinterpret_cast<Conflict *>(lp);
    SetWindowLongPtrW(h, DWLP_USER, lp);
    SetWindowTextW(h, Text(L"NSFW-Zip - 名称冲突", L"NSFW-Zip - Name conflict"));
    if (!c.compare) ShowWindow(GetDlgItem(h,IDB_CONTENT_COMPARE), SW_HIDE);
    SetDlgItemTextW(h,IDB_CONTENT_COMPARE,Text(L"比较文件内容",L"Compare contents"));
    SetDlgItemTextW(h, IDC_PLAN_PATH, c.path.c_str());
    wstring details;
    if (c.mismatch)
    {
      details = c.folder ? Text(L"要创建文件夹，目标已存在同名文件。", L"Cannot create a folder over a file.")
                         : Text(L"要写入文件，目标已存在同名文件夹。", L"Cannot write a file over a folder.");
      ShowWindow(GetDlgItem(h, IDC_PLAN_REPLACE), SW_HIDE);
    }
    else if (c.folder)
      details = Text(L"目标文件夹已存在。合并时，文件重名会单独询问。",
          L"The folder already exists. Merging does not overwrite files without permission.");
    else
      details = Text(L"已有文件    ", L"Existing    ") + Describe(c.existing) +
          L"\r\n" + Text(L"待写文件    ", L"Incoming  ") + Describe(c.incoming);
    SetDlgItemTextW(h, IDC_PLAN_INFO, details.c_str());
    SetDlgItemTextW(h, IDC_PLAN_SUGGEST,
        (Text(L"自动重命名为  ", L"Automatic name  ") + c.suggestion).c_str());
    SetDlgItemTextW(h, IDC_PLAN_NAME, c.name.c_str());
    SetDlgItemTextW(h, IDC_PLAN_REPLACE, c.folder ? Text(L"合并", L"Merge") : Text(L"覆盖", L"Overwrite"));
    SetDlgItemTextW(h, IDC_PLAN_SKIP, Text(L"跳过", L"Skip"));
    SetDlgItemTextW(h, IDC_PLAN_AUTO, Text(L"自动重命名", L"Auto rename"));
    SetDlgItemTextW(h, IDC_PLAN_MANUAL, Text(L"手动改名", L"Rename"));
    SetDlgItemTextW(h, IDCANCEL, Text(L"取消", L"Cancel"));
    for (auto label : {Text(L"仅处理当前冲突", L"This conflict only"),
        Text(L"应用于当前压缩包中的所有同类冲突", L"Similar conflicts in this archive"),
        Text(L"应用于本次任务中的所有同类冲突", L"Similar conflicts in this batch")})
      SendDlgItemMessageW(h, IDC_PLAN_SCOPE, CB_ADDSTRING, 0, (LPARAM)label);
    SendDlgItemMessageW(h, IDC_PLAN_SCOPE, CB_SETCURSEL, 0, 0);
    SetFocus(GetDlgItem(h, IDCANCEL));
    return FALSE;
  }
  if (msg != WM_COMMAND) return FALSE;
  Conflict *c = reinterpret_cast<Conflict *>(GetWindowLongPtrW(h, DWLP_USER));
  if (!c) return FALSE;
  switch (LOWORD(wp))
  {
    case IDB_CONTENT_COMPARE:
      if (c->compare) c->compare->Show(h,c->path.c_str(),c->existing.time,c->existing.size,
          c->incoming.time,c->incoming.known ? &c->incoming.size : NULL);
      return TRUE;
    case IDCANCEL: EndDialog(h, 0); return TRUE;
    case IDC_PLAN_REPLACE: if (c->mismatch) return TRUE; c->choice = Replace; break;
    case IDC_PLAN_SKIP: c->choice = Skip; break;
    case IDC_PLAN_AUTO: c->choice = Auto; break;
    case IDC_PLAN_MANUAL:
    {
      wchar_t buf[260];
      GetDlgItemTextW(h, IDC_PLAN_NAME, buf, 260);
      c->name = buf;
      c->choice = Manual;
      break;
    }
    default: return FALSE;
  }
  if (c->choice != Manual)
    c->scope = (int)SendDlgItemMessageW(h, IDC_PLAN_SCOPE, CB_GETCURSEL, 0, 0);
  EndDialog(h, 1);
  return TRUE;
}

void Conflict::Show(HWND owner)
{
  if (DialogBoxParamW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDD_PLAN_CONFLICT),
      owner, DialogProc, (LPARAM)this) != 1)
    choice = Cancel;
}
}
#pragma warning(pop)
