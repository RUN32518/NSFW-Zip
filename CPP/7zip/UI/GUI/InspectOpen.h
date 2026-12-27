#pragma once
#include "../Common/Extract.h"
#include "../FileManager/Desktop.h"
namespace NPlan {
// Separate reader. Never change the active extraction's password or progress.
struct Inspection: IOpenCallbackUI {
  UString password;
  bool requested=false;
  virtual HRESULT Open_CheckBreak() override { return S_OK; }
  HRESULT Open_SetTotal(const UInt64 *,const UInt64 *) override { return Open_CheckBreak(); }
  HRESULT Open_SetCompleted(const UInt64 *,const UInt64 *) override { return Open_CheckBreak(); }
  HRESULT Open_Finished() override { return Open_CheckBreak(); }
  HRESULT Open_CryptoGetTextPassword(BSTR *out) override {
    requested=true;
    return password.IsEmpty()?E_ABORT:StringToBstr(password,out);
  }
  HRESULT Open(CArchiveLink &link,CCodecs *codecs,const UString &path) {
    COpenOptions op;
    CObjectVector<COpenType> types;
    CIntVector excluded;
    op.codecs=codecs;
    op.filePath=path;
    op.types=&types;
    op.excludedFormats=&excluded;
    op.props=NULL;
    return link.Open_Strict(op,this);
  }
  virtual ~Inspection() { password.Wipe_and_Empty(); }
};
struct InspectSettings {
  const unsigned file=NDesk::fileCP, pw=NDesk::passwordCP, detected=NDesk::detected;
  const bool menu=NDesk::menuPreview;
  InspectSettings() { NDesk::menuPreview=true; }
  ~InspectSettings() {
    NDesk::fileCP=file; NDesk::passwordCP=pw; NDesk::detected=detected; NDesk::menuPreview=menu;
  }
};
}
