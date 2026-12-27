Unicode true
RequestExecutionLevel user
ManifestDPIAware true
SetCompressor /SOLID zlib
!include "MUI2.nsh"
!include "nsDialogs.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!include "${WORK}\formats.nsh"

Name "NSFW-Zip ${VER} (x64)"
OutFile "${OUTPUT}"
VIProductVersion "${VER}.0"
VIAddVersionKey "ProductName" "NSFW-Zip"
VIAddVersionKey "ProductVersion" "${VER}"
VIAddVersionKey "FileDescription" "NSFW-Zip Setup (x64)"
VIAddVersionKey "FileVersion" "${VER}"
VIAddVersionKey "LegalCopyright" "Based on 7-Zip © 1999-2026 Igor Pavlov"
!define MUI_ICON "${ROOT}\CPP\7zip\UI\FileManager\NSFW-Zip.ico"
!define MUI_UNICON "${MUI_ICON}"
!define MUI_ABORTWARNING
!define MUI_LANGDLL_ALLLANGUAGES
!define MUI_LANGDLL_WINDOWTITLE "NSFW-Zip"
!define MUI_LANGDLL_INFO "选择安装语言 / Select setup language"

; The isolated build has its own absolute destinations and registry prefix.
!ifdef LAB
  !define REG "Software\NSFWZip-Test-${LAB}"
  !define START "${WORK}\Start"
  !define LOCAL "${WORK}\Profile"
  InstallDir "${WORK}\Installed"
!else
  !define REG "Software"
  !define START "$SMPROGRAMS\NSFW-Zip"
  !define LOCAL "$LOCALAPPDATA\NSFW-Zip"
  InstallDir "$LOCALAPPDATA\Programs\NSFW-Zip"
!endif
!define ARP "${REG}\Microsoft\Windows\CurrentVersion\Uninstall\NSFW-Zip"
!define SETTINGS "${REG}\NSFW-Zip"
!define CLASSES "${REG}\Classes"
!define APPROVED "${REG}\Microsoft\Windows\CurrentVersion\Shell Extensions\Approved"
!define SERVER "${CLASSES}\CLSID\${CLASSID}"
!define SHELLDLL "$INSTDIR\NSFW-ZipShell.dll"
!define OPEN '"$INSTDIR\NSFW-Zip.exe" "%1"'
Var Integration
Var IntegrationBox
Var RemoveSettings
Var RemoveVault
Var SettingsBox
Var VaultBox
Var Existing
Var Visiting
Var PageHandle
Var ShellTemp
Var ShellSlot
Var ShellHint
Var LockedFile
Var LockError

!macro States ext index x y
  Var Check_${ext}
  Var State_${ext}
!macroend
!insertmacro Formats States

!insertmacro MUI_PAGE_WELCOME
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE CheckFolder
!insertmacro MUI_PAGE_DIRECTORY
Page custom Options OptionsLeave
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\NSFW-Zip.exe"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
!ifdef LAB
  !define MUI_FINISHPAGE_RUN_FUNCTION LabLaunch
!endif
!define MUI_FINISHPAGE_TEXT "$(SetupDone)$ShellHint"
; Use a second native checkbox. Disable MUI's independent reboot path.
!define MUI_FINISHPAGE_NOREBOOTSUPPORT
!define MUI_FINISHPAGE_SHOWREADME ""
!define MUI_FINISHPAGE_SHOWREADME_TEXT "$(RestartPC)"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION ConfirmRestart
!define MUI_PAGE_CUSTOMFUNCTION_SHOW FinishOptions
!insertmacro MUI_PAGE_FINISH
UninstPage custom un.Confirm un.ConfirmLeave
!insertmacro MUI_UNPAGE_INSTFILES
!define MUI_FINISHPAGE_NOREBOOTSUPPORT
!insertmacro MUI_UNPAGE_FINISH
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"

!macro Text key en zh
  LangString ${key} ${LANG_ENGLISH} "${en}"
  LangString ${key} ${LANG_SIMPCHINESE} "${zh}"
