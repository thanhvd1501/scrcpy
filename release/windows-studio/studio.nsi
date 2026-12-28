Unicode true
RequestExecutionLevel user
ManifestDPIAware true
!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!define PRODUCT "scrcpy Studio"
!define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\scrcpyStudio"
!define LOGO "..\..\desktop\branding\scrcpy-studio.ico"
Name "${PRODUCT}"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\scrcpy Studio"
SetCompressor /SOLID lzma
SetCompressorDictSize 16
ShowInstDetails nevershow
ShowUninstDetails nevershow
VIProductVersion "5.2.0.0"
VIAddVersionKey "ProductName" "${PRODUCT}"
VIAddVersionKey "FileDescription" "Cài đặt scrcpy Studio cho Windows x64"
VIAddVersionKey "FileVersion" "5.2.0.0"
VIAddVersionKey "ProductVersion" "5.2"
VIAddVersionKey "LegalCopyright" "scrcpy contributors"

!define MUI_ICON "${LOGO}"
!define MUI_UNICON "${LOGO}"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Cài đặt scrcpy Studio"
!define MUI_WELCOMEPAGE_TEXT "Quản lý và điều khiển điện thoại Android trên Windows.$\r$\n$\r$\nBản cài đặt dành cho tài khoản hiện tại, đã kèm ADB và các thư viện cần thiết. Hãy đóng scrcpy Studio trước khi cài.$\r$\n$\r$\nOCR sử dụng gói ngôn ngữ của Windows. Bản thử nghiệm này chưa bao gồm mô hình dịch ngoại tuyến."
!define MUI_WELCOMEPAGE_NEXTBUTTON_TEXT "Cài đặt"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\scrcpy-studio.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Mở scrcpy Studio"
!define MUI_FINISHPAGE_SHOWREADME "$INSTDIR\HUONG-DAN.txt"
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Xem hướng dẫn kết nối"
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH
!insertmacro MUI_LANGUAGE "Vietnamese"

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_OK|MB_ICONSTOP "Cần Windows 10 hoặc 11 bản 64-bit." /SD IDOK
    Abort
  ${EndIf}
FunctionEnd

Section "scrcpy Studio"
  SetShellVarContext current
  SetOutPath "$INSTDIR"
  SetOverwrite ifdiff
  File /r "${STAGE}\*.*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\scrcpy Studio.lnk" "$INSTDIR\scrcpy-studio.exe"
  CreateShortcut "$DESKTOP\scrcpy Studio.lnk" "$INSTDIR\scrcpy-studio.exe"
  SetRegView 64
  WriteRegStr HKCU "${UNKEY}" "DisplayName" "${PRODUCT}"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "5.2"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\scrcpy-studio.exe"
  WriteRegStr HKCU "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  SectionGetSize 0 $0
  WriteRegDWORD HKCU "${UNKEY}" "EstimatedSize" $0
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  SetRegView 64
  ReadRegStr $0 HKCU "${UNKEY}" "InstallLocation"
  ${If} $0 != $INSTDIR
    Abort
  ${EndIf}
  Delete "$DESKTOP\scrcpy Studio.lnk"
  Delete "$SMPROGRAMS\scrcpy Studio.lnk"
  !include "${REMOVE_LIST}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNKEY}"
SectionEnd
