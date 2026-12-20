#pragma once
#include "../../../Windows/ProcessUtils.h"
#include "../../../Windows/FileDir.h"
#include "Panel.h"

struct CImagePreview
{
  NWindows::NFile::NDir::CTempDir directory;
  FString selected;
  bool Open(HWND window, IFolderFolder *folder, unsigned index, const UString &name,
      CFolderLink &link, bool outer, NWindows::CProcess &process);
};
