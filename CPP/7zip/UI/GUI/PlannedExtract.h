#pragma once
#include "../Common/Extract.h"

class CProgressDialog;
namespace NPlan {
HRESULT DecodeTar(const CArc &arc,const FString &dir,const CExtractOptions &options,
    IFolderArchiveExtractCallback *ui,CArchiveExtractCallback *ecs);
HRESULT ExtractPlanned(const CArchiveLink &link, const UString &source,
    const UStringVector &sources, const CExtractOptions &options, UInt64 packSize,
    IFolderArchiveExtractCallback *ui, CArchiveExtractCallback *callback, UString &error, CProgressDialog &progress,
    UString &partialFolder);
}
