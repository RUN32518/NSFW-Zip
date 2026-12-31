#pragma once
#include "../../../../C/NsfwZip.h"
#include "ContextMenuFlags.h"
#include "../../../Windows/Registry.h"

// Stable layout IDs, independent of Shell command offsets and translated text.
namespace NLayout {
enum { Open=16, OpenAs, Test, Add, Email, Seven, SevenEmail, Zip, ZipEmail,
       Hash, Root, Preview, Count, Sep=254, Limit=80 };
// Root keeps its original ID. Only the top-level editor can list it.
inline UInt32 All(unsigned level) {
  return ((1u<<Count)-1) & ~(level ? (1u<<Root) : 0u);
}
inline unsigned ListKey(unsigned index,unsigned level) {
  return level && index>=Root ? index+1 : index;
}
inline UInt32 OldFlag(unsigned id) {
  const unsigned bits[]={0,1,2,0,0,0,0,0,0,0,0,0,0,0,0,0,5,6,4,8,10,9,11,12,13,31};
  return id>=Root || (id>=3 && id<16) ? 0 : (UInt32)1<<bits[id];
}
struct Level {
  UInt32 enabled;
  unsigned size;
  Byte order[Limit];
  bool Has(unsigned id) const { return id<Count && (enabled & ((UInt32)1<<id))!=0; }
  void Set(unsigned id,bool on) {
    if (on) enabled|=(UInt32)1<<id;
    else enabled&=~((UInt32)1<<id);
  }
  bool Valid(unsigned level,bool legacy=false) const {
    if (size>Limit) return false;
    UInt32 seen=0;
    for (unsigned i=0;i<size;i++) {
      unsigned id=order[i];
      if (id==Sep) continue;
      if (id>=Count || (seen & (1u<<id))) return false;
      seen|=1u<<id;
    }
    const UInt32 expected=All(level) & ~(legacy ? (1u<<Preview) : 0u);
    return seen==expected && !(enabled & ~seen);
  }
  void AppendPreview(bool on) {
    // The previous editor could save redundant separators. Compact only
    // those when a full legacy layout needs room for the new command.
    if (size>Limit-2) {
      unsigned out=0;
      for (unsigned i=0;i<size;i++) {
        if (order[i]==Sep && (!out || order[out-1]==Sep)) continue;
        order[out++]=order[i];
      }
      size=out;
    }
    if (size && order[size-1]!=Sep) order[size++]=Sep;
    order[size++]=Preview;
    Set(Preview,on);
  }
  UInt32 Flags() const {
    UInt32 f=0;
    for (unsigned i=0;i<Hash+1;i++) if (Has(i)) f|=OldFlag(i);
    return f;
  }
};
struct Layout {
  Level levels[2];
  void Load(UInt32 old,bool cascade) {
    NWindows::NRegistry::CKey h;
    DWORD type=0,n=sizeof(*this);
    UInt32 showPreview=1;
    if (!h.Open(HKEY_CURRENT_USER,L"" NSFWZIP_REGISTRY,KEY_QUERY_VALUE)) {
      LONG err=RegQueryValueExW(h,L"MenuLayout1",NULL,&type,(BYTE*)this,&n);
      if (!err && type==REG_BINARY && n==sizeof(*this) && levels[0].Valid(0) && levels[1].Valid(1)) return;
      h.GetValue_UInt32_IfOk(L"MenuPreview",showPreview);
      if (!err && type==REG_BINARY && n==sizeof(*this) && levels[0].Valid(0,true) && levels[1].Valid(1,true)) {
        levels[0].AppendPreview(showPreview!=0);
        levels[1].AppendPreview(false);
        return;
      }
    }
    const Byte defaults[]={Root,Open,OpenAs,0,8,1,9,2,10,Sep,3,11,4,12,5,13,6,14,7,15,Sep,
                           Test,Add,Email,Seven,SevenEmail,Zip,ZipEmail,Hash};
    for (unsigned l=0;l<2;l++) {
      Level &v=levels[l];
      v=Level();
      for (unsigned i=l;i<sizeof(defaults);i++) {
        const Byte id=defaults[i];
        v.order[v.size++]=id;
        if (id==Sep) continue;
        bool on=(id==Root || (id>=3 && id<=7)) ? (id==Root || l==1) :
            ((old & OldFlag(id)) && (cascade?1u:0u)==l);
        if (id==Hash) {
          const bool sub=cascade && (old & NContextMenuFlags::kCRC_Cascaded)!=0;
          on=(l==(sub?1u:0u)) && (old & (NContextMenuFlags::kCRC|NContextMenuFlags::kCRC_Cascaded))!=0;
        }
        v.Set(id,on);
      }
      v.AppendPreview(!l && showPreview!=0);
    }
  }
  bool Save() const {
    NWindows::NRegistry::CKey h;
    return !h.Create(HKEY_CURRENT_USER,L"" NSFWZIP_REGISTRY) &&
        !h.SetValue(L"MenuLayout1",this,sizeof(*this));
  }
};
inline UString Label(unsigned id,bool zh,const UString &target,const bool *permanent=NULL) {
  const wchar_t *const cn[]={L"解压文件",L"解压到当前位置",L"解压到 ",L"自动解压",L"重命名解压",L"重命名解压(消除)",L"重命名解压(合并)",L"重命名解压(全部)",
    L"打开压缩包",L"打开压缩包 ▶",L"测试压缩包",L"添加到压缩包...",L"压缩并邮寄...",L"添加到 .7z",L"压缩为 .7z 并邮寄",L"添加到 .zip",L"压缩为 .zip 并邮寄",L"CRC SHA ▶",L"NSFW-Zip ▶"};
  const wchar_t *const en[]={L"Extract files",L"Extract Here",L"Extract to ",L"Auto Extract",L"Extract and Rename",L"Extract and Rename (Collapse)",L"Extract and Rename (Flatten)",L"Extract and Rename (All Folders)",
    L"Open archive",L"Open archive ▶",L"Test archive",L"Add to archive...",L"Compress and email...",L"Add to .7z",L"Email as .7z",L"Add to .zip",L"Email as .zip",L"CRC SHA ▶",L"NSFW-Zip ▶"};
#ifdef NSFWZIP_PORTABLE
  if (id==Root) return UString(L"NSFW-Zip Portable ▶");
#endif
  if (id==Preview) return UString(zh?L"压缩文件预览":L"Archive preview");
  if (id==Sep) return UString(L"────────────────");
  const unsigned k=id>=8?id-8:id;
  UString s((zh?cn:en)[k]);
  if (k==2) { s+=L"\""; s+=target; s+=L"\""; }
  if (id>=8 && id<16) {
    // The layout editor names the command independently of the current preference.
    if (!permanent) s+=zh?L"并删除":L" and Delete";
    else if (*permanent) s+=zh?L"并永久删除源文件":L" and Permanently Delete Source";
    else s+=zh?L"并将源文件移至回收站":L" and Move Source to Recycle Bin";
  }
  if (k==0) s+=L"...";
  return s;
}
}
