#pragma once
#include <string>

namespace NImage {
inline bool HasExt(const wchar_t *name, const wchar_t *list)
{
  const wchar_t *dot=wcsrchr(name,L'.');
  if (!dot || !dot[1] || wcslen(dot)>8) return false;
  std::wstring key=L" ";
  for (++dot; *dot; ++dot) {
    wchar_t c=*dot;
    if (c>=L'A' && c<=L'Z') c=(wchar_t)(c+32);
    if ((c<L'a'||c>L'z') && (c<L'0'||c>L'9')) return false;
    key+=c;
  }
  key+=L" ";
  return wcsstr(list,key.c_str())!=NULL;
}
}
inline bool IsPreviewImage(const wchar_t *name)
{
  return NImage::HasExt(name,L" jpg jpeg jpe jfif png apng gif bmp dib webp tif tiff ico avif heic heif jxl jp2 j2k jxr tga psd dds pcx dng cr2 cr3 nef arw raf orf rw2 pef ");
}
