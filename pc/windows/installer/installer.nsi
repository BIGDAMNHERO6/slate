Unicode true
!include "MUI2.nsh"
Name "Slate"
OutFile "..\build\Slate-Setup-1.1.0.exe"
InstallDir "$PROGRAMFILES64\Slate"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
!define MUI_ICON "..\app.ico"
!define MUI_UNICON "..\app.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\Slate.exe"
!insertmacro MUI_PAGE_LICENSE "LICENSE.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
VIProductVersion "1.1.0.0"
VIAddVersionKey "ProductName" "Slate"
VIAddVersionKey "FileDescription" "Slate installer"
VIAddVersionKey "LegalCopyright" "GPL-3.0 - made by Sam"
VIAddVersionKey "FileVersion" "1.1.0"

Section "Install"
  nsExec::Exec 'taskkill /F /IM Slate.exe'
  nsExec::Exec 'taskkill /F /IM TabletProject.exe'
  nsExec::Exec '"$INSTDIR\adb\adb.exe" kill-server'

  ; The app used to be called "Tablet Project": remove that install (settings are kept and moved over by the app).
  ReadRegStr $0 HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\TabletProject" "UninstallString"
  StrCmp $0 "" noOld
    nsExec::Exec '"$PROGRAMFILES64\Tablet Project\adb\adb.exe" kill-server'
    nsExec::Exec 'netsh advfirewall firewall delete rule name="Tablet Project"'
    Delete "$SMPROGRAMS\Tablet Project.lnk"
    DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\TabletProject"
    RMDir /r "$PROGRAMFILES64\Tablet Project"
  noOld:

  SetOutPath "$INSTDIR"
  File "..\build\Slate.exe"
  File "LICENSE.txt"
  File "THIRD-PARTY-NOTICES.txt"
  File "APACHE-2.0.txt"
  File "OFL.txt"
  File "TABLER-LICENSE.txt"
  SetOutPath "$INSTDIR\adb"
  File "..\..\..\third_party\adb-win\adb.exe"
  File "..\..\..\third_party\adb-win\AdbWinApi.dll"
  File "..\..\..\third_party\adb-win\AdbWinUsbApi.dll"
  ; Let tablets reach the app over Wi-Fi or a hotspot (pairing still protects it)
  nsExec::Exec 'netsh advfirewall firewall delete rule name="Slate"'
  nsExec::Exec 'netsh advfirewall firewall add rule name="Slate" dir=in action=allow program="$INSTDIR\Slate.exe" enable=yes profile=private,public'
  CreateShortcut "$SMPROGRAMS\Slate.lnk" "$INSTDIR\Slate.exe"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "DisplayName" "Slate"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\Slate" "DisplayVersion" "1.1.0"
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
