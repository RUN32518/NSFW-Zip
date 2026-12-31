#pragma once
#include <algorithm>
#include <vector>
#include <wincodec.h>
#include "../../../Common/MyCom.h"

namespace NThumbnail {
const unsigned kMaxBytes=32u<<20;
inline WICBitmapTransformOptions Orientation(IWICBitmapFrameDecode *frame)
{
  CMyComPtr<IWICMetadataQueryReader> reader;
  if (FAILED(frame->GetMetadataQueryReader(&reader))) return WICBitmapTransformRotate0;
  const WICBitmapTransformOptions transforms[]={
    WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180,
    WICBitmapTransformFlipVertical,
    (WICBitmapTransformOptions)(WICBitmapTransformRotate90|WICBitmapTransformFlipHorizontal),
    WICBitmapTransformRotate90,
    (WICBitmapTransformOptions)(WICBitmapTransformRotate270|WICBitmapTransformFlipHorizontal),
    WICBitmapTransformRotate270};
  for (const wchar_t *key : {L"/app1/ifd/{ushort=274}",L"/ifd/{ushort=274}"}) {
    PROPVARIANT v={};
    reader->GetMetadataByName(key,&v);
    const unsigned n=v.vt==VT_UI2?v.uiVal:0;
    PropVariantClear(&v);
    if (n && n<=8) return transforms[n-1];
  }
  return WICBitmapTransformRotate0;
}
typedef std::vector<Byte> Bytes;

enum class DecodeIssue { Failed, Unsupported, Dimensions };

inline bool Decode(IWICImagingFactory *factory,Bytes &bytes,int side,Bytes &pixels,
    DecodeIssue *issue=nullptr)
{
  CMyComPtr<IWICStream> stream;
  CMyComPtr<IWICBitmapDecoder> decoder;
  CMyComPtr<IWICBitmapFrameDecode> frame;
  CMyComPtr<IWICBitmapScaler> scaler;
  CMyComPtr<IWICFormatConverter> converter;
  UINT w=0,h=0;
  if (issue) *issue=DecodeIssue::Failed;
  if (bytes.empty() || FAILED(factory->CreateStream(&stream)) ||
      FAILED(stream->InitializeFromMemory(bytes.data(),(DWORD)bytes.size()))) return false;
  const HRESULT hr=factory->CreateDecoderFromStream(stream,NULL,WICDecodeMetadataCacheOnDemand,&decoder);
  if (FAILED(hr)) {
    if (issue && (hr==WINCODEC_ERR_COMPONENTNOTFOUND || hr==WINCODEC_ERR_UNKNOWNIMAGEFORMAT))
      *issue=DecodeIssue::Unsupported;
    return false;
  }
  if (FAILED(decoder->GetFrame(0,&frame)) || FAILED(frame->GetSize(&w,&h)) || !w || !h) return false;
  if (w>65535 || h>65535 || (UInt64)w*h>64000000) {
    if (issue) *issue=DecodeIssue::Dimensions;
    return false;
  }
  CMyComPtr<IWICBitmapSource> embedded;
  CMyComPtr<IWICBitmapFlipRotator> rotated;
  IWICBitmapSource *source=frame;
  UINT tw=0,th=0;
  if (SUCCEEDED(frame->GetThumbnail(&embedded)) && embedded &&
      SUCCEEDED(embedded->GetSize(&tw,&th)) && tw && th && tw<=w && th<=h &&
      (std::max)(tw,th)>=(unsigned)side) {
    source=embedded;
    w=tw;
    h=th;
  }
  const WICBitmapTransformOptions transform=Orientation(frame);
  if (transform!=WICBitmapTransformRotate0 && SUCCEEDED(factory->CreateBitmapFlipRotator(&rotated)) &&
      SUCCEEDED(rotated->Initialize(source,transform))) {
    source=rotated;
    if ((unsigned)transform&1) std::swap(w,h);
  }
  const UINT longest=(std::max)(w,h);
  w=(std::max)(1u,w*(UINT)side/longest);
  h=(std::max)(1u,h*(UINT)side/longest);
  if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
      FAILED(scaler->Initialize(source,w,h,WICBitmapInterpolationModeFant)) ||
      FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(scaler,GUID_WICPixelFormat32bppPBGRA,
        WICBitmapDitherTypeNone,NULL,0,WICBitmapPaletteTypeCustom))) return false;
  const UINT stride=(UINT)side*4;
  pixels.resize((size_t)side*stride);
  UINT off=(((UINT)side-h)/2)*stride+(((UINT)side-w)/2)*4;
  if (SUCCEEDED(converter->CopyPixels(NULL,stride,(UINT)pixels.size()-off,pixels.data()+off))) return true;
  pixels.clear();
  return false;
}

}