!macroend
!insertmacro Text OptionsTitle "Windows integration" "资源管理器集成与文件关联"
!insertmacro Text OptionsNote "Choose file types for this account. Windows may ask you to confirm the default app." "选择当前用户要关联的格式。Windows 可能需要你在默认应用中确认。"
!insertmacro Text EnableShell "Add NSFW-Zip to the Explorer context menu" "将 NSFW-Zip 添加到资源管理器右键菜单"
!insertmacro Text SelectAll "Select all" "全选"
!insertmacro Text ClearAll "Clear all" "全不选"
!insertmacro Text Defaults "Windows defaults..." "Windows 默认应用..."
!insertmacro Text RemoveTitle "Uninstall NSFW-Zip" "卸载 NSFW-Zip"
!insertmacro Text RemoveInfo "Remove the program, its context menu and its file associations from this account." "从当前用户移除程序、右键菜单和本程序的文件关联。"
!insertmacro Text KeepInfo "Leave both boxes clear to keep your preferences and saved passwords." "默认保留个人设置和密码。勾选的内容将在卸载时删除。"
!insertmacro Text ForgetPrefs "Also delete my settings" "同时删除个人设置"
!insertmacro Text ForgetPasswords "Also delete all passwords in Password Manager" "同时删除密码管理器中的所有密码"
!insertmacro Text ConfirmPasswords "Permanently delete all saved passwords for the installed edition?" "确定永久删除安装版密码管理器中的所有密码吗？"
!insertmacro Text WrongPath "Choose an empty folder. To upgrade, use the existing installation folder." "请选择空文件夹。升级时请使用原安装目录。"
!insertmacro Text OwnerError "The installation path does not match this uninstaller. No files were removed." "卸载程序与已登记的安装路径不一致。未删除任何文件。"
!insertmacro Text NeedWindows "Requires 64-bit Windows 10 or later." "需要 64 位 Windows 10 或更高版本。"
!insertmacro Text CloseApps "Cannot replace $LockedFile (Windows error $LockError). Close the program using this file, check write permissions and retry." "无法替换 $LockedFile（Windows 错误 $LockError）。请关闭占用此文件的程序，检查写入权限后重试。"
!insertmacro Text SetupDone "NSFW-Zip is ready to use. You can restart your PC later." "NSFW-Zip 安装完成，可以立即使用。你也可以稍后再重启电脑。"
!insertmacro Text ShellLoaded "The old context menu may remain until you sign in again." "旧版右键菜单可能保留到下次登录。"
!insertmacro Text RestartPC "Restart my PC to apply all updates" "重启电脑以应用全部更新"
!insertmacro Text AskRestart "Restart your PC now?$\r$\n$\r$\nSave your work and wait for file transfers to finish first. Choose No to restart later." "确定现在重启电脑吗？$\r$\n$\r$\n请先保存所有工作，等待文件传输完成。选择“否”可稍后自行重启。"
!insertmacro Text RestartFailed "Windows could not restart. Installation succeeded. Restart your PC later from the Start menu." "Windows 未能重启。安装已完成，请稍后通过开始菜单自行重启电脑。"
!insertmacro Text ShellFailed "Cannot update $INSTDIR\NSFW-ZipShell.dll (Windows error $LockError). Close programs using the extension and retry." "无法更新 $INSTDIR\NSFW-ZipShell.dll（Windows 错误 $LockError）。请关闭占用该扩展的程序后重试。"
!insertmacro Text FilesFailed "Could not write the program files to $INSTDIR. Check available space and write access." "无法将程序文件写入 $INSTDIR。请检查磁盘可用空间和目录写入权限。"
!insertmacro Text UninstallerFailed "Could not create $INSTDIR\Uninstall.exe. Check whether the file is in use or read-only." "无法创建 $INSTDIR\Uninstall.exe。请检查该文件是否被占用或设为只读。"
!insertmacro Text RegistrationFailed "Could not save the installation information for this account." "无法为当前用户保存安装信息。"
!insertmacro Text ShortcutFailed "Could not create the Start menu shortcuts for this account." "无法为当前用户创建开始菜单快捷方式。"
!insertmacro Text IntegrationFailed "Could not update the context menu or file associations for this account." "无法为当前用户更新右键菜单或文件关联。"
!insertmacro Text UninstallFailed "Check file permissions. All-user associations require administrator rights." "请检查文件权限。若曾设置所有用户的文件关联，请使用管理员权限卸载。"

Function FinishOptions
  ${NSD_OnClick} $mui.FinishPage.Run FinishChoice
  ${NSD_OnClick} $mui.FinishPage.ShowReadme FinishChoice
FunctionEnd

