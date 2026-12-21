#pragma once
#include "../Common/Extract.h"

namespace NBatch {
class Jobs {
  struct State;
  State *state;
  Jobs(const Jobs &);
  Jobs &operator=(const Jobs &);
public:
  Jobs(const UStringVector &paths, const CExtractOptions &options);
  ~Jobs();
  unsigned Index(unsigned pos) const;
  bool Begin(unsigned index,UString &errors);
  void OpenFailed(UString &errors);
  void Volumes(const CArchiveLink &link);
  HRESULT Expand(const CArchiveLink &outer,CArchiveLink &inner,COpenOptions &open,
      IOpenCallbackUI *callback,IFolderArchiveExtractCallback *ui,CArchiveExtractCallback *ecs,UString &error);
  // False only when extraction succeeded but source removal did not.
  bool Finish(bool complete,UString &errors);
  void Report(UString &errors);
};
}
