; ==============================================================================
; PortPeek NSIS Installer Script (v0.3.0)
; Lightweight, Modern UI 2, Per-User (No Admin Rights Required)
; ==============================================================================

Unicode True
SetCompressor /SOLID lzma
RequestExecutionLevel user

!define PRODUCT_NAME "PortPeek"
!define PRODUCT_VERSION "0.3.0"
!define PRODUCT_VERSION_QUAD "0.3.0.0"
!define PRODUCT_PUBLISHER "PortPeek"
!define PRODUCT_WEB_SITE "https://i-ayushsingh.github.io/PortPeek/"
!define PRODUCT_EXE "PortPeek.exe"
!define PRODUCT_DIR_REGKEY "Software\PortPeek"
!define PRODUCT_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\PortPeek"
!define PRODUCT_UNINST_ROOT_KEY HKCU

!ifndef PORTPEEK_BUILD_EXE
  !define PORTPEEK_BUILD_EXE "out\batch\PortPeek.exe"
!endif
!ifndef PORTPEEK_OUT_FILE
  !define PORTPEEK_OUT_FILE "out\installer\PortPeek-Setup-v0.3.0.exe"
!endif

OutFile "${PORTPEEK_OUT_FILE}"
Name "${PRODUCT_NAME} ${PRODUCT_VERSION}"
InstallDir "$LOCALAPPDATA\Programs\PortPeek"
InstallDirRegKey HKCU "${PRODUCT_DIR_REGKEY}" ""

; Setup executable version metadata
VIProductVersion "${PRODUCT_VERSION_QUAD}"
VIAddVersionKey "ProductName" "${PRODUCT_NAME}"
VIAddVersionKey "CompanyName" "${PRODUCT_PUBLISHER}"
VIAddVersionKey "FileDescription" "PortPeek Setup (Per-User, Unsigned)"
VIAddVersionKey "FileVersion" "${PRODUCT_VERSION_QUAD}"
VIAddVersionKey "ProductVersion" "${PRODUCT_VERSION_QUAD}"
VIAddVersionKey "LegalCopyright" "MIT License - PortPeek Contributors"

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "nsDialogs.nsh"
!include "StrFunc.nsh"
${UnStrStr}

; Interface Settings
!define MUI_ABORTWARNING
!define MUI_ICON "res\appicon.ico"
!define MUI_UNICON "res\appicon.ico"

; Uninstaller state: preserve settings unless user explicitly checks removal.
Var UnRemoveDataCheckbox
Var UnRemoveDataState

; ------------------------------------------------------------------------------
; Installer Pages
; ------------------------------------------------------------------------------
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES

; Finish Page with optional Launch + optional Desktop Shortcut
!define MUI_FINISHPAGE_RUN "$INSTDIR\${PRODUCT_EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "Launch PortPeek now"
!define MUI_FINISHPAGE_SHOWREADME ""
!define MUI_FINISHPAGE_SHOWREADME_NOTCHECKED
!define MUI_FINISHPAGE_SHOWREADME_TEXT "Create Desktop Shortcut"
!define MUI_FINISHPAGE_SHOWREADME_FUNCTION CreateDesktopShortcutOpt
!insertmacro MUI_PAGE_FINISH

; ------------------------------------------------------------------------------
; Uninstaller Pages (with explicit optional user-data removal checkbox)
; ------------------------------------------------------------------------------
UninstPage custom un.OptionsPageCreate un.OptionsPageLeave
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_UNPAGE_FINISH

!insertmacro MUI_LANGUAGE "English"

; ------------------------------------------------------------------------------
; Helper: delete shortcut only if target matches expected path inside $INSTDIR
; (Never removes user-replaced shortcuts targeting unrelated applications.)
; ------------------------------------------------------------------------------
Function un.DeleteShortcutIfOwned
    Exch $R0 ; shortcut path
    Exch
    Exch $R1 ; expected target path
    Push $R2
    Push $R3
    Push $R4

    IfFileExists "$R0" 0 _done

    ; Use Windows Shell COM IShellLinkW? No external process: verify via PowerShell-free
    ; approach? Better: use System::Call IShellLinkW -> IPersistFile -> GetPath.
    ; Keep buffer zeroed (520 bytes = MAX_PATH UTF-16).
    System::Call 'ole32::CoCreateInstance(g "{00021401-0000-0000-C000-000000000046}", p 0, i 1, g "{000214F9-0000-0000-C000-000000000046}", *p .r2) i .r3'
    ${If} $3 != 0
        Goto _done
    ${EndIf}
    ; QueryInterface IPersistFile
    System::Call '$2->0(g "{0000010b-0000-0000-C000-000000000046}", *p .r4) i .r3'
    ${If} $3 != 0
        System::Call '$2->2()'
        Goto _done
    ${EndIf}
    ; IPersistFile::Load(path, STGM_READ)
    System::Call '$4->5(w "$R0", i 0) i .r3'
    ${If} $3 == 0
        System::Alloc 520
        Pop $R3
        ; IShellLinkW::GetPath(pszFile, cch, pfd, fFlags)
        System::Call '$2->3(p $R3, i 260, p 0, i 0) i .r3'
        ${If} $3 == 0
            System::Call '*$R3(&w260 .r3)'
            ${If} $3 == $R1
                Delete "$R0"
            ${EndIf}
        ${EndIf}
        System::Free $R3
    ${EndIf}
    System::Call '$4->2()'
    System::Call '$2->2()'

