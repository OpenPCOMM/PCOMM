; SPDX-License-Identifier: AGPL-3.0-only
;
; The setup program for all versions of Windows. tools/make-setup.sh gives
; these definitions:
;
;   ARTIFACTS   The directory with the files of both Windows programs.
;   LISTS       The directory with the lists of the files to delete.
;   VERSION     The version, for example 1.0.0.
;   OUT         The setup program to write.
;
; docs/install-details.md tells the options and the keys of the registry.

; Windows 95, 98 and ME cannot start a Unicode setup program.
Unicode false
SetCompressor /SOLID lzma
ManifestDPIAware true
ManifestSupportedOS all
; A user without more permissions installs the program for this user only.
RequestExecutionLevel highest

!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "FileFunc.nsh"
!include "Sections.nsh"
!include "StrFunc.nsh"
!include "WinVer.nsh"
!include "WordFunc.nsh"
!include "x64.nsh"
${StrStr}

!define NAME "OpenPCOMM"
!define SITE "https://openpcomm.github.io"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${NAME}"
!define PROGRAM_KEY "Software\OpenPCOMM\Program"
!define TYPE_KEY "Software\Classes\.ws"
!define PROFILE_TYPE "OpenPCOMM.Profile"
; The folder of the 32-bit DLLs, if the program is a 64-bit program.
!define DLL32 "$INSTDIR\dll32"
; The exit codes for an administrator. 1 and 2 are from NSIS.
!define CODE_OPTION 3
!define CODE_IN_USE 4

Name "${NAME}"
OutFile "${OUT}"
!ifdef SIGN
  ; Sign the uninstaller and the setup program.
  !uninstfinalize '"${SIGN}" "%1"' = 0
  !finalize '"${SIGN}" "%1"' = 0
!endif
Icon "..\app\res\openpcomm.ico"
BrandingText "${NAME} ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey ProductName "${NAME}"
VIAddVersionKey ProductVersion "${VERSION}"
VIAddVersionKey FileVersion "${VERSION}"
VIAddVersionKey FileDescription "${NAME} Setup"
VIAddVersionKey LegalCopyright "AGPL-3.0-only"

Var Is64        ; 1 for the 64-bit program
Var Mode        ; AllUsers or CurrentUser
Var Components  ; the names of the selected components, with commas
Var Count       ; a number of components

!define MUI_ICON "..\app\res\openpcomm.ico"
!define MUI_UNICON "..\app\res\openpcomm.ico"
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION start_program
!define MUI_UNCONFIRMPAGE_TEXT_TOP "$(TEXT_KEEPS)"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!include "languages.nsh"

; ---------------------------------------------------------------------------
; Parts that the setup program and the uninstaller use

; Select the program for this computer, and the part of the registry for it.
!macro select_program
  StrCpy $Is64 0
  ${If} ${IsNativeAMD64}
  ${AndIf} ${AtLeastWin7}
    StrCpy $Is64 1
  ${ElseIf} ${IsNativeARM64}
  ${AndIf} ${AtLeastBuild} 22000  ; Windows 11 is the first with 64-bit programs of Intel.
    StrCpy $Is64 1
  ${EndIf}
  ${If} $Is64 == 1
    SetRegView 64
  ${EndIf}
!macroend

; Stop if a program uses a file. A silent setup stops immediately.
!macro check_file FILE
  ${If} ${FileExists} "${FILE}"
    !define ID ${__LINE__}
    try_${ID}:
    ClearErrors
    FileOpen $0 "${FILE}" a
    ${If} ${Errors}
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(TEXT_IN_USE)$\r$\n$\r$\n${FILE}" /SD IDCANCEL IDRETRY try_${ID}
      SetErrorLevel ${CODE_IN_USE}
      Quit
    ${EndIf}
    FileClose $0
    !undef ID
  ${EndIf}
!macroend

; Use a macro for each DLL.
!macro each_dll MACRO FOLDER
  !insertmacro ${MACRO} "${FOLDER}\ehlapi32.dll"
  !insertmacro ${MACRO} "${FOLDER}\pcsapi32.dll"
  !insertmacro ${MACRO} "${FOLDER}\pcseclvc.dll"
  !insertmacro ${MACRO} "${FOLDER}\pcshll32.dll"
  !insertmacro ${MACRO} "${FOLDER}\pcssrp32.dll"
  !insertmacro ${MACRO} "${FOLDER}\whlapi32.dll"
!macroend

