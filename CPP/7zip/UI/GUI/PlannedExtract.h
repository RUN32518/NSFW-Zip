#pragma once
#include "../Common/Extract.h"

namespace NPlan {
HRESULT ExtractPlanned(const CArchiveLink &link, const UString &source,
    const UStringVector &sources, const CExtractOptions &options, UInt64 packSize,
    IFolderArchiveExtractCallback *ui, CArchiveExtractCallback *callback, UString &error);
}