_done:
    Pop $R4
    Pop $R3
    Pop $R2
    Pop $R1
    Pop $R0
FunctionEnd

; ------------------------------------------------------------------------------
; Installer Section
; ------------------------------------------------------------------------------
Section "MainSection" SEC01
    SetOutPath "$INSTDIR"
    SetOverwrite on

    ; Ask only the matching installed PortPeek instance to close cooperatively.
    Call RequestPortPeekClose

    File "/oname=${PRODUCT_EXE}" "${PORTPEEK_BUILD_EXE}"
    File "LICENSE"
    File "THIRD-PARTY-NOTICES.txt"
    File "README.md"
    File "res\appicon.ico"

    ; Start Menu Shortcuts (never duplicates existing names)
    CreateDirectory "$SMPROGRAMS\PortPeek"
    CreateShortcut "$SMPROGRAMS\PortPeek\PortPeek.lnk" "$INSTDIR\${PRODUCT_EXE}" "" "$INSTDIR\appicon.ico" 0
    CreateShortcut "$SMPROGRAMS\PortPeek\Uninstall PortPeek.lnk" "$INSTDIR\Uninstall.exe" "" "$INSTDIR\appicon.ico" 0

    WriteUninstaller "$INSTDIR\Uninstall.exe"

    ; Installation metadata only (preserves all user preferences on upgrade)
    WriteRegStr HKCU "${PRODUCT_DIR_REGKEY}" "" "$INSTDIR"
    WriteRegStr HKCU "${PRODUCT_DIR_REGKEY}" "Version" "${PRODUCT_VERSION}"

    ; Windows Installed Apps registration (per-user, no admin required)
    WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayName" "${PRODUCT_NAME}"
    WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "UninstallString" "$INSTDIR\Uninstall.exe"
    WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayIcon" "$INSTDIR\${PRODUCT_EXE},0"
    WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "DisplayVersion" "${PRODUCT_VERSION}"
    WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "URLInfoAbout" "${PRODUCT_WEB_SITE}"
    WriteRegStr ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "Publisher" "${PRODUCT_PUBLISHER}"
    WriteRegDWORD ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "NoModify" 1
    WriteRegDWORD ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "NoRepair" 1

    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    IntFmt $0 "0x%08X" $0
    WriteRegDWORD ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Function CreateDesktopShortcutOpt
    CreateShortcut "$DESKTOP\PortPeek.lnk" "$INSTDIR\${PRODUCT_EXE}" "" "$INSTDIR\appicon.ico" 0
FunctionEnd

; ------------------------------------------------------------------------------
; Custom Uninstaller Options Page (preserve settings by default)
; ------------------------------------------------------------------------------
Function un.OptionsPageCreate
    !insertmacro MUI_HEADER_TEXT "Uninstall PortPeek" "Choose whether to keep or remove your local settings."
    nsDialogs::Create 1018
    Pop $0
    ${If} $0 == error
        Abort
    ${EndIf}

    ${NSD_CreateLabel} 0 0 100% 34u "PortPeek will be removed from:$\r$\n$INSTDIR$\r$\n$\r$\nYour projects, .portpeek files, and portpeek.json files are never deleted."
    Pop $0

    ${NSD_CreateCheckbox} 0 46u 100% 14u "Also remove PortPeek settings and local application data"
    Pop $UnRemoveDataCheckbox
    ${NSD_SetState} $UnRemoveDataCheckbox ${BST_UNCHECKED}

    ${NSD_CreateLabel} 14u 62u 96% 32u "Removes saved preferences, pinned services, port watches, local history, and PortPeek's isolated Mobile Canvas browser profile."
    Pop $0

    nsDialogs::Show
FunctionEnd