; Stop if a program uses a file of the installation.
!macro check_files
  !insertmacro check_file "$INSTDIR\openpcomm.exe"
  !insertmacro each_dll check_file "$INSTDIR"
  !insertmacro each_dll check_file "${DLL32}"
!macroend

!macro delete_file FILE
  Delete "${FILE}"
!macroend

; Tell Windows that the types of files changed.
!macro refresh_types
  System::Call "shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)"
!macroend

; ---------------------------------------------------------------------------
; The components

Section "$(NAME_PROGRAM)" section_program
  SectionIn RO
  ${DisableX64FSRedirection}
  !insertmacro check_files
  ; The uninstaller knows the files of its version. This removes the files
  ; that the new version does not have, and components without a selection.
  ${If} ${FileExists} "$INSTDIR\uninstall.exe"
    ExecWait '"$INSTDIR\uninstall.exe" /S /UPGRADE /$Mode _?=$INSTDIR' $0
    ${If} $0 <> 0
      SetErrorLevel ${CODE_IN_USE}
      Quit
    ${EndIf}
  ${EndIf}

  SetOutPath "$INSTDIR"
  ${If} $Is64 == 1
    File "${ARTIFACTS}/openpcomm-win7-x64/build/win7-x64/app/openpcomm.exe"
  ${Else}
    File "${ARTIFACTS}/openpcomm-win32-picolibc/build/win32-picolibc/app/openpcomm.exe"
  ${EndIf}
  File "${ARTIFACTS}/openpcomm-win32-picolibc/LICENSE"
  File "${ARTIFACTS}/openpcomm-win32-picolibc/INTERFACE-EXCEPTION.md"
  File "${ARTIFACTS}/openpcomm-win32-picolibc/THIRD-PARTY.md"
  File "${ARTIFACTS}/openpcomm-win32-picolibc/BRANCHES.txt"
  SetOutPath "$INSTDIR\licenses"
  File /r "${ARTIFACTS}/openpcomm-win32-picolibc/licenses/*"
  File /r "${ARTIFACTS}/openpcomm-win7-x64/licenses/*"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; A DLL in a different folder gets the path of the program from this key.
  WriteRegStr SHCTX "${PROGRAM_KEY}" "" "$INSTDIR\openpcomm.exe"
  ${If} $Is64 == 1
    SetRegView 32
    WriteRegStr SHCTX "${PROGRAM_KEY}" "" "$INSTDIR\openpcomm.exe"
    SetRegView 64
  ${EndIf}
SectionEnd

Section "$(NAME_DLLS)" section_dlls
  ${If} $Is64 == 1
    File "${ARTIFACTS}/openpcomm-win7-x64/*.dll"
    SetOutPath "${DLL32}"
  ${EndIf}
  File "${ARTIFACTS}/openpcomm-win32-picolibc/*.dll"
  SetOutPath "$INSTDIR"
SectionEnd

Section "$(NAME_PRINTERS)" section_printers
  SetOutPath "$INSTDIR\printers"
  File "${ARTIFACTS}/openpcomm-win32-picolibc/printers/*"
  SetOutPath "$INSTDIR"
SectionEnd

Section "$(NAME_FILETYPE)" section_filetype
  ; Keep the program that opened the files before, to restore it later.
  ReadRegStr $0 SHCTX "${TYPE_KEY}" ""
  ${If} $0 != "${PROFILE_TYPE}"
    WriteRegStr SHCTX "${TYPE_KEY}" "OpenPCOMM.Before" "$0"
  ${EndIf}
  WriteRegStr SHCTX "${TYPE_KEY}" "" "${PROFILE_TYPE}"
  WriteRegStr SHCTX "Software\Classes\${PROFILE_TYPE}" "" "$(TEXT_PROFILE)"
  WriteRegStr SHCTX "Software\Classes\${PROFILE_TYPE}\DefaultIcon" "" "$INSTDIR\openpcomm.exe,0"
  WriteRegStr SHCTX "Software\Classes\${PROFILE_TYPE}\shell\open\command" "" '"$INSTDIR\openpcomm.exe" "%1"'
  !insertmacro refresh_types
SectionEnd

Section "$(NAME_STARTMENU)" section_startmenu
  CreateShortcut "$SMPROGRAMS\${NAME}.lnk" "$INSTDIR\openpcomm.exe"
SectionEnd

Section /o "$(NAME_DESKTOP)" section_desktop
  CreateShortcut "$DESKTOP\${NAME}.lnk" "$INSTDIR\openpcomm.exe"
