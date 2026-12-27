#pragma once
#include <string>
#include <vector>
#include "Inspect.h"
struct CArchiveLink;
namespace NPlan {
struct PreviewLine {
  std::wstring path, note;
  bool dir;
};
struct PreviewModel {
  std::vector<PreviewLine> original, output;
  std::wstring basePath, destination, summary;
  void Build(const CArchiveLink &link,const UString &source,const PreviewOptions &p);
};
}