Function un.OptionsPageLeave
    ${NSD_GetState} $UnRemoveDataCheckbox $UnRemoveDataState
FunctionEnd

; ------------------------------------------------------------------------------
; Uninstaller Section
; ------------------------------------------------------------------------------
Section "Uninstall"
    Call un.RequestPortPeekClose

    ; Remove startup registration ONLY if it references this installation.
    ReadRegStr $0 HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "PortPeek"
    ${If} $0 != ""
        ${UnStrStr} $1 $0 "$INSTDIR\${PRODUCT_EXE}"
        ${If} $1 != ""
            DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "PortPeek"
        ${EndIf}
    ${EndIf}

    ; Always remove install metadata & Installed Apps entry.
    DeleteRegValue HKCU "${PRODUCT_DIR_REGKEY}" ""
    DeleteRegValue HKCU "${PRODUCT_DIR_REGKEY}" "Version"
    DeleteRegKey ${PRODUCT_UNINST_ROOT_KEY} "${PRODUCT_UNINST_KEY}"

    ; Optional full PortPeek-owned local data removal (default: preserved).
    ${If} $UnRemoveDataState == ${BST_CHECKED}
        DeleteRegKey HKCU "Software\PortPeek"
        RMDir /r "$LOCALAPPDATA\PortPeek\WebView2"
        RMDir "$LOCALAPPDATA\PortPeek"
    ${EndIf}

    ; Remove installer-owned shortcuts ONLY if they still target this installation.
    Push "$INSTDIR\${PRODUCT_EXE}"
    Push "$SMPROGRAMS\PortPeek\PortPeek.lnk"
    Call un.DeleteShortcutIfOwned

    Push "$INSTDIR\Uninstall.exe"
    Push "$SMPROGRAMS\PortPeek\Uninstall PortPeek.lnk"
    Call un.DeleteShortcutIfOwned

    RMDir "$SMPROGRAMS\PortPeek"

    Push "$INSTDIR\${PRODUCT_EXE}"
    Push "$DESKTOP\PortPeek.lnk"
    Call un.DeleteShortcutIfOwned

    ; Remove installer-owned files ONLY; non-recursive RMDir preserves unrelated files.
    Delete "$INSTDIR\${PRODUCT_EXE}"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\THIRD-PARTY-NOTICES.txt"
    Delete "$INSTDIR\README.md"
    Delete "$INSTDIR\appicon.ico"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"

    SetAutoClose false
SectionEnd

; ------------------------------------------------------------------------------
; Cooperative shutdown helpers (no force-kill by process name)
; ------------------------------------------------------------------------------
Function RequestPortPeekClose
    StrCpy $1 0
    pp_install_find:
        FindWindow $0 "PortPeek_Hidden_Msg_Class" "PortPeek"
        StrCmp $0 0 pp_install_done
        SendMessage $0 0x0010 0 0 ; WM_CLOSE
        Sleep 250
        IntOp $1 $1 + 1
        IntCmp $1 20 pp_install_timeout pp_install_find pp_install_find
    pp_install_timeout:
        FindWindow $0 "PortPeek_Hidden_Msg_Class" "PortPeek"
        StrCmp $0 0 pp_install_done
        MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "PortPeek is still running and did not close cooperatively. Close it manually (including its tray icon), then choose Retry. Choose Cancel to leave the current installation unchanged." IDRETRY pp_install_retry
        Abort
    pp_install_retry:
        StrCpy $1 0
        Goto pp_install_find
    pp_install_done:
FunctionEnd

Function un.RequestPortPeekClose
    StrCpy $1 0
    pp_uninstall_find:
        FindWindow $0 "PortPeek_Hidden_Msg_Class" "PortPeek"
        StrCmp $0 0 pp_uninstall_done
        SendMessage $0 0x0010 0 0 ; WM_CLOSE
        Sleep 250
        IntOp $1 $1 + 1
        IntCmp $1 20 pp_uninstall_timeout pp_uninstall_find pp_uninstall_find
    pp_uninstall_timeout:
        FindWindow $0 "PortPeek_Hidden_Msg_Class" "PortPeek"
        StrCmp $0 0 pp_uninstall_done
        MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "PortPeek is still running and did not close cooperatively. Close it manually (including its tray icon), then choose Retry. Choose Cancel to leave the current installation unchanged." IDRETRY pp_uninstall_retry
        Abort
    pp_uninstall_retry:
        StrCpy $1 0
        Goto pp_uninstall_find
    pp_uninstall_done:
FunctionEnd

Function .onInit
    Call RequestPortPeekClose
FunctionEnd

Function un.onInit
    Call un.RequestPortPeekClose
FunctionEnd