SectionEnd

Section /o "$(NAME_PROGRAMMING)" section_programming
  ${If} $Is64 == 1
    SetOutPath "$INSTDIR\programming\x64"
    File "${ARTIFACTS}/openpcomm-win7-x64/programming/*.lib"
  ${EndIf}
  SetOutPath "$INSTDIR\programming\x86"
  File "${ARTIFACTS}/openpcomm-win32-picolibc/programming/*.lib"
  SetOutPath "$INSTDIR\programming"
  File /x *.lib "${ARTIFACTS}/openpcomm-win32-picolibc/programming/*"
  SetOutPath "$INSTDIR"
SectionEnd

Section /o "$(NAME_POLICIES)" section_policies
  SetOutPath "$INSTDIR\policies"
  File /r "${ARTIFACTS}/openpcomm-win32-picolibc/policies/*"
  SetOutPath "$INSTDIR"
SectionEnd

; Use a macro for each component that the user can select. The names are for
; the command line and the registry, thus do not change them.
!macro each_component MACRO
  !insertmacro ${MACRO} ${section_dlls} "dlls"
  !insertmacro ${MACRO} ${section_printers} "printers"
  !insertmacro ${MACRO} ${section_filetype} "filetype"
  !insertmacro ${MACRO} ${section_startmenu} "startmenu"
  !insertmacro ${MACRO} ${section_desktop} "desktop"
  !insertmacro ${MACRO} ${section_programming} "programming"
  !insertmacro ${MACRO} ${section_policies} "policies"
!macroend

; Add a component to the list if it is selected.
!macro add_component SECTION NAME
  ${If} ${SectionIsSelected} ${SECTION}
    StrCpy $Components "$Components${NAME},"
  ${EndIf}
!macroend

; Tell Windows how to remove the program.
Section
  StrCpy $Components ""
  !insertmacro each_component add_component
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayName" "${NAME}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\openpcomm.exe"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "Publisher" "${NAME}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "URLInfoAbout" "${SITE}"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "Components" "$Components"
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe" /$Mode'
  WriteRegStr SHCTX "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S /$Mode'
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD SHCTX "${UNINSTALL_KEY}" "EstimatedSize" $0
SectionEnd

; ---------------------------------------------------------------------------
; The start of the setup program

; Select a component if the list has its name.
!macro select_component SECTION NAME
  ${StrStr} $0 ",$Components," ",${NAME},"
  ${If} $0 == ""
    !insertmacro UnselectSection ${SECTION}
  ${Else}
    !insertmacro SelectSection ${SECTION}
    IntOp $Count $Count + 1
  ${EndIf}
!macroend

; Select the components in the list $Components. $Count gets their number.
Function select_components
  StrCpy $Count 0
  !insertmacro each_component select_component
FunctionEnd

; Stop because of an incorrect option. $0 has the option.
Function stop_option
  MessageBox MB_OK|MB_ICONSTOP "$(TEXT_OPTION) $0" /SD IDOK
  SetErrorLevel ${CODE_OPTION}
  Quit
FunctionEnd

; Get the users who get the program. The default is all users, if the
; permissions are sufficient and this user has no installation.
Function select_mode
  ; Windows without accounts gives an error. It has one installation.
  ClearErrors
  UserInfo::GetAccountType
  Pop $1
  ${If} ${Errors}
  ${OrIfNot} ${IsNT}
    StrCpy $1 "Admin"
  ${EndIf}
  ReadRegStr $2 HKCU "${UNINSTALL_KEY}" "InstallLocation"
  ReadRegStr $3 HKLM "${UNINSTALL_KEY}" "InstallLocation"
  ${GetParameters} $4
  StrCpy $Mode CurrentUser
  ${If} $1 == "Admin"
    ${If} $2 == ""
    ${OrIf} $3 != ""
      StrCpy $Mode AllUsers
    ${EndIf}
  ${EndIf}
  ClearErrors
  ${GetOptions} $4 "/CurrentUser" $0
  ${IfNot} ${Errors}
  ${AndIf} ${IsNT}
    StrCpy $Mode CurrentUser
  ${EndIf}
  ClearErrors
  ${GetOptions} $4 "/AllUsers" $0
  ${IfNot} ${Errors}
    ${If} $1 != "Admin"
      StrCpy $0 "/AllUsers"
      Call stop_option
    ${EndIf}
    StrCpy $Mode AllUsers
  ${EndIf}
FunctionEnd