; Do not start the file manager and reboot at the same time.
Function FinishChoice
  Pop $0
  ${NSD_GetState} $0 $1
  ${If} $1 == ${BST_CHECKED}
    ${If} $0 == $mui.FinishPage.Run
      ${NSD_Uncheck} $mui.FinishPage.ShowReadme
    ${Else}
      ${NSD_Uncheck} $mui.FinishPage.Run
    ${EndIf}
  ${EndIf}
FunctionEnd

Function ConfirmRestart
  IfSilent done
  !ifdef LAB
    MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "[LAB ${LAB}] $\r$\n$(AskRestart)" /SD IDNO IDYES confirmed
  !else
    MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "$(AskRestart)" /SD IDNO IDYES confirmed
  !endif
  Return
  confirmed:
    !ifdef LAB
      ; The isolated installer cannot issue a real reboot.
      WriteRegDWORD HKCU "${REG}" "RestartConfirmed" 1
    !else
      Reboot
    !endif
  done:
FunctionEnd

!ifndef LAB
Function .onRebootFailed
  MessageBox MB_ICONEXCLAMATION "$(RestartFailed)" /SD IDOK
FunctionEnd
!endif

!ifdef LAB
Function LabLaunch
  ; The wizard must never launch an installed-profile File Manager.
  WriteRegDWORD HKCU "${REG}" "LaunchRequested" 1
FunctionEnd
!endif

Function .onInit
  SetRegView 64
  SetShellVarContext current
  IfSilent selected
  !insertmacro MUI_LANGDLL_DISPLAY
  selected:
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "$(NeedWindows)" /SD IDOK
    Abort
  ${EndIf}
  ReadRegStr $Existing HKCU "${ARP}" "InstallLocation"
  StrCpy $Integration 1
  ${If} $Existing != ""
    StrCpy $INSTDIR $Existing
    ReadRegStr $0 HKCU "${SERVER}\InprocServer32" ""
    ${If} $0 != "${SHELLDLL}"
      StrCpy $Integration 0
    ${EndIf}
  ${EndIf}
FunctionEnd

Function CheckFolder
  !ifdef LAB
    StrCmp $INSTDIR "${WORK}\Installed" +2
    Abort
  !endif
  StrLen $0 $INSTDIR
  ${If} $0 < 4
  ${OrIf} $0 > 200
    Goto reject
  ${EndIf}
  ${If} $Existing != ""
    StrCmp $INSTDIR $Existing 0 reject
    IfFileExists "$INSTDIR\Config\Settings.dat" reject
    Return
  ${EndIf}
  FindFirst $0 $1 "$INSTDIR\*"
  loop:
    StrCmp $1 "" done
    StrCmp $1 "." next
    StrCmp $1 ".." next
    FindClose $0
    Goto reject
  next:
    FindNext $0 $1
    Goto loop
  done:
    FindClose $0
    ClearErrors
    Return
  reject:
    MessageBox MB_ICONSTOP "$(WrongPath)" /SD IDOK
    Abort
FunctionEnd

!macro Show ext index x y
  ${NSD_CreateCheckBox} ${x}u ${y}u 46u 11u ".${ext}"
  Pop $Check_${ext}
  ${If} $Visiting == ""
    ReadRegStr $0 HKCU "${CLASSES}\.${ext}" ""
    StrCpy $State_${ext} 0
    ${If} $0 == "NSFW-Zip.${ext}"
      StrCpy $State_${ext} 1
    ${EndIf}
  ${EndIf}
  ${NSD_SetState} $Check_${ext} $State_${ext}
!macroend
!macro SetOne ext index x y
  ${NSD_SetState} $Check_${ext} $0
!macroend
!macro Remember ext index x y
  ${NSD_GetState} $Check_${ext} $State_${ext}
!macroend
Function All
  Pop $0
  StrCpy $0 1
  !insertmacro Formats SetOne
FunctionEnd
Function None
  Pop $0
  StrCpy $0 0
  !insertmacro Formats SetOne
FunctionEnd
Function Defaults
  Pop $0
  !ifndef LAB
    ExecShell "open" "ms-settings:defaultapps"
  !endif
