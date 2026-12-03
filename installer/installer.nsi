Unicode true
!define NAME "V Helper"
!define VER "1.0.0"
Name "${NAME}"
OutFile "dist\VHelper-Setup-${VER}.exe"
InstallDir "$LOCALAPPDATA\VHelper"
InstallDirRegKey HKCU "Software\VHelper" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma
!include "MUI2.nsh"
!define MUI_ICON "src\logo.ico"
!define MUI_UNICON "src\logo.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\VHelper.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start V Helper now"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
Section "Main"
  SetOutPath "$INSTDIR"
  File "build\Release\VHelper.exe"
  File /r "package\licenses"
  WriteRegStr HKCU "Software\VHelper" "InstallDir" "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateDirectory "$SMPROGRAMS\V Helper"
  CreateShortcut "$SMPROGRAMS\V Helper\V Helper.lnk" "$INSTDIR\VHelper.exe"
  CreateShortcut "$SMPROGRAMS\V Helper\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortcut "$DESKTOP\V Helper.lnk" "$INSTDIR\VHelper.exe"
  !define ARP "Software\Microsoft\Windows\CurrentVersion\Uninstall\VHelper"
  WriteRegStr HKCU "${ARP}" "DisplayName" "V Helper"
  WriteRegStr HKCU "${ARP}" "DisplayVersion" "${VER}"
  WriteRegStr HKCU "${ARP}" "Publisher" "V Helper"
  WriteRegStr HKCU "${ARP}" "DisplayIcon" "$INSTDIR\VHelper.exe"
  WriteRegStr HKCU "${ARP}" "UninstallString" "$\"$INSTDIR\Uninstall.exe$\""
  WriteRegStr HKCU "${ARP}" "QuietUninstallString" "$\"$INSTDIR\Uninstall.exe$\" /S"
  WriteRegDWORD HKCU "${ARP}" "NoModify" 1
  WriteRegDWORD HKCU "${ARP}" "NoRepair" 1
SectionEnd
Section "Uninstall"
  Delete "$INSTDIR\VHelper.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir /r "$INSTDIR\licenses"
  RMDir /r "$INSTDIR\bin"
  RMDir "$INSTDIR"
  Delete "$DESKTOP\V Helper.lnk"
  Delete "$SMPROGRAMS\V Helper\V Helper.lnk"
  Delete "$SMPROGRAMS\V Helper\Uninstall.lnk"
  RMDir "$SMPROGRAMS\V Helper"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\VHelper"
  DeleteRegKey HKCU "Software\VHelper"
SectionEnd
