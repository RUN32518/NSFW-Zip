#pragma once
#include "../../../Common/MyString.h"
#include "../Common/PlanMode.h"
class CCodecs;
namespace NPlan {
struct PreviewOptions {
  CCodecs *codecs = NULL;
  const UStringVector *archives = NULL;
  UString base, suffix, password, originalBase, suggestedBase;
  bool clean = false, noPaths = false, eliminate = false;
  Mode mode = Ordinary;
  unsigned fileCP = 0, passwordCP = 0;
  ~PreviewOptions() { password.Wipe_and_Empty(); }
};
bool Preview(HWND owner, PreviewOptions &options);

struct CompareSource {
  CCodecs *codecs = NULL;
  UString archive, member, staged;
  UInt32 index = 0;
  const UString *password = NULL;
  void Show(HWND owner, const wchar_t *target, const FILETIME &modified, UInt64 size,
      const FILETIME &incomingTime, const UInt64 *incomingSize) const;
};
}