FunctionEnd
Function Options
  !insertmacro MUI_HEADER_TEXT "$(OptionsTitle)" "$(OptionsNote)"
  nsDialogs::Create 1018
  Pop $PageHandle
  StrCmp $PageHandle error 0 +2
    Abort
  ${NSD_CreateCheckBox} 0 1u 100% 12u "$(EnableShell)"
  Pop $IntegrationBox
  ${NSD_SetState} $IntegrationBox $Integration
  !insertmacro Formats Show
  ${NSD_CreateButton} 0 119u 63u 15u "$(SelectAll)"
  Pop $0
  ${NSD_OnClick} $0 All
  ${NSD_CreateButton} 68u 119u 65u 15u "$(ClearAll)"
  Pop $0
  ${NSD_OnClick} $0 None
  ${NSD_CreateButton} 175u 119u 118u 15u "$(Defaults)"
  Pop $0
  ${NSD_OnClick} $0 Defaults
  nsDialogs::Show
FunctionEnd
Function OptionsLeave
  ${NSD_GetState} $IntegrationBox $Integration
  !insertmacro Formats Remember
  StrCpy $Visiting 1
FunctionEnd

; The default association is a shared value. The NSFW-Zip ProgID remembers
; the previous value and is removed only when it still points to this copy.
!macro RestoreKey hive parent ext
  ReadRegStr $0 ${hive} "${parent}\NSFW-Zip.${ext}\shell\open\command" ""
  ${If} $0 == '${OPEN}'
    ReadRegStr $1 ${hive} "${parent}\.${ext}" ""
    ReadRegStr $2 ${hive} "${parent}\NSFW-Zip.${ext}" "PreviousProgID"
    ClearErrors
    ${If} $1 == "NSFW-Zip.${ext}"
      ${If} $2 == ""
        DeleteRegValue ${hive} "${parent}\.${ext}" ""
      ${Else}
        WriteRegStr ${hive} "${parent}\.${ext}" "" "$2"
      ${EndIf}
      IfErrors failed
      DeleteRegKey /ifempty ${hive} "${parent}\.${ext}"
    ${ElseIf} $1 == "NSFW-Zip-Portable.${ext}"
      ReadRegStr $3 ${hive} "${parent}\NSFW-Zip-Portable.${ext}" "PreviousProgID"
      ${If} $3 == "NSFW-Zip.${ext}"
        ClearErrors
        ${If} $2 == ""
        ${OrIf} $2 == $1
          DeleteRegValue ${hive} "${parent}\NSFW-Zip-Portable.${ext}" "PreviousProgID"
        ${Else}
          WriteRegStr ${hive} "${parent}\NSFW-Zip-Portable.${ext}" "PreviousProgID" "$2"
        ${EndIf}
        IfErrors failed
      ${EndIf}
    ${EndIf}
    ClearErrors
    DeleteRegKey ${hive} "${parent}\NSFW-Zip.${ext}"
    IfErrors failed
  ${EndIf}
!macroend
!macro Restore ext index x y
  !insertmacro RestoreKey HKCU "${CLASSES}" ${ext}
!macroend
!macro RestoreMachine ext index x y
  ; Only explicit all-user registrations made by an elevated file manager.
  !ifdef LAB
    !insertmacro RestoreKey HKCU "${REG}\Machine\Classes" ${ext}
  !else
    !insertmacro RestoreKey HKLM "Software\Classes" ${ext}
  !endif
!macroend

!macro Associate ext index x y
  ${If} $State_${ext} == 1
    ReadRegStr $0 HKCU "${CLASSES}\.${ext}" ""
    ${If} $0 != "NSFW-Zip.${ext}"
      ${If} $0 == ""
        DeleteRegValue HKCU "${CLASSES}\NSFW-Zip.${ext}" "PreviousProgID"
      ${Else}
        WriteRegStr HKCU "${CLASSES}\NSFW-Zip.${ext}" "PreviousProgID" "$0"
      ${EndIf}
    ${EndIf}
    ClearErrors
    WriteRegStr HKCU "${CLASSES}\NSFW-Zip.${ext}" "" "NSFW-Zip .${ext} Archive"
    WriteRegStr HKCU "${CLASSES}\NSFW-Zip.${ext}\DefaultIcon" "" "$INSTDIR\7z.dll,${index}"
    WriteRegStr HKCU "${CLASSES}\NSFW-Zip.${ext}\shell\open\command" "" '${OPEN}'
    IfErrors failed
    WriteRegStr HKCU "${CLASSES}\.${ext}" "" "NSFW-Zip.${ext}"
    IfErrors failed
  ${ElseIf} $Visiting == 1
    !insertmacro Restore ${ext} ${index} ${x} ${y}
  ${EndIf}