Function .onInit
  !insertmacro select_program
  Call select_mode
  ${If} $Mode == AllUsers
    SetShellVarContext all
  ${Else}
    SetShellVarContext current
  ${EndIf}

  ; The option /D has priority, then the folder of the last installation.
  ${If} $INSTDIR == ""
    ReadRegStr $INSTDIR SHCTX "${UNINSTALL_KEY}" "InstallLocation"
  ${EndIf}
  ${If} $INSTDIR == ""
    ${If} $Mode == CurrentUser
      StrCpy $INSTDIR "$LOCALAPPDATA\Programs\${NAME}"
    ${ElseIf} $Is64 == 1
      StrCpy $INSTDIR "$PROGRAMFILES64\${NAME}"
    ${Else}
      StrCpy $INSTDIR "$PROGRAMFILES\${NAME}"
    ${EndIf}
  ${EndIf}

  ; An upgrade keeps the components.
  ClearErrors
  ReadRegStr $Components SHCTX "${UNINSTALL_KEY}" "Components"
  ${IfNot} ${Errors}
    Call select_components
  ${EndIf}
  ${GetParameters} $1
  ClearErrors
  ${GetOptions} $1 "/COMPONENTS=" $Components
  ${IfNot} ${Errors}
    Call select_components
    ; Each word in the list must be the name of a component.
    StrCpy $2 0
    ${If} $Components != ""
      ${WordFind} "$Components," "," "#" $2
    ${EndIf}
    ${If} $Count <> $2
      StrCpy $0 "/COMPONENTS=$Components"
      Call stop_option
    ${EndIf}
  ${EndIf}
FunctionEnd

; Start the program from the last page. Explorer starts it, thus it does not
; get the permissions of the setup program.
Function start_program
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\openpcomm.exe"'
FunctionEnd

; ---------------------------------------------------------------------------
; The uninstaller. It keeps the profiles and the settings of each user.

Function un.onInit
  !insertmacro select_program
  SetShellVarContext all
  ${un.GetParameters} $1
  ClearErrors
  ${un.GetOptions} $1 "/CurrentUser" $0
  ${IfNot} ${Errors}
    SetShellVarContext current
  ${EndIf}
FunctionEnd

Section "Uninstall"
  ${DisableX64FSRedirection}
  !insertmacro check_files
  ${un.GetParameters} $1
  ClearErrors
  ${un.GetOptions} $1 "/UPGRADE" $0
  ${If} ${Errors}
    ExecWait '"$INSTDIR\openpcomm.exe" /unregister'
  ${EndIf}

  !insertmacro each_dll delete_file "$INSTDIR"
  !insertmacro each_dll delete_file "${DLL32}"
  ; This list has the files of the other folders.
  !include "${LISTS}/delete.nsh"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\INTERFACE-EXCEPTION.md"
  Delete "$INSTDIR\THIRD-PARTY.md"
  Delete "$INSTDIR\BRANCHES.txt"
  Delete "$INSTDIR\openpcomm.exe"
  Delete "$INSTDIR\uninstall.exe"
  ; These commands keep a folder with files of the user.
  RMDir "${DLL32}"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${NAME}.lnk"
  Delete "$DESKTOP\${NAME}.lnk"

  ReadRegStr $0 SHCTX "${TYPE_KEY}" ""
  ${If} $0 == "${PROFILE_TYPE}"
    ReadRegStr $0 SHCTX "${TYPE_KEY}" "OpenPCOMM.Before"
    ${If} $0 == ""
      DeleteRegValue SHCTX "${TYPE_KEY}" ""
    ${Else}
      WriteRegStr SHCTX "${TYPE_KEY}" "" "$0"
    ${EndIf}
  ${EndIf}
  DeleteRegValue SHCTX "${TYPE_KEY}" "OpenPCOMM.Before"
  DeleteRegKey /ifempty SHCTX "${TYPE_KEY}"
  DeleteRegKey SHCTX "Software\Classes\${PROFILE_TYPE}"
  !insertmacro refresh_types
  DeleteRegKey SHCTX "${UNINSTALL_KEY}"
  DeleteRegKey SHCTX "${PROGRAM_KEY}"
  DeleteRegKey /ifempty SHCTX "Software\OpenPCOMM"
  ${If} $Is64 == 1
    SetRegView 32
    DeleteRegKey SHCTX "${PROGRAM_KEY}"
    DeleteRegKey /ifempty SHCTX "Software\OpenPCOMM"
  ${EndIf}
SectionEnd
