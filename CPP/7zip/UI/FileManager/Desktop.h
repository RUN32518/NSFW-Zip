#pragma once
#include "../../../Common/MyString.h"
#include "../../../Common/MyBuffer.h"
#include "DesktopRes.h"

namespace NDesk {
const wchar_t *Tr(const wchar_t *zh, const wchar_t *en);
UInt32 Read(const wchar_t *name, UInt32 fallback = 0);
bool Save(const wchar_t *name, UInt32 value);
void FillCP(HWND box, bool password, UInt32 cp);
UInt32 SelectedCP(HWND box);
bool ZipPath(const UString &path);
bool ValidCP(UInt32 cp);
void BeginEncodingBatch();
bool TransferSettings(HWND owner,unsigned command);
void ClearSamples();
void CaptureSamples(AStringVector &names,UInt32 &automatic);
UInt32 ChooseCP(HWND owner, UInt32 current,const AStringVector *names,UInt32 automatic,const UString &path);
extern UInt32 fileCP, passwordCP, detected;
extern bool menuPreview;
void SetThumbnailCodePages(UINT names,UINT passwords);
extern bool batch, reuse, skip, retry, allowSkip, zip;
extern UString archive;
extern UString retryMessage;
// Panel workers carry only the prompt path and encoding. The existing
// callbacks retain ownership of any password.
struct PasswordContext {
  UString path;
  UInt32 cp = 0;
};
class PasswordScope {
  PasswordContext *previous;
  PasswordScope(const PasswordScope &) = delete;
  PasswordScope &operator=(const PasswordScope &) = delete;
public:
  explicit PasswordScope(PasswordContext &context);
  ~PasswordScope();
};
const UString &PasswordArchive();
bool PasswordIsZip();
UInt32 &PasswordCodePage();
void Manager(HWND owner);
void FillPasswords(HWND combo,CByteBuffer &version);
bool PickPassword(HWND dialog,HWND combo,CByteBuffer &version);
HWND EditOf(HWND combo);
bool DrawPassword(const DRAWITEMSTRUCT &item);
}

namespace NDesk {
bool IsHoneyview(const UString &path);
UString FindHoneyview();
bool UseHoneyview();
UString ViewerPath();
bool SaveViewerPath(const UString &path);
}
