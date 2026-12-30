Unicode true
!include "MUI2.nsh"
!include "nsDialogs.nsh"
!include "LogicLib.nsh"
Var Portable      ; 1 = make a portable copy
Var RadioInstall
Var RadioPortable
Var DirText
Name "Slate"
OutFile "..\build\Slate-Setup-1.2.0.exe"
InstallDir "$PROGRAMFILES64\Slate"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
!define MUI_ICON "..\app.ico"
!define MUI_UNICON "..\app.ico"
; The installer runs as administrator. Slate and the guide are opened through Explorer so they
; run as the signed-in user: anything started straight from here would be administrator too, and
; PDF apps such as Acrobat then start hidden and never show the guide.
!define MUI_FINISHPAGE_RUN ""
!define MUI_FINISHPAGE_RUN_TEXT "Run Slate"
!define MUI_FINISHPAGE_RUN_FUNCTION RunSlateAsUser
!define MUI_FINISHPAGE_SHOWREADME ""
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION OpenGuideAsUser
!define MUI_FINISHPAGE_SHOWREADME_TEXT "View the user guide"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!define MUI_FINISHPAGE_TEXT "Slate is ready.$\r$\n$\r$\nIf you get stuck, the user guide is always one click away: press Help in Slate's main window or tray menu."
!insertmacro MUI_PAGE_LICENSE "LICENSE.txt"
Page custom ModePage ModePageLeave
!define MUI_PAGE_CUSTOMFUNCTION_PRE DirPre
!define MUI_DIRECTORYPAGE_TEXT_TOP "$DirText"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
VIProductVersion "1.2.0.0"
VIAddVersionKey "ProductName" "Slate"
VIAddVersionKey "FileDescription" "Slate installer"
VIAddVersionKey "LegalCopyright" "GPL-3.0 - made by Sam"
VIAddVersionKey "FileVersion" "1.2.0"

; ---------------------------------------------------------------- Install or portable copy

Function RunSlateAsUser
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\Slate.exe"'
FunctionEnd

Function OpenGuideAsUser
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\Slate-User-Guide.pdf"'
FunctionEnd

Function ModePage
  !insertmacro MUI_HEADER_TEXT "How do you want to use Slate?" "Install it, or make a portable copy."
  nsDialogs::Create 1018
  Pop $0
  ${NSD_CreateRadioButton} 0 6u 100% 12u "&Install Slate on this PC (recommended)"
  Pop $RadioInstall
  ${NSD_CreateLabel} 12u 20u 95% 20u "Adds Slate to the Start menu and to Apps in Windows Settings, so you can uninstall it later."
  Pop $0
  ${NSD_CreateRadioButton} 0 48u 100% 12u "Make a &portable copy"
  Pop $RadioPortable
  ${NSD_CreateLabel} 12u 62u 95% 28u "Puts Slate in a folder you choose, like a USB stick. Nothing is installed, and its settings stay in that folder. To remove it, delete the folder."
  Pop $0
  ${If} $Portable == 1
    ${NSD_Check} $RadioPortable
  ${Else}
    ${NSD_Check} $RadioInstall
  ${EndIf}
  nsDialogs::Show
FunctionEnd

Function ModePageLeave
  ${NSD_GetState} $RadioPortable $0
  ${If} $0 == ${BST_CHECKED}
    ${If} $Portable != 1
      StrCpy $INSTDIR "$DESKTOP\Slate"
    ${EndIf}
    StrCpy $Portable 1
  ${Else}
    ${If} $Portable == 1
      StrCpy $INSTDIR "$PROGRAMFILES64\Slate"
    ${EndIf}
    StrCpy $Portable 0
  ${EndIf}
FunctionEnd

Function DirPre
  ${If} $Portable == 1
    StrCpy $DirText "Choose the folder for the portable copy. Slate and its settings will live there."
  ${Else}
    StrCpy $DirText "Setup will install Slate in the following folder."
  ${EndIf}
FunctionEnd

Section "Install"
  nsExec::Exec 'taskkill /F /IM Slate.exe'
  nsExec::Exec 'taskkill /F /IM TabletProject.exe'
  nsExec::Exec '"$INSTDIR\adb\adb.exe" kill-server'
  ${If} $Portable == 1
    Goto files
  ${EndIf}

  ; The app used to be called "Tablet Project": remove that install (settings are kept and moved over by the app).
  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\TabletProject" "UninstallString"
  StrCmp $0 "" noOld
    nsExec::Exec '"$PROGRAMFILES64\Tablet Project\adb\adb.exe" kill-server'
    nsExec::Exec 'netsh advfirewall firewall delete rule name="Tablet Project"'
    Delete "$SMPROGRAMS\Tablet Project.lnk"
    DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\TabletProject"
    RMDir /r "$PROGRAMFILES64\Tablet Project"
  noOld:

  files:
  SetOutPath "$INSTDIR"
  File "..\build\Slate.exe"
  File "LICENSE.txt"
  File "THIRD-PARTY-NOTICES.txt"
  File "APACHE-2.0.txt"
  File "OFL.txt"
  File "TABLER-LICENSE.txt"
  File "..\..\..\docs\Slate-User-Guide.pdf"
  SetOutPath "$INSTDIR\adb"
  File "..\..\..\third_party\adb-win\adb.exe"
  File "..\..\..\third_party\adb-win\AdbWinApi.dll"
  File "..\..\..\third_party\adb-win\AdbWinUsbApi.dll"
  ; Let tablets reach the app over Wi-Fi or a hotspot (pairing still protects it)
  ${If} $Portable == 1
    ; Portable: keep settings next to Slate.exe; let tablets reach this copy over Wi-Fi. No shortcuts, no uninstaller.
    SetOutPath "$INSTDIR"
    FileOpen $0 "$INSTDIR\portable.txt" w
    FileWrite $0 "This is a portable copy of Slate. Its settings are kept in the Data folder.$\r$\nTo remove it, delete this folder."
    FileClose $0
    nsExec::Exec 'netsh advfirewall firewall add rule name="Slate (portable)" dir=in action=allow program="$INSTDIR\Slate.exe" enable=yes profile=private,public'
    Return
  ${EndIf}
  nsExec::Exec 'netsh advfirewall firewall delete rule name="Slate"'
  nsExec::Exec 'netsh advfirewall firewall add rule name="Slate" dir=in action=allow program="$INSTDIR\Slate.exe" enable=yes profile=private,public'
  CreateShortcut "$SMPROGRAMS\Slate.lnk" "$INSTDIR\Slate.exe"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "DisplayName" "Slate"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "DisplayVersion" "1.2.0"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "Publisher" "Sam"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "DisplayIcon" "$INSTDIR\Slate.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "NoModify" 1
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "NoRepair" 1
SectionEnd

Section "Uninstall"
  nsExec::Exec 'taskkill /F /IM Slate.exe'
  nsExec::Exec '"$INSTDIR\adb\adb.exe" kill-server'
  nsExec::Exec 'netsh advfirewall firewall delete rule name="Slate"'
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "Slate"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate"
  Delete "$SMPROGRAMS\Slate.lnk"
  RMDir /r "$INSTDIR\adb"
  Delete "$INSTDIR\*.*"
  RMDir "$INSTDIR"
SectionEnd
