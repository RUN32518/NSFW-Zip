#pragma once
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "Inspect.h"
struct CArchiveLink;
namespace NPlan {
struct PreviewSelection {
  unsigned file=(unsigned)-1;
  std::wstring folder;
  bool Active() const { return file!=(unsigned)-1 || !folder.empty(); }
};
struct PreviewLine {
  std::wstring path, note;
  bool dir;
  unsigned index=(unsigned)-1;
};
struct PreviewIndex;
struct PreviewModel {
  std::atomic<bool> stop{false};
  void CheckStop() const { if (stop) throw E_ABORT; }
  std::shared_ptr<PreviewIndex> index;
  bool originalDirty=true, outputDirty=true;
  PreviewSelection selected;
  size_t target=(size_t)-1;
  bool filtered=false;
  std::vector<PreviewLine> original, output;
  std::wstring basePath, destination, summary;
  void Build(const CArchiveLink &link,const UString &source,const PreviewOptions &p);
};
}
