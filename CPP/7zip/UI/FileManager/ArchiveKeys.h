#pragma once
#include <commctrl.h>
#include "Desktop.h"

namespace NDesk {
// Store each HOTKEY control's virtual key/modifiers in one word. Bit 15
// carries a switch. HOTKEYF_EXT describes display, not a separate binding.
struct ArchiveKeys {
  bool enabled=true;
  bool dual=false;
  WORD previous=MAKEWORD(VK_UP,HOTKEYF_ALT);
  WORD next=MAKEWORD(VK_DOWN,HOTKEYF_ALT);

  bool Active(unsigned panels) const { return enabled && (panels==1 || dual); }
  DWORD Pack() const {
    return MAKELONG(previous | (enabled?0x8000:0),next | (dual?0x8000:0));
  }
  static bool Allowed(WORD key);
  bool Decode(DWORD value);
  void Load();
  bool Save() const;
  static UString Label(WORD key);
};
extern ArchiveKeys archiveKeys;
}
