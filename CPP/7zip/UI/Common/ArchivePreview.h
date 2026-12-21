// Local, bounded metadata exchange between Explorer and the archive reader.
#pragma once

namespace NPreview {
const unsigned MaxRows = 30;
const unsigned DefaultRows = 6;
struct Request {
  wchar_t path[4096];
  unsigned files, folders, more;
  UInt64 bytes;
  unsigned shown;
  wchar_t lines[MaxRows][80];
  // Type information is independent of display truncation and menu escaping.
  unsigned directoryMask;
  wchar_t extensions[MaxRows][20];
};
int ReadMenu(const UString &mapping);
}
