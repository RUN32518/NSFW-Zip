// Whole-archive extraction for NSFW-Zip. Paths and collision decisions are
// independent of the order in which the archive handler delivers its streams.
#include "StdAfx.h"
#pragma warning(push, 3)
#include <shlwapi.h>
#include <algorithm>
#include <deque>
#include <map>
#include <set>
#include <vector>
#include "../../../Windows/PropVariant.h"
#include "../../../Windows/ErrorMsg.h"
#include "PlannedExtract.h"
#include "PlanConflict.h"
#include "PreviewModel.h"
#include "BatchView.h"
#include "../FileManager/ProgressDialog2.h"

// The upstream PCH targets Windows 2000. Our desktop target is Windows 10.
#if _WIN32_WINNT < 0x0600
extern "C" WINBASEAPI int WINAPI CompareStringOrdinal(LPCWCH, int, LPCWCH, int, BOOL);
#endif

namespace NPlan {
namespace {
using std::vector;
struct Ordinal {
  bool operator()(const wstring &a, const wstring &b) const {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
  }
};
struct Natural {
  bool operator()(const wstring &a, const wstring &b) const {
    const int cmp = StrCmpLogicalW(a.c_str(), b.c_str());
    return cmp ? cmp < 0 : a < b;
  }
};
using Names = std::set<wstring, Ordinal>;
static bool Same(const wstring &a, const wstring &b) {
  return !Ordinal()(a,b) && !Ordinal()(b,a);
}
static wstring Join(const wstring &parent, const wstring &leaf) {
  return parent + (parent.back() == L'\\' ? L"" : L"\\") + leaf;
}
static wstring Full(const wstring &path) {
  wchar_t buf[MAX_PATH];
  DWORD len = GetFullPathNameW(path.c_str(), MAX_PATH, buf, NULL);
  if (!len || len >= MAX_PATH) throw wstring(Text(L"路径过长或无效", L"Invalid or long path")) + L"\n" + path;
  wstring result(buf);
  while (result.size() > 3 && result.back() == L'\\') result.pop_back();
  return result;
}
static void Fail(const wchar_t *reason, const wstring &path) {
  throw wstring(reason) + L"\n" + path;
}
static void SystemError(const wstring &path) {
  const DWORD code = GetLastError();
  Fail(NWindows::NError::MyFormatMessage(code), path);
}
static void Check(HRESULT hr) {
  if (hr != S_OK) throw hr;
}
static bool Valid(const wstring &s) {
  if (s.empty() || s.size() > 255 || s.back() == L'.' || s.back() == L' ' ||
      s.find_first_of(L"<>:\"/\\|?*") != wstring::npos) return false;
  for (wchar_t c: s) if (c < 32) return false;
  wstring stem = s.substr(0, s.find(L'.'));
  while (!stem.empty() && stem.back() == L' ') stem.pop_back();
  for (auto device : {L"CON",L"PRN",L"AUX",L"NUL",L"CONIN$",L"CONOUT$"})
    if (Same(stem, device)) return false;
  return !(stem.size() == 4 && (Same(stem.substr(0,3), L"COM") || Same(stem.substr(0,3), L"LPT"))
      && wcschr(L"0123456789¹²³", stem[3]));
}
static vector<wstring> Parts(wstring path, bool dir) {
  std::replace(path.begin(), path.end(), L'/', L'\\');
  if (dir && !path.empty() && path.back() == L'\\') path.pop_back();
  vector<wstring> parts;
  size_t start = 0;
  for (;;) {
    const size_t end = path.find(L'\\', start);
    const wstring part = path.substr(start, end - start);
    if (part != L".") {
      if (!Valid(part)) Fail(Text(L"不安全的压缩包路径", L"Unsafe archive path"), path);
      parts.push_back(part);
    } else if (end == wstring::npos && !dir)
      Fail(Text(L"无效文件名", L"Invalid filename"), path);
    if (end == wstring::npos) break;
    start = end + 1;
  }
  return parts;
}
static bool Metadata(const vector<wstring> &parts, bool dir) {
  const size_t folders = parts.size() - (dir ? 0 : 1);
  for (size_t i = 0; i < folders; ++i)
    if (Same(parts[i], L"__MACOSX")) return true;
  static const Names junk = {L".DS_Store", L"Thumbs.db", L"ehthumbs.db", L"ehthumbs_vista.db", L"desktop.ini"};
  return !dir && junk.count(parts.back()) != 0;
}
static unsigned Big32(const BYTE *p) {
  return (unsigned(p[0]) << 24) | (unsigned(p[1]) << 16) | (unsigned(p[2]) << 8) | p[3];
}
// An AppleDouble file has no data fork. Require a real, bounded descriptor
// table, distinct IDs and non-overlapping data ranges, not just a magic prefix.
static bool AppleDouble(const wstring &path) {
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING,
      FILE_FLAG_OPEN_REPARSE_POINT, NULL);
  if (h == INVALID_HANDLE_VALUE) SystemError(path);
  struct Close { HANDLE h; ~Close() { CloseHandle(h); } } close{h};
  LARGE_INTEGER size;
  BYTE head[26];
  DWORD got = 0;
  if (!GetFileSizeEx(h, &size) || !ReadFile(h, head, sizeof(head), &got, NULL)) SystemError(path);
  if (got != sizeof(head) || Big32(head) != 0x00051607 ||
      (Big32(head+4) != 0x00020000 && Big32(head+4) != 0x00010000)) return false;
  const unsigned count = (unsigned(head[24]) << 8) | head[25];
  if (!count || size.QuadPart < 26 + 12 * count) return false;
  vector<BYTE> table(12 * count);
  if (!ReadFile(h, table.data(), 12*count, &got, NULL) || got != 12*count) SystemError(path);
  std::set<unsigned> ids;
  vector<std::pair<UInt64,UInt64>> ranges;
  bool recognized = false;
  for (unsigned i = 0; i < count; ++i) {
    const BYTE *d = table.data() + 12*i;
    const unsigned id = Big32(d);
    const UInt64 start = Big32(d+4), end = start + Big32(d+8);
    if (id < 2 || !ids.insert(id).second || start < 26 + 12*count || end > (UInt64)size.QuadPart)
      return false;
    if (id <= 15 && end != start) recognized = true;
    if (start != end) ranges.emplace_back(start,end);
  }
  std::sort(ranges.begin(), ranges.end());
  for (size_t i = 1; i < ranges.size(); ++i)
    if (ranges[i-1].second > ranges[i].first) return false;
  return recognized;
}

static size_t Extension(const wstring &s) {
  const size_t dot = s.rfind(L'.');
  return dot == 0 || dot == wstring::npos ? s.size() : dot;
}
static wstring Number(const wstring &s, size_t n, bool dir) {
  const size_t pos = dir ? s.size() : Extension(s);
  return s.substr(0,pos) + L" (" + std::to_wstring(n) + L")" + s.substr(pos);
}
static wstring BaseName(const wstring &source, const CArchiveLink &link) {
  wstring name = source.substr(source.rfind(L'\\') + 1);
  const wstring ext = name.substr(Extension(name));
  name.resize(Extension(name));
  if (!link.VolumePaths.IsEmpty() || link.Arcs.Size() > 1) {
    const wstring suffix = name.substr(Extension(name));
    if (Same(ext,L".001") && (Same(suffix,L".7z") || Same(suffix,L".zip")))
      name.resize(Extension(name));
    else if (Same(ext,L".rar") && suffix.size() > 5 && Same(suffix.substr(0,5),L".part")
        && suffix.find_first_not_of(L"0123456789",5) == wstring::npos)
      name.resize(Extension(name));
    else if (Same(suffix,L".tar") && (Same(ext,L".gz") || Same(ext,L".xz") || Same(ext,L".bz2")))
      name.resize(Extension(name));
  }
  return name;
}

struct Disk {
  bool exists = false, dir = false;
  Info info;
  explicit Disk(const wstring &path, bool missingBase=false) {
    if (path.size() >= MAX_PATH)
      Fail(Text(L"目标路径过长", L"Output path too long"),path);
    // Only the read-only estimate may skip descendants of an absent base.
    if (missingBase) return;
    WIN32_FILE_ATTRIBUTE_DATA data;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) {
      DWORD err = GetLastError();
      if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) return;
      SystemError(path);
    }
    if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)
      Fail(Text(L"拒绝通过重解析点写入", L"Refusing to use a reparse point"), path);
    exists = true;
    dir = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    info.size = ((UInt64)data.nFileSizeHigh << 32) | data.nFileSizeLow;
    info.known = true;
    info.time = data.ftLastWriteTime;
  }
};