!macroend

!macro Bind kind action
  WriteRegStr HKCU "${CLASSES}\${kind}\shellex\${action}Handlers\NSFW-Zip" "" "${CLASSID}"
!macroend
!macro Unbind kind action
  ReadRegStr $1 HKCU "${CLASSES}\${kind}\shellex\${action}Handlers\NSFW-Zip" ""
  ${If} $1 == "${CLASSID}"
    DeleteRegKey HKCU "${CLASSES}\${kind}\shellex\${action}Handlers\NSFW-Zip"
  ${EndIf}
!macroend
!macro Handlers action
  !insertmacro ${action} "*" ContextMenu
  !insertmacro ${action} Folder ContextMenu
  !insertmacro ${action} Directory ContextMenu
  !insertmacro ${action} Directory DragDrop
  !insertmacro ${action} Drive DragDrop
!macroend

!macro UndoShell
  ReadRegStr $0 HKCU "${SERVER}\InprocServer32" ""
  ${If} $0 == "${SHELLDLL}"
    !insertmacro Handlers Unbind
    DeleteRegValue HKCU "${APPROVED}" "${CLASSID}"
    DeleteRegKey HKCU "${SERVER}"
  ${EndIf}
!macroend

!macro InUse file access share
  ${If} ${FileExists} "$INSTDIR\${file}"
    StrCpy $LockedFile "$INSTDIR\${file}"
    System::Call 'kernel32::CreateFileW(w "$LockedFile", i ${access}, i ${share}, p 0, i 3, i 0, p 0) p.r0 ?e'
    Pop $LockError
    ${If} $0 == -1
      Goto locked
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r0)'
  ${EndIf}
!macroend
!macro CheckLocks installing
  retry:
  !insertmacro InUse "NSFW-Zip.exe" 0x40010000 1
  !insertmacro InUse "NSFW-ZipG.exe" 0x40010000 1
  !if ${installing} == 1
    ; Explorer maps the DLL read-only. Probe for replacement, not in-place writes.
    !insertmacro InUse "NSFW-ZipShell.dll" 0x80110000 7
  !else
    !insertmacro InUse "NSFW-ZipShell.dll" 0x40010000 1
  !endif
  !insertmacro InUse "7z.dll" 0x40010000 1
  !insertmacro InUse "7z.exe" 0x40010000 1
  !if ${installing} == 1
    !insertmacro InUse "Uninstall.exe" 0x40010000 1
  !endif
  Goto free
  locked:
    MessageBox MB_ICONEXCLAMATION|MB_RETRYCANCEL "$(CloseApps)" /SD IDCANCEL IDRETRY retry
    Abort
  free:
!macroend

; Only remove backup slots this installation recorded, never a wildcard.
!macro CleanShellBackups
  StrCpy $ShellSlot 0
  ${Do}
    ReadRegDWORD $0 HKCU "${ARP}" "ShellBackup.$ShellSlot"
    ${If} $0 == 1
      ClearErrors
      ${If} ${FileExists} "${SHELLDLL}.old.$ShellSlot"
        Delete "${SHELLDLL}.old.$ShellSlot"
      ${EndIf}
      ${IfNot} ${Errors}
        DeleteRegValue HKCU "${ARP}" "ShellBackup.$ShellSlot"
      ${EndIf}
    ${EndIf}
    IntOp $ShellSlot $ShellSlot + 1
  ${LoopWhile} $ShellSlot < 32
  ClearErrors
!macroend

