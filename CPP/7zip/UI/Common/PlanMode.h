#pragma once

namespace NPlan {
enum Mode { Ordinary, AutoExtract, Rename, Collapse, Flatten, AllFolders };

inline Mode Parse(const UString &arg)
{
  if (arg == L"--auto") return AutoExtract;
  if (arg == L"--rename") return Rename;
  if (arg == L"--rename-collapse") return Collapse;
  if (arg == L"--rename-merge") return Flatten;
  if (arg == L"--rename-all") return AllFolders;
  return Ordinary;
}
}