// Pin ancestors against rename while writing. No recursive removal, even on failure.
struct Guard {
  bool missingBase = false;
  vector<HANDLE> handles;
  vector<wstring> created;
  void Release() {
    for (HANDLE h : handles) CloseHandle(h);
    handles.clear();
  }
  ~Guard() {
    Release();
    // Remove only our own empty base directories if planning was aborted.
    for (auto it = created.rbegin(); it != created.rend(); ++it)
      RemoveDirectoryW(it->c_str());
  }
  void Pin(const wstring &path) {
    HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
        NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) SystemError(path);
    handles.push_back(h);
    BY_HANDLE_FILE_INFORMATION fi;
    if (!GetFileInformationByHandle(h, &fi) || !(fi.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        || (fi.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
      Fail(Text(L"不安全的目录", L"Unsafe directory"), path);
  }
  void Base(const wstring &path, bool readOnly = false) {
    // Local drive or UNC share. Never accept device paths.
    size_t i = 3;
    if (path.compare(0,2,L"\\\\") == 0 && path.compare(0,4,L"\\\\?\\") &&
        path.compare(0,4,L"\\\\.\\")) {
      i = path.find(L'\\',2);
      if (i == wstring::npos) Fail(Text(L"无效共享目录", L"Invalid share"),path);
      i = path.find(L'\\', i+1);
      if (i == wstring::npos) return;
      ++i;
    } else if (path.size() < 3 || path[1] != L':' || path[2] != L'\\')
      Fail(Text(L"无效输出目录", L"Invalid output directory"),path);
    while (i < path.size()) {
      const size_t end = path.find(L'\\',i);
      const wstring part = path.substr(0,end);
      if (!Valid(path.substr(i,end-i))) Fail(Text(L"无效目录",L"Invalid directory"),part);
      const Disk disk(part);
      if (readOnly) {
        if (!disk.exists) missingBase=true;
        if (disk.exists && !disk.dir) Fail(Text(L"目标目录已被文件占用",L"Output directory occupied by a file"),part);
      } else if (!disk.exists) {
        if (!CreateDirectoryW(part.c_str(),NULL)) SystemError(part);
        created.push_back(part);
      }
      if (!readOnly) Pin(part);
      if (end == wstring::npos) break;
      i = end+1;
    }
  }
};

struct Stage {
  wstring path;
  Guard lock;
  UStringVector names;
  void Create(const wstring &base) {
    GUID id;
    Check(CoCreateGuid(&id));
    wchar_t token[40];
    StringFromGUID2(id, token, 40);
    const wstring dir = Join(base, L".nsfw-" + wstring(token));
    if (!CreateDirectoryW(dir.c_str(), NULL)) SystemError(dir);
    path = dir;
    lock.Pin(path);
  }
  wstring File(UInt32 index) const { return Join(path, names[index].Ptr()); }
  ~Stage() {
    if (path.empty()) return;
    FOR_VECTOR(i, names) {
      if (names[i].IsEmpty()) continue;
      const wstring file = File(i);
      const DWORD attr = GetFileAttributesW(file.c_str());
      if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))) continue;
      if (attr & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(file.c_str(),FILE_ATTRIBUTE_NORMAL);
      DeleteFileW(file.c_str());
    }
    lock.Release();
    RemoveDirectoryW(path.c_str());
  }
};
// Compare the file the user saw with the one opened for replacement. A
// different file can have exactly the same length and modification time.
struct FileId {
  DWORD volume = 0, high = 0, low = 0;
  bool Read(HANDLE h, const Info &info) {
    BY_HANDLE_FILE_INFORMATION f;
    if (!GetFileInformationByHandle(h,&f) ||
        (f.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) ||
        ((UInt64(f.nFileSizeHigh)<<32) | f.nFileSizeLow) != info.size ||
        CompareFileTime(&f.ftLastWriteTime,&info.time)) return false;
    volume=f.dwVolumeSerialNumber;
    high=f.nFileIndexHigh;
    low=f.nFileIndexLow;
    return high || low;
  }
};