; Stage on the same volume. Explorer can keep using the old image while new
; processes load the replacement from the original registered path.
Function InstallShell
  !insertmacro CleanShellBackups
  GetTempFileName $ShellTemp "$INSTDIR"
  IfErrors failed_stage
  File /oname=$ShellTemp "${PAYLOAD}\NSFW-ZipShell.dll"
  IfErrors failed_stage
  ${IfNot} ${FileExists} "${SHELLDLL}"
    Rename "$ShellTemp" "${SHELLDLL}"
    IfErrors failed_stage
    Return
  ${EndIf}
  StrCpy $ShellSlot 0
  ${DoWhile} ${FileExists} "${SHELLDLL}.old.$ShellSlot"
    IntOp $ShellSlot $ShellSlot + 1
    ${If} $ShellSlot >= 32
      StrCpy $LockError 183
      Goto failed_replace
    ${EndIf}
  ${Loop}
  ClearErrors
  WriteRegDWORD HKCU "${ARP}" "ShellBackup.$ShellSlot" 1
  IfErrors failed_stage
  System::Call 'kernel32::ReplaceFileW(w "${SHELLDLL}", w "$ShellTemp", w "${SHELLDLL}.old.$ShellSlot", i 0, p 0, p 0) i.r0 ?e'
  Pop $LockError
  ${If} $0 == 0
    ; Failure 1177 can leave the original at the backup path.
    ${IfNot} ${FileExists} "${SHELLDLL}"
      Rename "${SHELLDLL}.old.$ShellSlot" "${SHELLDLL}"
    ${EndIf}
    DeleteRegValue HKCU "${ARP}" "ShellBackup.$ShellSlot"
    Goto failed_replace
  ${EndIf}
  ClearErrors
  Delete "${SHELLDLL}.old.$ShellSlot"
  ${If} ${Errors}
    StrCpy $ShellHint "$\r$\n$\r$\n$(ShellLoaded)"
  ${Else}
    DeleteRegValue HKCU "${ARP}" "ShellBackup.$ShellSlot"
  ${EndIf}
  ClearErrors
  Return
  failed_stage:
    Delete "$ShellTemp"
    MessageBox MB_ICONSTOP "$(FilesFailed)" /SD IDOK
    Abort
  failed_replace:
    Delete "$ShellTemp"
    MessageBox MB_ICONSTOP "$(ShellFailed)" /SD IDOK
    Abort
FunctionEnd

Function DetectHoneyview
  ; Both interactive and silent installs use the file manager's own lookup.
  ; Never replace the user's UseHoneyview or ImageViewerPath preferences.
  ClearErrors
  ExecWait '"$INSTDIR\NSFW-Zip.exe" --detect-honeyview' $0
  ${If} ${Errors}
  ${OrIf} $0 != 0
    StrCpy $1 0
  ${Else}
    StrCpy $1 1
  ${EndIf}
  ClearErrors
  WriteRegDWORD HKCU "${SETTINGS}" "HoneyviewDetected" $1
FunctionEnd

Section "NSFW-Zip"
  Call CheckFolder
  !insertmacro CheckLocks 1
  ; Missing optional registry values on the association page set the NSIS
  ; error flag. Upgrades skip the empty-directory scan that normally resets it.
  ClearErrors
  SetOutPath "$INSTDIR"
  IfErrors files_failed
  SetOverwrite on
  Call InstallShell
  File /r /x NSFW-ZipShell.dll "${PAYLOAD}\*"
  IfErrors files_failed
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  IfErrors uninstaller_failed
  WriteRegStr HKCU "${ARP}" "DisplayName" "NSFW-Zip ${VER} (x64)"
  WriteRegStr HKCU "${ARP}" "DisplayVersion" "${VER}"
  WriteRegStr HKCU "${ARP}" "DisplayIcon" "$INSTDIR\NSFW-Zip.exe"
  WriteRegStr HKCU "${ARP}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${ARP}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${ARP}" "Language" "$LANGUAGE"
  WriteRegDWORD HKCU "${ARP}" "NoModify" 1
  WriteRegDWORD HKCU "${ARP}" "NoRepair" 1
  IfErrors registration_failed
  CreateDirectory "${START}"
  CreateShortcut "${START}\NSFW-Zip.lnk" "$INSTDIR\NSFW-Zip.exe"
  CreateShortcut "${START}\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  IfErrors shortcut_failed
  Call DetectHoneyview
  IfErrors registration_failed
  ReadRegStr $0 HKCU "${SETTINGS}" "Lang"
  ${If} $0 == ""
    ClearErrors
    ${If} $LANGUAGE == ${LANG_SIMPCHINESE}
      WriteRegStr HKCU "${SETTINGS}" "Lang" "zh-cn"
    ${Else}
      WriteRegStr HKCU "${SETTINGS}" "Lang" "-"
    ${EndIf}
    IfErrors registration_failed
  ${EndIf}
  ClearErrors
  ${If} $Integration == 1
    WriteRegStr HKCU "${SERVER}" "" "NSFW-Zip Shell Extension"
    WriteRegStr HKCU "${SERVER}\InprocServer32" "" "${SHELLDLL}"
    WriteRegStr HKCU "${SERVER}\InprocServer32" "ThreadingModel" "Apartment"
    WriteRegStr HKCU "${APPROVED}" "${CLASSID}" "NSFW-Zip Shell Extension"
    !insertmacro Handlers Bind
    IfErrors failed
  ${Else}
    !insertmacro UndoShell
  ${EndIf}
  !insertmacro Formats Associate
  !ifndef LAB
    System::Call 'shell32::SHChangeNotify(i 0x8000000,i 0,p 0,p 0)'
  !endif
  Goto done
  files_failed:
    MessageBox MB_ICONSTOP "$(FilesFailed)" /SD IDOK
    Abort
  uninstaller_failed:
    MessageBox MB_ICONSTOP "$(UninstallerFailed)" /SD IDOK
    Abort
  registration_failed:
    MessageBox MB_ICONSTOP "$(RegistrationFailed)" /SD IDOK
    Abort
  shortcut_failed:
    MessageBox MB_ICONSTOP "$(ShortcutFailed)" /SD IDOK
    Abort
  failed:
    MessageBox MB_ICONSTOP "$(IntegrationFailed)" /SD IDOK
    Abort
  done:
