# The Windows installer (package_windows_installer.sh builds it with NSIS, on Linux): the
# Windows download's files into Program Files, a Start Menu entry, and an uninstaller in
# Settings > Apps. It installs for every user of the machine, so it asks for an administrator.
#   makensis -DVERSION=<version> -DSOURCE_DIR=<the download's folder> \
#     -DOUT_FILE=<installer.exe> -DICON=<redgem.ico> windows-installer.nsi
# SOURCE_DIR holds the programs, games/, the licenses and README.txt, as the zip does.
# A silent install and uninstall are NSIS's own: installer.exe /S, Uninstall.exe /S.

Unicode True
RequestExecutionLevel admin
SetCompressor /SOLID lzma

!ifndef VERSION
  !error "VERSION is not set (makensis -DVERSION=<version>)"
!endif
!ifndef SOURCE_DIR
  !error "SOURCE_DIR is not set (makensis -DSOURCE_DIR=<folder>)"
!endif
!ifndef OUT_FILE
  !error "OUT_FILE is not set (makensis -DOUT_FILE=<installer.exe>)"
!endif

Name "RedGem"
OutFile "${OUT_FILE}"
InstallDir "$PROGRAMFILES64\RedGem"
InstallDirRegKey HKLM "Software\RedGem" "InstallDir"
!ifdef ICON
  Icon "${ICON}"
  UninstallIcon "${ICON}"
!endif

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "RedGem"
VIAddVersionKey "FileDescription" "RedGem installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "RedGem is free software under the MIT license (LICENSE)."

!include "MUI2.nsh"
!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\redgem.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open RedGem"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "RedGem" SectionMain
  SetOutPath "$INSTDIR"
  File "${SOURCE_DIR}\redgem.exe"
  File "${SOURCE_DIR}\redgem-player.exe"
  File "${SOURCE_DIR}\redgem-relay.exe"
  File "${SOURCE_DIR}\redgem-server.exe"
  File "${SOURCE_DIR}\redgem-test.exe"
  File "${SOURCE_DIR}\LICENSE"
  File "${SOURCE_DIR}\THIRD_PARTY_LICENSES.md"
  File "${SOURCE_DIR}\README.txt"
  SetOutPath "$INSTDIR\games"
  File /r "${SOURCE_DIR}\games\*.*"

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\RedGem" "InstallDir" "$INSTDIR"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "DisplayName" "RedGem"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "Publisher" "RedGem"
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegStr HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "NoModify" 1
  WriteRegDWORD HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem" \
    "NoRepair" 1

  CreateDirectory "$SMPROGRAMS\RedGem"
  CreateShortcut "$SMPROGRAMS\RedGem\RedGem.lnk" "$INSTDIR\redgem.exe"
  CreateShortcut "$SMPROGRAMS\RedGem\Uninstall RedGem.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Uninstall"
  Delete "$SMPROGRAMS\RedGem\RedGem.lnk"
  Delete "$SMPROGRAMS\RedGem\Uninstall RedGem.lnk"
  RMDir "$SMPROGRAMS\RedGem"
  Delete "$INSTDIR\redgem.exe"
  Delete "$INSTDIR\redgem-player.exe"
  Delete "$INSTDIR\redgem-relay.exe"
  Delete "$INSTDIR\redgem-server.exe"
  Delete "$INSTDIR\redgem-test.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\THIRD_PARTY_LICENSES.md"
  Delete "$INSTDIR\README.txt"
  RMDir /r "$INSTDIR\games"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKLM "Software\Microsoft\Windows\CurrentVersion\Uninstall\RedGem"
  DeleteRegKey HKLM "Software\RedGem"
SectionEnd