struct Entry {
  UInt32 index;
  bool dir;
  vector<wstring> parts;
  Info info;
  bool probed = false;
  wstring output;
  bool overwrite = false;
  Info previous;
  FileId id;
};

// Only confirmed overwrites need undo information. Keep both handles pinned
// until the last write. Never replace a path that appeared during recovery.
struct Replacement {
  const Entry &entry;
  UString &name;
  const UString savedName;
  const wstring staged, backup;
  HANDLE original=INVALID_HANDLE_VALUE, incoming=INVALID_HANDLE_VALUE;
  bool saved=false, installed=false;
  typedef BOOL (WINAPI *SetInfo)(HANDLE,int,void *,DWORD);
  const SetInfo set=Z7_GET_PROC_ADDRESS(SetInfo,GetModuleHandleW(L"kernel32.dll"),"SetFileInformationByHandle");

  Replacement(const Entry &e,Stage &stage): entry(e),name(stage.names[e.index]),savedName(name),staged(stage.File(e.index)),
      backup(Join(stage.path,L"old-"+std::to_wstring(e.index))) {}
  Replacement(const Replacement &)=delete;
  ~Replacement() {
    if (incoming!=INVALID_HANDLE_VALUE) CloseHandle(incoming);
    if (original!=INVALID_HANDLE_VALUE) CloseHandle(original);
  }
  bool Rename(HANDLE h,const wstring &path) const {
    // FILE_RENAME_INFO is not declared with the upstream Windows 2000 PCH.
    struct { DWORD flags; HANDLE root; DWORD bytes; wchar_t name[MAX_PATH]; } info={};
    if (path.size()>=MAX_PATH) { SetLastError(ERROR_FILENAME_EXCED_RANGE); return false; }
    info.bytes=(DWORD)(path.size()*sizeof(wchar_t));
    memcpy(info.name,path.c_str(),info.bytes);
    return set(h,3,&info,sizeof(info))!=FALSE; // FileRenameInfo, no replace
  }
  void Install() {
    if (!set) Fail(Text(L"系统不支持安全覆盖",L"Safe replacement unavailable"),entry.output);
    original=CreateFileW(entry.output.c_str(),DELETE|FILE_READ_ATTRIBUTES,FILE_SHARE_READ,
        NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (original==INVALID_HANDLE_VALUE) SystemError(entry.output);
    FileId now;
    if (!now.Read(original,entry.previous) || now.volume!=entry.id.volume ||
        now.high!=entry.id.high || now.low!=entry.id.low)
      Fail(Text(L"目标已变化，停止写入",L"Destination changed. Stopped writing."),entry.output);
    if (GetFileAttributesW(entry.output.c_str()) & FILE_ATTRIBUTE_READONLY)
      Fail(Text(L"目标文件为只读",L"Destination is read-only"),entry.output);
    incoming=CreateFileW(staged.c_str(),DELETE,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (incoming==INVALID_HANDLE_VALUE || !Rename(original,backup)) SystemError(entry.output);
    saved=true;
    if (!Rename(incoming,entry.output)) SystemError(entry.output);
    installed=true;
    name.Empty();
  }
  bool Restore() {
    if (!saved) return false;
    if (installed) {
      if (!Rename(incoming,staged)) return false;
      installed=false;
      name=savedName;
    }
    if (!Rename(original,entry.output)) return false;
    saved=false;
    return true;
  }
  bool Discard() {
    BOOL remove=TRUE;
    return set(original,4,&remove,sizeof(remove))!=FALSE; // FileDispositionInfo
  }
};
struct Folder {
  std::map<wstring, size_t, Natural> children;
  vector<Entry *> files;
  wstring output;
  bool merge = false;
};

// Keep one policy per kind (file, folder, and each type mismatch).
struct Planner {
  const CExtractOptions &opt;
  const Names &sources;
  int policy[4] = {};
  vector<Folder> tree;
  vector<size_t> order;
  wstring numbering;
  size_t next = 1;
  size_t root = 0;
  bool skipped = false;
  CompareSource *compare = NULL;
  const Stage *staged = NULL;
  CProgressDialog *progress;
  const PreviewModel *preview = NULL;
  bool missingBase = false;
  Names conflicts, numbered;
  Planner(const CExtractOptions &o, const Names &s, CProgressDialog *p): opt(o), sources(s), tree(1), progress(p) {}

  // Resolve a single item before extracting. Manual names are always leaves,
  // and run through the same checks as the initial name.
  wstring Resolve(const wstring &parent, wstring name, Names &reserved,
      bool &replace, Entry *file = nullptr, bool isRoot = false) {
    const bool dir = !file;
    if (preview) preview->CheckStop();
    if (!Valid(name)) Fail(Text(L"无效目标名称", L"Invalid destination name"),name);
    for (;;) {
      const wstring path = Join(parent,name);
      if (sources.count(path)) Fail(Text(L"目标与源压缩包重合", L"Destination is a source archive"),path);
      Disk d(path,missingBase);
      if (!d.exists) return path;
      if (!progress) { conflicts.insert(path); return path; }
      const bool mismatch = dir != d.dir;
      FileId id;
      if (file && !mismatch) {
        HANDLE h=CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
            NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
        if (h!=INVALID_HANDLE_VALUE) { id.Read(h,d.info); CloseHandle(h); }
      }
      const unsigned kind = (dir ? 1u : 0u) + (mismatch ? 2u : 0u);
      Conflict c;
      c.folder = dir;
      c.mismatch = mismatch;
      c.name = name;
      c.path = path;
      c.existing = d.info;
      if (file) c.incoming = file->info;
      c.choice = (Action)(policy[kind] ? policy[kind] : opt.BatchConflict[kind]);
      size_t n = 0;
      if (c.choice == Ask || c.choice == Auto) {
        do {
          c.suggestion = Number(name,++n,dir);
        } while (reserved.count(c.suggestion) || Disk(Join(parent,c.suggestion)).exists);
      }
      if (c.choice == Ask) {
        NBatch::Interaction waiting(progress->Tasks);
        if (file && !mismatch && compare) {
          compare->index=file->index;
          compare->staged.Empty();
          if (staged && file->probed) compare->staged=staged->File(file->index).c_str();
          compare->member.Empty();
          for (const auto &part:file->parts) {
            if (!compare->member.IsEmpty()) compare->member.Add_PathSepar();
            compare->member+=part.c_str();
          }
          c.compare=compare;
        }
        progress->RunPrompt([&](HWND owner) { c.Show(owner); });
        if (c.scope == 1) policy[kind] = c.choice;
        if (c.scope == 2) opt.BatchConflict[kind] = c.choice;
      }
      if (c.choice == Skip) { skipped = true; return L""; }
      if (c.choice == Replace && !mismatch) {
        replace = true;
        if (file) { file->previous=d.info; file->id=id; }
        return path;
      }
      if (c.choice == Auto) {
        if (isRoot) next = n + 1;
        reserved.insert(c.suggestion);
        return Join(parent,c.suggestion);
      }
      if (c.choice != Manual) throw (HRESULT)E_ABORT;
      if (!Valid(c.name) || (!Same(c.name,name) && reserved.count(c.name))) {
        NBatch::Interaction waiting(progress->Tasks);
        progress->RunPrompt([](HWND owner) {
          MessageBoxW(owner, Text(L"名称无效或已被本次输出占用，请重新输入。",
            L"Invalid name or reserved by another output. Choose a different name."),L"NSFW-Zip",MB_ICONWARNING);
        });
        continue;
      }
      name = c.name;
      reserved.insert(name);
      if (isRoot) numbering = name;
    }
  }

  void Build(vector<Entry> &entries, const wstring &base, const wstring &stem) {
    size_t fileCount = 0;
    for (Entry &e: entries) {
      if (preview) preview->CheckStop();
      if (e.parts.empty()) continue;
      size_t at = 0;
      for (size_t j = 0; j < e.parts.size() - (e.dir ? 0 : 1); ++j) {
        auto &children = tree[at].children;
        auto inserted = children.emplace(e.parts[j], tree.size());
        at = inserted.first->second;
        if (inserted.second) tree.emplace_back();
      }
      if (!e.dir) { tree[at].files.push_back(&e); ++fileCount; }
    }
    const size_t top = tree[0].files.size() + tree[0].children.size();
    if (top == 0) Fail(Text(L"没有有效内容，已保留源文件。", L"No valid content. Source retained."),stem);
    const Mode mode = opt.PlanMode;
    const bool direct = mode == AutoExtract ? top == 1 :
        (!fileCount || (top == 1 && tree[0].children.empty()));
    const bool flatten = !direct && mode == Flatten;
    const bool all = !direct && mode == AllFolders;
    if (!direct && mode != AutoExtract && !flatten) {
      while (tree[root].files.empty() && tree[root].children.size() == 1) {
        root = tree[root].children.begin()->second;
        if (mode != Collapse) break;
      }
    }
    numbering = stem;
    if (direct) tree[root].output = base;
    else {
      Names reserved;
      tree[root].output = Resolve(base, stem, reserved, tree[root].merge, nullptr, true);
      if (tree[root].output.empty()) return;
    }

    // BFS over original names gives depth then segment-by-segment natural order.
    order.push_back(root);
    vector<Entry *> flat;
    for (size_t pos = 0; pos < order.size(); ++pos) {
      if (preview) preview->CheckStop();
      Folder &f = tree[order[pos]];
      for (auto &pair : f.children) order.push_back(pair.second);
      std::stable_sort(f.files.begin(),f.files.end(),[this](Entry *a, Entry *b) {
        if (preview) preview->CheckStop();
        return Natural()(a->parts.back(), b->parts.back());
      });
      if (flatten) flat.insert(flat.end(), f.files.begin(), f.files.end());
    }
    if (flatten) {
      tree[root].files.swap(flat);
      order.resize(1);
    }
    for (size_t at : order) {
      Folder &f = tree[at];
      if (f.output.empty()) continue;
      Names reserved, assigned;
      std::map<wstring,size_t,Ordinal> counters;
      for (auto e: f.files) reserved.insert(e->parts.back());
      if (!flatten && !all)
        for (const auto &pair: f.children) reserved.insert(pair.first);
      auto allocate = [&](const wstring &raw, bool dir) {
        if (preview) preview->CheckStop();
        if (assigned.insert(raw).second) return raw;
        size_t &counter = counters[raw];
        wstring leaf;
        do { leaf = Number(raw,++counter,dir); } while (reserved.count(leaf));
        assigned.insert(leaf);
        reserved.insert(leaf);
        return leaf;
      };
      vector<wstring> leaves;
      for (auto e: f.files) leaves.push_back(allocate(e->parts.back(),false));
      if (!flatten) {
        for (const auto &pair: f.children) {
          Folder &child = tree[pair.second];
          wstring leaf;
          if (all) {
            do { leaf = Number(numbering,next++,true); } while (reserved.count(leaf));
            reserved.insert(leaf);
          } else leaf = allocate(pair.first,true);
          if (!progress && (all || leaf != pair.first)) numbered.insert(Join(f.output,leaf));
          child.output = leaf;
        }
        for (const auto &pair: f.children) {
          Folder &child = tree[pair.second];
          child.output = Resolve(f.output, child.output, reserved, child.merge);
        }
      }
      for (size_t i = 0; i < leaves.size(); ++i) {
        if (preview) preview->CheckStop();
        Entry *e = f.files[i];
        e->output = Resolve(f.output, leaves[i], reserved, e->overwrite, e);
        if (!progress && leaves[i] != e->parts.back()) numbered.insert(e->output);
      }
    }
    opt.OutputBase=base.c_str();
    opt.ActualFolder=(!direct ? tree[root].output :
        (tree[0].children.size()==1 && tree[0].files.empty() ?
          tree[tree[0].children.begin()->second].output : base)).c_str();
    if (direct && top == 1 && tree[0].files.size() == 1)
      opt.ActualFile=tree[0].files[0]->output.c_str();
    if (direct) tree[root].output.clear(); // base already exists
  }

  void WriteOutputs(const vector<Entry> &entries, Stage &stage, IArchiveExtractCallback *progress,
      Guard &pins, std::deque<Replacement> &replacements, size_t &dirs) {
    for (size_t index : order) {
      const Folder &f = tree[index];
      if (f.output.empty()) continue;
      Check(progress->SetCompleted(NULL));
      if (!f.merge) {
        if (!CreateDirectoryW(f.output.c_str(),NULL)) SystemError(f.output);
        ++dirs;
      }
      pins.Pin(f.output);
    }
    for (const Entry &e : entries) {
      if (e.output.empty()) continue;
      Check(progress->SetCompleted(NULL));
      Disk now(e.output);
      if (now.exists != e.overwrite || now.dir ||
          (now.exists && (e.previous.size != now.info.size ||
              CompareFileTime(&e.previous.time,&now.info.time) != 0)))
        Fail(Text(L"目标已变化，停止写入", L"Destination changed. Stopped writing."),e.output);
      if (e.overwrite) {
        replacements.emplace_back(e,stage);
        replacements.back().Install();
      } else {
        if (!MoveFileExW(stage.File(e.index).c_str(),e.output.c_str(),0)) SystemError(e.output);
        stage.names[e.index].Empty();
      }
    }
  }

  void Commit(const vector<Entry> &entries, Stage &stage, IArchiveExtractCallback *progress,
      UString &partialFolder) {
    Guard pins;
    std::deque<Replacement> replacements;
    size_t dirs=0;
    wstring reason;
    try {
      WriteOutputs(entries,stage,progress,pins,replacements,dirs);
    } catch (wstring &s) {
      reason.swap(s);
    } catch (...) {
      // Preserve cancellation and the original HRESULT.
      for (auto &r:replacements) r.Restore();
      throw;
    }
    size_t restored=0, kept=0;
    const bool failed=!reason.empty();
    for (auto &r:replacements) {
      if (failed) {
        if (r.Restore()) ++restored;
      } else if (r.Discard()) r.saved=false;
      if (r.saved) ++kept;
    }
    if (!failed && !kept) return;
    for (const auto &r:replacements) {
      if (r.saved) {
        reason+=wstring(L"\n")+Text(L"原文件保留在  ",L"Original retained at  ")+r.backup+
            L"\n"+Text(L"原路径  ",L"Original path  ")+r.entry.output;
      }
    }
    // Count actual destinations after recovery, excluding filtered and skipped entries.
    size_t total=0, done=0;
    const Entry *first=NULL,*last=NULL;
    for (const Entry &e:entries) {
      if (e.output.empty()) continue;
      ++total;
      if (!stage.names[e.index].IsEmpty()) continue;
      if (!done++) first=&e;
      last=&e;
    }
    using std::to_wstring;
    wstring report=!failed ? Text(L"文件已写入，未能清理原文件",L"Files written. Could not remove backups.") :
        done ? Text(L"仅写入部分文件",L"Some files were written") :
        Text(L"未写入文件",L"No files were written");
    report+=L"  "+to_wstring(done)+L"/"+to_wstring(total);
    if (dirs) report+=Text(L"    新建目录  ",L"    Folders created  ")+to_wstring(dirs);
    if (restored) report+=Text(L"    已恢复原文件  ",L"    Originals restored  ")+to_wstring(restored);
    if (kept) report+=Text(L"    保留备份  ",L"    Backups retained  ")+to_wstring(kept);
    if (done || dirs) partialFolder=opt.ActualFolder;
    report+=L"\n"+wstring(Text(L"输出目录  ",L"Output folder  "))+opt.ActualFolder.Ptr();
    if (first) report+=L"\n"+wstring(Text(L"已写入  ",L"Written  "))+first->output;
    if (last!=first) report+=L"\n"+wstring(Text(L"最后写入  ",L"Last written  "))+last->output;
    throw report+L"\n"+reason;
  }
};

static void RejectSpecial(IInArchive *archive, UInt32 i, const wstring &path) {
  for (PROPID prop : {kpidSymLink, kpidHardLink, kpidCopyLink, kpidAttrib, kpidPosixAttrib,
      kpidIsAnti, kpidIsAltStream, kpidPosition}) {
    NWindows::NCOM::CPropVariant value;
    Check(archive->GetProperty(i,prop,&value));
    if (value.vt == VT_EMPTY) continue;
    if ((prop == kpidIsAnti || prop == kpidIsAltStream) && value.vt == VT_BOOL &&
        value.boolVal == VARIANT_FALSE) continue;
    if (value.vt == VT_UI4 && (prop == kpidAttrib || prop == kpidPosixAttrib)) {
      const DWORD attr = value.ulVal;
      const DWORD mode = prop == kpidAttrib ? (attr >> 16) : attr;
      if ((mode & 0170000) != 0120000 && (prop != kpidAttrib || !(attr & FILE_ATTRIBUTE_REPARSE_POINT)))
        continue;
    }
    Fail(Text(L"无法安全提取链接或特殊条目", L"Unsafe link or special item"),path);
  }
}

static void Decode(const CArc &arc, Stage &stage, const CRecordVector<UInt32> &indices,
    const CExtractOptions &opt, UInt64 packSize, IFolderArchiveExtractCallback *ui,
    CArchiveExtractCallback *ecs) {
  if (indices.IsEmpty()) return;
  UStringVector empty;
  const wstring dir = stage.path + L"\\";
  ecs->Init(opt.NtOptions,NULL,&arc,ui,false,false,dir.c_str(),empty,false,packSize);
  ecs->StageNames = &stage.names;
  ecs->StageFailed = false;
  struct Reset { CArchiveExtractCallback *ecs; ~Reset() { ecs->StageNames = NULL; } } reset{ecs};
  CArchiveExtractCallback_Closer closer(ecs);
  IArchiveExtractCallback *cb = ecs;
  Check(arc.Archive->Extract(indices.ConstData(), indices.Size(), 0, cb));
  Check(closer.Close());
  if (ecs->StageFailed)
    Fail(Text(L"解压或数据校验失败，未提交输出", L"Extraction or validation failed. No output committed."),arc.Path.Ptr());
  FOR_VECTOR(i, indices) {
    const UInt32 index = indices[i];
    const wstring file = stage.File(index);
    Disk extracted(file);
    UInt64 expected = 0;
    bool known = false;
    Check(arc.GetItem_Size(index,expected,known));
    if (!extracted.exists || extracted.dir || (known && extracted.info.size != expected)) {
      UString original;
      Check(arc.GetItem_Path(index,original));
      Fail(Text(L"未完整提取", L"Incomplete extraction"), original.Ptr());
    }
  }
}
static void Scan(const CArc &arc,const CExtractOptions &options,IFolderArchiveExtractCallback *ui,
    Stage &stage,vector<Entry> &entries,CRecordVector<UInt32> &probes,
    CRecordVector<UInt32> &filtered,PreviewModel *preview) {
  UInt32 count;
  Check(arc.Archive->GetNumberOfItems(&count));
  for (UInt32 i = 0; i < count; ++i) {
    if (ui && (i & 255) == 0) Check(ui->SetCompleted(NULL));
    if (preview) preview->CheckStop();
    else stage.names.AddNew();
    if (arc.Ask_Aux) {
      bool aux = false;
      Check(Archive_IsItem_Aux(arc.Archive,i,aux));
      if (aux) continue;
    }
    CReadArcItem item;
    Check(arc.GetItem(i,item));
    wstring path(item.Path.Ptr(),item.Path.Len());
    auto parts = Parts(path,item.IsDir);
    const bool omit=parts.empty() || (options.CleanMetadata && Metadata(parts,item.IsDir));
    if (preview) {
      std::replace(path.begin(),path.end(),L'/',L'\\');
      if (!path.empty() && path.back()==L'\\') path.pop_back();
      preview->original.push_back({path,omit ? Text(L"过滤",L"filtered") : L"",item.IsDir,i});
    }
    if (omit) {
      if (!preview && options.DeleteSource && !item.IsDir) {
        RejectSpecial(arc.Archive,i,path);
        stage.names[i]=(std::to_wstring(i)+L".filtered").c_str();
        filtered.Add(i);
      }
      continue;
    }
    RejectSpecial(arc.Archive,i,path);
    Entry e;
    e.index = i;
    e.dir = item.IsDir;
    e.parts.swap(parts);
    if (!e.dir) {
      Check(arc.GetItem_Size(i,e.info.size,e.info.known));
      const wstring &leaf = e.parts.back();
      if (!preview) {
        CArcTime time;
        Check(arc.GetItem_MTime(i,time));
        if (time.Def) e.info.time = time.FT;
        const wstring ext = leaf.substr(Extension(leaf));
        stage.names[i] = (std::to_wstring(i) + (ext.size() < 20 ? ext : L"")).c_str();
      }
      if (options.CleanMetadata && leaf.compare(0,2,L"._") == 0) {
        if (preview) preview->original.back().note=Text(L"待确认",L"pending");
        probes.Add(i);
        e.probed = true;
      }
    }
    entries.push_back(std::move(e));
  }
}
} // namespace

// Private to one open preview. Publish a scan only after it finishes.
struct PreviewIndex {
  vector<Entry> entries;
  bool clean, pending;
};

void PreviewModel::Build(const CArchiveLink &link,const UString &source,const PreviewOptions &p) {
  target=(size_t)-1;
  filtered=false;
  const CArc &arc=link.Arcs.Back();
  wstring base=p.base.Ptr();
  if (base.empty()) throw wstring(Text(L"请选择目标目录",L"Choose an output folder"));
  if (p.mode==Ordinary && !p.suffix.IsEmpty()) base=Join(base,p.suffix.Ptr());
  if (p.mode==Ordinary)
    for (size_t pos=0;(pos=base.find(L'*',pos))!=wstring::npos;pos+=arc.DefaultName.Len())
      base.replace(pos,1,arc.DefaultName.Ptr());
  base=Full(base);
  Guard check;
  check.Base(base,true);
  basePath=base;
  destination=base;
  const wstring stem=BaseName(source.Ptr(),link);
  if (arc.FormatIndex>=0) {
    const UString &format=p.codecs->Formats[(unsigned)arc.FormatIndex].Name;
    if (format.IsEqualTo_Ascii_NoCase("gzip") || format.IsEqualTo_Ascii_NoCase("bzip2") ||
        format.IsEqualTo_Ascii_NoCase("xz")) {
      const wchar_t *ext=PathFindExtensionW(source.Ptr());
      if (Same(ext,L".tgz") || Same(ext,L".tbz2") || Same(ext,L".txz") ||
          Same(PathFindExtensionW(stem.c_str()),L".tar")) {
        summary=Text(L"内部 TAR 目录待确认，需要读取压缩内容。",L"Pending: the inner TAR requires decoding.");
        return;
      }
    }
  }
  CExtractOptions opt;
  opt.PlanMode=p.mode;
  opt.CleanMetadata=p.mode>=Rename && p.clean;
  if (!index || index->clean!=opt.CleanMetadata) {
    index.reset();
    original.clear();
    originalDirty=true;
    auto scan=std::make_shared<PreviewIndex>();
    Stage stage;
    CRecordVector<UInt32> probes,filtered;
    Scan(arc,opt,NULL,stage,scan->entries,probes,filtered,this);
    scan->clean=opt.CleanMetadata;
    scan->pending=!probes.IsEmpty();
    index=scan;
  }
  auto &entries=index->entries;
  for (auto &e:entries) e.output.clear();
  Names sources,dirs,files;
  FOR_VECTOR(i,*p.archives) sources.insert(Full((*p.archives)[i].Ptr()));
  FOR_VECTOR(i,link.VolumePaths) sources.insert(Full(link.VolumePaths[i].Ptr()));
  Planner plan(opt,sources,NULL);
  plan.preview=this;
  plan.missingBase=check.missingBase;
  if (p.mode!=Ordinary && !entries.empty()) {
    plan.Build(entries,base,stem);
    if (!opt.ActualFolder.IsEmpty()) destination=opt.ActualFolder.Ptr();
    if (!opt.ActualFile.IsEmpty()) destination=opt.ActualFile.Ptr();
    for (size_t i:plan.order)
      if (!plan.tree[i].output.empty()) dirs.insert(plan.tree[i].output);
  }
  bool eliminate=p.eliminate;
  if (p.mode==Ordinary) {
    for (const auto &e:entries)
      if (!Same(e.parts.front(),PathFindFileNameW(base.c_str())) || (!e.dir && e.parts.size()==1))
        eliminate=false;
    for (auto &e:entries) {
      CheckStop();
      if (p.noPaths && e.dir) continue;
      wstring path=base;
      for (size_t j=p.noPaths?e.parts.size()-1:(eliminate?1:0);j<e.parts.size();++j) {
        path=Join(path,e.parts[j]);
        if (j+1<e.parts.size() || e.dir) dirs.insert(path);
      }
      if (!e.dir) e.output=path;
    }
  }
  // Implicit folders have no archive item number. Follow the same planner
  // nodes as extraction, including renamed, collapsed and flattened parents.
  wstring folderOutput;
  if (!selected.folder.empty()) {
    const auto parts=Parts(selected.folder,true);
    if (p.mode==Ordinary) {
      folderOutput=base;
      if (!p.noPaths)
        for (size_t j=eliminate?1:0;j<parts.size();++j) folderOutput=Join(folderOutput,parts[j]);
    } else {
      size_t at=0;
      for (const auto &part:parts) {
        const auto &children=plan.tree[at].children;
        const auto it=children.find(part);
        if (it==children.end()) { filtered=true; break; }
        at=it->second;
      }
      if (!filtered) {
        folderOutput=plan.tree[at].output;
        if (folderOutput.empty()) folderOutput=destination;
      }
    }
  } else if (selected.Active()) filtered=true;
  size_t conflicts=0,unknown=0,numbered=0,rows=0;
  UInt64 bytes=0;
  auto add=[&](const wstring &path,bool dir,bool pending) {
    CheckStop();
    wstring note;
    auto mark=[&](const wchar_t *tag) { if (!note.empty()) note+=L" · "; note+=tag; };
    if (pending) mark(Text(L"待确认",L"pending"));
    if (plan.numbered.count(path)) { ++numbered; mark(Text(L"自动编号",L"numbered")); }
    if (plan.conflicts.count(path) || (p.mode==Ordinary && Disk(path,check.missingBase).exists)) {
      mark(Text(L"磁盘冲突",L"disk conflict")); ++conflicts;
    }
    if (!dir && (!files.insert(path).second || dirs.count(path))) mark(Text(L"包内重名",L"duplicate"));
    const size_t offset=base.size()+(base.back()==L'\\'?0:1);
    // A new base often changes only the absolute destination. Still check
    // every disk conflict before reusing the displayed relative paths.
    if (rows==output.size()) {
      outputDirty=true;
      output.push_back({path.substr(offset),note,dir});
    } else {
      auto &line=output[rows];
      if (line.dir!=dir || line.note!=note || path.compare(offset,wstring::npos,line.path)!=0) {
        outputDirty=true;
        line={path.substr(offset),note,dir};
      }
    }
    ++rows;
  };
  for (const auto &dir:dirs) {
    if (!folderOutput.empty() && Same(dir,folderOutput)) target=rows;
    add(dir,true,false);
  }
  size_t count=0,omitted=0;
  for (const auto &e:entries) if (!e.output.empty()) {
    if (e.index==selected.file) {
      filtered=false;
      target=rows;
    }
    add(e.output,false,e.probed);
    ++count;
    if (!e.info.known || e.info.size>~UInt64(0)-bytes) ++unknown;
    else bytes+=e.info.size;
  }
  if (rows!=output.size()) { outputDirty=true; output.resize(rows); }
  for (const auto &line:original) if (line.note==Text(L"过滤",L"filtered")) ++omitted;
  using std::to_wstring;
  summary=to_wstring(count)+Text(L" 个文件，",L" files, ")+to_wstring(dirs.size())+
      Text(L" 个目录，",L" folders, ")+to_wstring(bytes)+Text(L" 字节",L" bytes");
  if (unknown) summary+=Text(L" + 大小未知 ",L" + unknown ")+to_wstring(unknown);
  summary+=Text(L"    过滤 ",L"    Filtered ")+to_wstring(omitted)+Text(L"    编号 ",L"    Numbered ")+to_wstring(numbered)
      +Text(L"    冲突 ",L"    Conflicts ")+to_wstring(conflicts);
  if (entries.empty()) summary+=Text(L"\r\n没有有效内容",L"\r\nNo valid content");
  else if (index->pending) summary+=Text(L"\r\n待确认项暂按保留估算，实际结构可能变化。",L"\r\nPending items included. Layout may change.");
  else if (conflicts) summary+=Text(L"\r\n冲突暂按原名展示，解压时重新检查。",L"\r\nNames shown before conflict resolution. Rechecked on extraction.");
}

HRESULT DecodeTar(const CArc &arc,const FString &dir,const CExtractOptions &options,
    IFolderArchiveExtractCallback *ui,CArchiveExtractCallback *ecs)
try {
  Stage stage;
  stage.path=dir.Ptr();
  stage.names.Add(L"content.tar");
  CRecordVector<UInt32> indices;
  indices.Add(0);
  Decode(arc,stage,indices,options,0,ui,ecs);
  stage.path.clear(); // the batch owns the TAR until the inner handler closes
  return S_OK;
} catch (HRESULT hr) { return hr; }
  catch (const wstring &) { return E_FAIL; }

HRESULT ExtractPlanned(const CArchiveLink &link, const UString &src,
    const UStringVector &sources, const CExtractOptions &options, UInt64 packSize,
    IFolderArchiveExtractCallback *ui, CArchiveExtractCallback *ecs, UString &error, CProgressDialog &progress,
    UString &partialFolder)
try {
  const CArc &arc = link.Arcs.Back();
  const wstring source = Full(src.Ptr());
  const size_t slash = source.rfind(L'\\');
  const wstring base = options.BesideSource ? Full(source.substr(0,slash+1)) : Full(options.OutputDir.Ptr());
  Names protectedFiles;
  FOR_VECTOR(i,sources) protectedFiles.insert(Full(sources[i].Ptr()));
  FOR_VECTOR(i,link.VolumePaths) protectedFiles.insert(Full(link.VolumePaths[i].Ptr()));
  Guard ancestors;
  Stage stage;
  vector<Entry> entries;
  CRecordVector<UInt32> probes, output, filtered;
  Scan(arc,options,ui,stage,entries,probes,filtered,NULL);
  if (entries.empty())
    Fail(Text(L"没有有效内容，已保留源文件。", L"No valid content. Source retained."),source);
  ancestors.Base(base);
  if (!probes.IsEmpty() || !filtered.IsEmpty()) {
    stage.Create(base);
    Decode(arc,stage,filtered,options,packSize,ui,ecs);
    Decode(arc,stage,probes,options,packSize,ui,ecs);
    for (auto &e: entries)
      if (e.probed && AppleDouble(stage.File(e.index))) e.parts.clear();
  }
  Planner plan(options,protectedFiles,&progress);
  plan.compare=&ecs->Compare;
  plan.staged=&stage;
  plan.Build(entries,base,options.CompoundName.IsEmpty()?BaseName(source,link):wstring(options.CompoundName.Ptr()));
  for (auto &e : entries)
    if (!e.output.empty() && !e.probed) output.Add(e.index);
  if (!output.IsEmpty() && stage.path.empty()) stage.Create(base);
  Decode(arc,stage,output,options,packSize,ui,ecs);
  plan.Commit(entries,stage,ecs,partialFolder);
  ancestors.created.clear();
  ecs->ConflictSkipped=plan.skipped;
  if (plan.skipped)
    Fail(Text(L"已跳过部分项目，保留源文件。", L"Some items were skipped. Source retained."),source);
  return S_OK;
} catch (const wstring &s) {
  error = s.c_str();
  return E_FAIL;
} catch (HRESULT hr) {
  if (hr != E_ABORT) {
    error = src;
    error.Add_LF();
    error += NWindows::NError::MyFormatMessage(hr);
  }
  return FAILED(hr) ? hr : E_FAIL;
}
}
#pragma warning(pop)