SectionEnd

Function un.onInit
  !ifdef LAB
    StrCmp $INSTDIR "${WORK}\Installed" +2
    Abort
  !endif
  SetRegView 64
  SetShellVarContext current
  ReadRegStr $0 HKCU "${ARP}" "Language"
  ${If} $0 != ""
    StrCpy $LANGUAGE $0
  ${EndIf}
  ReadRegStr $0 HKCU "${ARP}" "InstallLocation"
  ${If} $INSTDIR != $0
    MessageBox MB_ICONSTOP "$(OwnerError)" /SD IDOK
    Abort
  ${EndIf}
  StrCpy $RemoveSettings 0
  StrCpy $RemoveVault 0
FunctionEnd

Function un.Confirm
  !insertmacro MUI_HEADER_TEXT "$(RemoveTitle)" "$(RemoveInfo)"
  nsDialogs::Create 1018
  Pop $PageHandle
  StrCmp $PageHandle error 0 +2
    Abort
  ${NSD_CreateLabel} 0 5u 100% 26u "$INSTDIR"
  Pop $0
  ${NSD_CreateLabel} 0 37u 100% 26u "$(KeepInfo)"
  Pop $0
  ${NSD_CreateCheckBox} 0 72u 100% 13u "$(ForgetPrefs)"
  Pop $SettingsBox
  ${NSD_CreateCheckBox} 0 93u 100% 13u "$(ForgetPasswords)"
  Pop $VaultBox
  nsDialogs::Show
FunctionEnd
Function un.ConfirmLeave
  ${NSD_GetState} $SettingsBox $RemoveSettings
  ${NSD_GetState} $VaultBox $RemoveVault
  ${If} $RemoveVault == 1
    MessageBox MB_YESNO|MB_DEFBUTTON2|MB_ICONEXCLAMATION "$(ConfirmPasswords)" IDYES confirmed
    Abort
    confirmed:
  ${EndIf}
FunctionEnd

Section "Uninstall"
  !insertmacro CheckLocks 0
  !insertmacro CleanShellBackups
  !insertmacro Formats RestoreMachine
  !insertmacro UndoShell
  !insertmacro Formats Restore
  !ifndef LAB
    System::Call 'shell32::SHChangeNotify(i 0x8000000,i 0,p 0,p 0)'
  !endif
  ${If} $RemoveVault == 1
    ${If} ${FileExists} "${LOCAL}\Passwords.dat"
      ClearErrors
      Delete "${LOCAL}\Passwords.dat"
      IfErrors failed
      RMDir "${LOCAL}"
    ${EndIf}
  ${EndIf}
  ${If} $RemoveSettings == 1
    ClearErrors
    DeleteRegKey HKCU "${SETTINGS}"
    IfErrors failed
  ${EndIf}
  ClearErrors
  !include "${WORK}\remove.nsh"
  IfErrors failed
  RMDir "$INSTDIR\Lang"
  Delete "${START}\NSFW-Zip.lnk"
  Delete "${START}\Uninstall.lnk"
  RMDir "${START}"
  DeleteRegKey HKCU "${ARP}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Goto done
  failed:
    MessageBox MB_ICONSTOP "$(UninstallFailed)" /SD IDOK
    Abort
  done:
SectionEnd
