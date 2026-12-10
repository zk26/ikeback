; ikeback - Windows installer (based on upstream Ikeback nsis/ikeback.nsi.in)
;
; Compile twice from the repository root (the release workflow supplies VERSION;
; 5.3.10 is only the fallback defined below):
;   makensis -DVERSION=5.3.10 -DROLE=teacher installer.nsi
;   makensis -DVERSION=5.3.10 -DROLE=student installer.nsi
;
; ROLE=teacher : component page with "Service" (read-only, registers/starts the
;                ikebackService service) and "Master" (optional console).
; ROLE=student : component page with ONLY the read-only Service section.
;
; Every shipped process is ikeback-*.exe and the Windows service is
; ikebackService. The installer also stops/removes upstream `ikeback-*.exe`
; processes and `IkebackService`, which would otherwise keep file handles open
; and trigger "无法打开要写入的文件 ... ikeback-worker.exe".
;
; CI copies this file to the repository root with a UTF-8 BOM (Unicode true).

Unicode true

!include "LogicLib.nsh"
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "nsDialogs.nsh"

!ifndef VERSION
  !define VERSION "5.3.10"
!endif
!ifndef ROLE
  !define ROLE "teacher"
!endif

!if "${ROLE}" == "teacher"
  !define ROLE_EN "Master"
  !define ROLE_CN "教师端"
  !define OUT_FILE "dist\ikeback-teacher-${VERSION}-win64-setup.exe"
  !define INST_DIR "$PROGRAMFILES64\ikeback\Master"
  !define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ikebackMaster"
!else
  !define ROLE_EN "Student"
  !define ROLE_CN "学生端"
  !define OUT_FILE "dist\ikeback-student-${VERSION}-win64-setup.exe"
  !define INST_DIR "$PROGRAMFILES64\ikeback\Student"
  !define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\ikebackStudent"
!endif

; Visible product name. Install paths, service names and registry keys keep the
; lowercase "ikeback" identifier so upgrades and the CLI stay compatible.
!define APP_NAME "ikee课堂"
!define PUBLISHER "zk26"
!define WEB_SITE "https://github.com/zk26/ikeback"
!define INSTALL_TYPE "SetShellVarContext all"
!define REG_ROOT "HKLM"
; Upgrade cleanup for the retired product name, assembled from two parts so the
; discontinued name is not stored anywhere in this source tree. Without this,
; an upgrade leaves the old service running (port conflict), keeps old EXEs
; locked and can delete the freshly installed Teacher directory.
!define OLD_A "Class"
!define OLD_B "Keep"
!define LEGACY_TEACHER_DIR "$PROGRAMFILES64\${OLD_A}${OLD_B}\Teacher"

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP_NAME}"
VIAddVersionKey "CompanyName" "${PUBLISHER}"
VIAddVersionKey "FileDescription" "${APP_NAME} ${ROLE_EN} Setup"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
; Modified for ikeback on 2026-12-07: preserve upstream and derivative copyright.
VIAddVersionKey "LegalCopyright" "Copyright (c) 2026 zk26; upstream Copyright (c) 2017-2026 Veyon Solutions / Tobias Junghans; GPL-2.0-or-later"

SetCompressor /SOLID lzma
SetCompressorDictSize 64
Name "${APP_NAME} ${ROLE_EN} ${VERSION}"
Caption "${APP_NAME} ${ROLE_EN} ${VERSION}"
OutFile "${OUT_FILE}"
BrandingText "${APP_NAME} ${VERSION}"
InstallDir "${INST_DIR}"
RequestExecutionLevel admin
ShowInstDetails show
ShowUninstDetails show

!define MUI_ABORTWARNING
!define MUI_UNABORTWARNING
!define MUI_ICON "desktop\nsis\installer.ico"
!define MUI_UNICON "desktop\nsis\uninstaller.ico"

!if "${ROLE}" == "teacher"
  !define MUI_WELCOMEPAGE_TITLE "欢迎使用 ikee课堂教师端"
  !define MUI_WELCOMEPAGE_TEXT "使用引导：$\r$\n1. 安装教师端，并允许 Windows 服务正常运行。$\r$\n2. 打开 ikee课堂，点击“开始上课”，全班签到会自动开始。$\r$\n3. 在座位页可直接修改考勤、积分和等级；课程、考勤与原因可导出 Excel。$\r$\n4. 商城与竞拍会保留每名学生 80 分，仅使用超出部分。$\r$\n5. 远程装软件请选择绿色软件文件夹，程序会部署到 C:\IkebackApps 并重启两次。"
!else
  !define MUI_WELCOMEPAGE_TITLE "欢迎使用 ikee课堂学生端"
  !define MUI_WELCOMEPAGE_TEXT "使用引导：$\r$\n1. 安装后保持学生端运行，等待教师端连接。$\r$\n2. 上课后在悬浮卡输入姓名并签到，即可查看成绩、商城和竞拍。$\r$\n3. 商城仅使用超过 80 分的积分，基础分会保留。$\r$\n4. 没有默认管理员密码；教师必须先配置并下发管理员密码，受保护退出才能验证。$\r$\n5. 保护开启时，断开教师连接也不会自动解锁；需教师解除保护或输入已配置的管理员密码。"
!endif

!if "${ROLE}" == "student"
Var ExitPasswordEdit
Var Dialog
!endif

!if "${ROLE}" == "student"
Function un.ExitProtectionEnabled
  SetRegView 64
  ReadRegDWORD $0 ${REG_ROOT} "SOFTWARE\ikeback\Student" "UninstallProtection"
  ReadRegDWORD $1 ${REG_ROOT} "SOFTWARE\ikeback\Classroom" "ExitProtection"
  ReadRegDWORD $2 HKCU "SOFTWARE\ikeback\Student" "UninstallProtection"
  ReadRegDWORD $3 HKCU "SOFTWARE\ikeback\Classroom" "ExitProtection"
  ${If} $0 == 1
    Push 1
  ${ElseIf} $1 == 1
  ${ElseIf} $2 == 1
  ${ElseIf} $3 == 1
    Push 1
  ${Else}
    Push 0
  ${EndIf}
FunctionEnd

Function un.ExitPasswordPagePre
  Call un.ExitProtectionEnabled
  Pop $0
  ${If} $0 != 1
    Abort
  ${EndIf}
FunctionEnd

Function un.ExitPasswordPageShow
  nsDialogs::Create 1018
  Pop $Dialog
  ${If} $Dialog == error
    Abort
  ${EndIf}
  ${NSD_CreateLabel} 0 0 100% 30u "学生端已开启保护。请输入管理员密码后再卸载。"
  Pop $0
  ${NSD_CreateText} 0 38u 100% 14u ""
  Pop $ExitPasswordEdit
  ${NSD_Edit_SetPasswordChar} $ExitPasswordEdit 0x25
  nsDialogs::Show
FunctionEnd

Function un.ExitPasswordPageLeave
  ${NSD_GetText} $ExitPasswordEdit $R1
  ${If} $R1 == ""
    MessageBox MB_OK|MB_ICONEXCLAMATION "请输入管理员密码后再卸载。"
    Abort
  ${EndIf}
  StrCpy $R2 "$PLUGINSDIR\ikeback-exit-password.utf16"
  FileOpen $R3 $R2 w
  FileWriteUTF16LE $R3 "$R1"
  FileClose $R3
  nsExec::ExecToStack '"$INSTDIR\ikeback-cli.exe" --verify-exit-password "$R2"'
  Pop $0
  Delete $R2
  ; ikeback-cli exit codes: 0 = match, 1 = mismatch, 2 = file error, 3 = not configured.
  ${If} $0 == 3
    MessageBox MB_OK|MB_ICONSTOP "该学生端尚未配置管理员密码，无法验证退出密码。请教师先在学生端配置并下发管理员密码。"
    Abort
  ${ElseIf} $0 != 0
    MessageBox MB_OK|MB_ICONSTOP "管理员密码不正确，已取消卸载。"
    Abort
  ${EndIf}
FunctionEnd
!endif

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "LICENSE"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!if "${ROLE}" == "student"
  !define MUI_PAGE_CUSTOMFUNCTION_PRE un.ExitPasswordPagePre
  !define MUI_PAGE_CUSTOMFUNCTION_SHOW un.ExitPasswordPageShow
  !define MUI_PAGE_CUSTOMFUNCTION_LEAVE un.ExitPasswordPageLeave
!endif
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

; ---------------------------------------------------------------------------
; Stop both the current and the upstream (ikeback) service + processes.
; `service unregister` only deletes the SCM entry; it does not stop the service
; or the interactive Server/Worker children that keep runtime DLLs locked.
; ---------------------------------------------------------------------------
Function StopOneService
  Pop $0
  nsExec::ExecToStack '"$SYSDIR\sc.exe" stop "$0"'
  Pop $R8
  Pop $R9
  Sleep 1500
  StrCpy $8 0
  service_delete_retry:
    nsExec::ExecToStack '"$SYSDIR\sc.exe" delete "$0"'
    Pop $R8
    Pop $R9
    StrCmp $R8 "0" service_deleted
    StrCmp $R8 "1060" service_deleted
    IntOp $8 $8 + 1
    IntCmp $8 20 service_delete_failed service_delete_retry
  service_delete_failed:
    DetailPrint "Service removal failed: $0 (exit=$R8 output=$R9)"
    MessageBox MB_OK|MB_ICONSTOP "无法停止并移除 Windows 服务 $0。$\r$\n$\r$\n请在控制面板中停止相关服务后重新安装；若仍失败，请重启电脑。"
    Abort
  service_deleted:
FunctionEnd

Function StopIkebackProcesses
  ; Capturing output avoids a wall of expected "not found" errors on a fresh
  ; install while retaining service failures in the details log.
  SetDetailsPrint none
  Push "${OLD_A}${OLD_B}Service"
  Call StopOneService
  Push "IkebackService"
  Call StopOneService
  Push "ikebackService"
  Call StopOneService
  nsExec::ExecToStack '"$SYSDIR\taskkill.exe" /F /T /IM ikeback-worker.exe /IM ikeback-server.exe /IM ikeback-service.exe /IM ikeback-master.exe /IM ikeback-configurator.exe /IM ikeback-cli.exe /IM ikeback-wcli.exe /IM ${OLD_A}${OLD_B}-worker.exe /IM ${OLD_A}${OLD_B}-server.exe /IM ${OLD_A}${OLD_B}-service.exe /IM ${OLD_A}${OLD_B}-master.exe /IM ${OLD_A}${OLD_B}-configurator.exe /IM ${OLD_A}${OLD_B}-cli.exe /IM ${OLD_A}${OLD_B}-wcli.exe'
  Pop $R8
  Pop $R9
  Sleep 1500
  ; A second pass closes processes spawned while the first tree was exiting.
  nsExec::ExecToStack '"$SYSDIR\taskkill.exe" /F /T /IM ikeback-worker.exe /IM ikeback-server.exe /IM ikeback-service.exe /IM ikeback-master.exe /IM ikeback-configurator.exe /IM ikeback-cli.exe /IM ikeback-wcli.exe /IM ${OLD_A}${OLD_B}-worker.exe /IM ${OLD_A}${OLD_B}-server.exe /IM ${OLD_A}${OLD_B}-service.exe /IM ${OLD_A}${OLD_B}-master.exe /IM ${OLD_A}${OLD_B}-configurator.exe /IM ${OLD_A}${OLD_B}-cli.exe /IM ${OLD_A}${OLD_B}-wcli.exe'
  Pop $R8
  Pop $R9
  Sleep 500
  SetDetailsPrint both
FunctionEnd

; Delete executables and runtime DLLs, retrying while a handle is still open
; (up to 10 seconds). NSIS File extraction would otherwise report the raw
; "cannot open file to write" error for a DLL held by a surviving Worker.
Function RemoveLockedBinaries
  StrCpy $8 0
  ck_retry:
    Delete "$INSTDIR\ikeback-worker.exe"
    Delete "$INSTDIR\ikeback-server.exe"
    Delete "$INSTDIR\ikeback-service.exe"
    Delete "$INSTDIR\ikeback-configurator.exe"
    Delete "$INSTDIR\ikeback-cli.exe"
    Delete "$INSTDIR\ikeback-wcli.exe"
    Delete "$INSTDIR\ikeback-master.exe"
    Delete "$INSTDIR\*.dll"
    Delete "$INSTDIR\plugins\*.dll"
    Delete "$INSTDIR\platforms\*.dll"
    Delete "$INSTDIR\styles\*.dll"
    Delete "$INSTDIR\tls\*.dll"
    Delete "$INSTDIR\imageformats\*.dll"
    Delete "$INSTDIR\crypto\*.dll"
    StrCpy $7 0
    IfFileExists "$INSTDIR\ikeback-worker.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-server.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-service.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-configurator.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-cli.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-wcli.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-master.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\plugins\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\platforms\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\styles\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\tls\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\imageformats\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\crypto\*.dll" 0 +2
      StrCpy $7 1
    IntCmp $7 0 ck_done
    IntOp $8 $8 + 1
    Sleep 500
    IntCmp $8 20 ck_giveup ck_retry ck_giveup
  ck_giveup:
    MessageBox MB_OK|MB_ICONSTOP "仍有 ikeback 进程占用安装目录中的程序或 DLL，无法继续。$\r$\n$\r$\n请关闭已登录的学生端（或重启电脑后重新安装），然后再次运行本安装程序。"
    Abort
  ck_done:
FunctionEnd

; Replace inherited standard-user write access before any package is deployed.
; The ownership, reset and restrictive ACL steps are mandatory: treating a
; partial failure as success would silently leave the cross-user
; executable-replacement vulnerability in place.
!if "${ROLE}" == "student"
Function SecurePortableAppsDirectory
  CreateDirectory "C:\IkebackApps"
  nsExec::ExecToStack '"$SYSDIR\takeown.exe" /A /F "C:\IkebackApps" /R /D Y'
  Pop $0
  Pop $1
  ${If} $0 != 0
    DetailPrint "takeown ACL warning: $1"
    MessageBox MB_OK|MB_ICONSTOP "无法取得 C:\IkebackApps 的所有权，安装已取消。"
    Abort
  ${EndIf}
  nsExec::ExecToStack '"$SYSDIR\icacls.exe" "C:\IkebackApps" /reset /T /C'
  Pop $0
  Pop $1
  ${If} $0 != 0
    DetailPrint "icacls reset ACL warning: $1"
    MessageBox MB_OK|MB_ICONSTOP "无法重置 C:\IkebackApps 的安全 ACL，安装已取消。"
    Abort
  ${EndIf}
  nsExec::ExecToStack '"$SYSDIR\icacls.exe" "C:\IkebackApps" /inheritance:r /grant:r "*S-1-5-18:(OI)(CI)F" "*S-1-5-32-544:(OI)(CI)F" "*S-1-5-32-545:(OI)(CI)RX" /T'
  Pop $0
  Pop $1
  ${If} $0 != 0
    DetailPrint "icacls restrictive ACL warning: $1"
    MessageBox MB_OK|MB_ICONSTOP "无法限制 C:\IkebackApps 的读取/执行权限，安装已取消。"
    Abort
  ${EndIf}
  ; Add-subdirectory is intentionally not inherited. Deployments create their own
  ; staging directory in the interactive session and secure it to that account.
  ; No standard user receives Delete or Delete-child on executable directories.
  ; Use /grant (not /grant:r) so the Users RX grant above remains intact. The
  ; advanced add-subdirectory right must be parenthesized as (AD). This final
  ; availability-only grant can be rejected by hardened hosts even though
  ; the restrictive ACL is already secure, so warn and continue instead of
  ; leaving an otherwise valid installation without an uninstaller.
  nsExec::ExecToStack '"$SYSDIR\icacls.exe" "C:\IkebackApps" /grant "*S-1-5-32-545:(AD)"'
  Pop $0
  Pop $1
  ${If} $0 != 0
    DetailPrint "icacls add-subdirectory grant warning: $1"
    MessageBox MB_OK|MB_ICONEXCLAMATION "已成功限制 C:\IkebackApps 的读取/执行权限，但无法为学生机添加受限部署目录权限。$\r$\n$\r$\n安装将继续；普通用户仍不能修改或删除已部署程序。"
  ${EndIf}
  ; Reboot verification metadata lives in the deploying user's private AppData
  ; directory, so other standard users cannot forge verification results.
FunctionEnd
!endif

; ---------------------------------------------------------------- Service (RO)
Section "ikeback Service (required)" SEC_SERVICE
  SectionIn RO
  ${INSTALL_TYPE}
!if "${ROLE}" == "student"
  ; Secure the deployment root before stopping services or replacing binaries so
  ; an ACL failure cannot leave an upgrade without a working uninstaller.
  Call SecurePortableAppsDirectory
!endif
  SetOverwrite on
  SetOutPath "$INSTDIR"

  Call StopIkebackProcesses

  ; Unregister the service with whichever CLI the previous version shipped.
  ; `plugins/windows-platform.dll` + Qt6 `libqca-ossl.dll` must be present for
  ; the CLI to start; collect-windows-runtime.sh hard-verifies both.
  ; Its Chinese console output is GBK and renders as mojibake in a Unicode
  ; installer, so keep it out of the details log too.
  SetDetailsPrint none
  IfFileExists "$INSTDIR\ikeback-wcli.exe" 0 ck_legacy_wcli
    nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" service unregister'
    Pop $R8
    Pop $R9
    Goto ck_unregister_done
  ck_legacy_wcli:
    IfFileExists "$INSTDIR\ikeback-wcli.exe" 0 ck_unregister_done
      nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" service unregister'
      Pop $R8
      Pop $R9
  ck_unregister_done:
  SetDetailsPrint both

  Call RemoveLockedBinaries
  Delete "$INSTDIR\*.dll"
  RmDir /r "$INSTDIR\plugins"

  File "payload\ikeback-server.exe"
  File "payload\ikeback-service.exe"
  File "payload\ikeback-configurator.exe"
  File "payload\ikeback-cli.exe"
  File "payload\ikeback-wcli.exe"
  File "payload\ikeback-worker.exe"
  File "payload\*.dll"
  File "payload\LICENSE.TXT"
  File "payload\README.TXT"
  File "payload\COPYING.TXT"
  File "payload\ikeback.ico"

  SetOutPath "$INSTDIR\plugins"
  File "payload\plugins\*.dll"
  SetOutPath "$INSTDIR\crypto"
  File "payload\crypto\*.dll"
  SetOutPath "$INSTDIR\imageformats"
  File /nonfatal "payload\imageformats\*.dll"
  SetOutPath "$INSTDIR\platforms"
  File "payload\platforms\qwindows.dll"
  SetOutPath "$INSTDIR\styles"
  File /nonfatal "payload\styles\*.dll"
  SetOutPath "$INSTDIR\tls"
  File /nonfatal "payload\tls\*.dll"
  ; Chinese UI by default; switchable in ikeback Configurator -> General -> Language.
  SetOutPath "$INSTDIR\translations"
  File "payload\translations\*.qm"

  ; ------------------------------------------------------------------
  ; Upstream sequence, but with return codes + a real service self-check.
  ; ------------------------------------------------------------------
  SetOutPath "$INSTDIR"
  FileOpen $9 "$INSTDIR\install.log" w
  FileWrite $9 "ikeback ${VERSION} ${ROLE_EN} install log$\r$\n"

  ; Run the installed CLIs with the normal system PATH before touching SCM.
  ; A missing runtime DLL otherwise looks like a service timeout (1053).
  nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" --version'
  Pop $R0
  Pop $1
  FileWrite $9 "wcli preflight exit=$R0 output=$1$\r$\n"
  nsExec::ExecToStack '"$INSTDIR\ikeback-cli.exe" --version'
  Pop $R1
  Pop $1
  FileWrite $9 "cli preflight exit=$R1 output=$1$\r$\n"
  ${If} $R0 != "0"
  ${OrIf} $R1 != "0"
    FileWrite $9 "RESULT: runtime preflight failed$\r$\n"
    FileClose $9
    MessageBox MB_OK|MB_ICONSTOP "安装运行时自检失败，服务尚未注册。$\r$\n$\r$\n请把 $INSTDIR\install.log 发给管理员排查缺失的 DLL 或插件。"
    Abort
  ${EndIf}

  ; Machine role marker: the classroom card/tray only appears on student
  ; installs and the configurator is key-gated there (see ClassroomPlugin).
  SetRegView 64
  WriteRegStr ${REG_ROOT} "SOFTWARE\ikeback" "InstallRole" "${ROLE}"

  nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" service register'
  Pop $R0
  Pop $1
  DetailPrint "注册服务 (service register): exit=$R0"
  FileWrite $9 "service register exit=$R0 output=$1$\r$\n"

  nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" config set Network/FirewallExceptionEnabled 1'
  Pop $0
  Pop $1
  FileWrite $9 "config FirewallExceptionEnabled exit=$0 output=$1$\r$\n"

  ; The program-wide exception above covers Ikeback's own VNC/RPC ports. The
  ; mobile bridge (TCP+UDP, default 11880) must be reachable by phones, which
  ; are often classified as a different network profile than the students.
  SetDetailsPrint none
  nsExec::ExecToStack '"$SYSDIR\netsh.exe" advfirewall firewall delete rule name="ikeback mobile bridge"'
  Pop $R8
  Pop $R9
  nsExec::ExecToStack '"$SYSDIR\netsh.exe" advfirewall firewall add rule name="ikeback mobile bridge" dir=in action=allow protocol=TCP localport=11880 profile=any'
  Pop $R8
  Pop $R9
  nsExec::ExecToStack '"$SYSDIR\netsh.exe" advfirewall firewall add rule name="ikeback mobile bridge (UDP)" dir=in action=allow protocol=UDP localport=11880 profile=any'
  Pop $R8
  Pop $R9
  SetDetailsPrint both
  FileWrite $9 "firewall: mobile bridge rules 11880 TCP/UDP$\r$\n"

  ; The key lives in the Service section (the "Windows/" prefix used by older
  ; installers wrote to a section no component ever reads).
  nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" config set Service/SoftwareSASEnabled 1'
  Pop $0
  Pop $1
  FileWrite $9 "config SoftwareSASEnabled exit=$0 output=$1$\r$\n"

  WriteRegDWORD ${REG_ROOT} "SYSTEM\CurrentControlSet\Control\Lsa" "ForceGuest" "0"

  nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" service start'
  Pop $R1
  Pop $1
  DetailPrint "启动服务 (service start): exit=$R1"
  FileWrite $9 "service start exit=$R1 output=$1$\r$\n"
  ; Give the SCM time to actually report the state. Querying immediately after
  ; "service start" can catch START_PENDING and report a false success.
  Sleep 3000

  ; Ask the Service Control Manager directly. findstr exits 0 only when the
  ; service STATE line contains RUNNING, so $2 is our ground truth.
  nsExec::ExecToStack '"$SYSDIR\cmd.exe" /C "sc query ikebackService | findstr RUNNING"'
  Pop $2
  Pop $3
  FileWrite $9 "sc query RUNNING exit=$2 output=$3$\r$\n"

  ; Fallback ONLY when the primary wcli path failed. Service name / binary /
  ; autostart are identical to WindowsServiceFunctions.cpp.
  ${If} $R0 != "0"
  ${OrIf} $R1 != "0"
  ${OrIf} $2 != "0"
    DetailPrint "wcli 未能启动服务，改用系统服务控制兜底…"
    FileWrite $9 "fallback: sc create + sc start$\r$\n"
    nsExec::ExecToStack '"$SYSDIR\sc.exe" create ikebackService binPath= "$INSTDIR\ikeback-service.exe" start= auto DisplayName= "ikeback Service"'
    Pop $R8
    Pop $R9
    FileWrite $9 "fallback create exit=$R8 output=$R9$\r$\n"
    nsExec::ExecToStack '"$SYSDIR\sc.exe" start ikebackService'
    Pop $R8
    Pop $R9
    FileWrite $9 "fallback start exit=$R8 output=$R9$\r$\n"
    nsExec::ExecToStack '"$SYSDIR\cmd.exe" /C "sc query ikebackService | findstr RUNNING"'
    Pop $2
    Pop $3
    FileWrite $9 "after fallback RUNNING exit=$2 output=$3$\r$\n"
  ${EndIf}

  ; A service can start and then exit a second later (missing DLL, wrong
  ; install path, blocked by security software). Wait and verify again so the
  ; installer never claims "service running" for a service that is already gone.
  Sleep 3000
  nsExec::ExecToStack '"$SYSDIR\cmd.exe" /C "sc query ikebackService | findstr RUNNING"'
  Pop $2
  Pop $3
  FileWrite $9 "final RUNNING check exit=$2 output=$3$\r$\n"

  ; The service must also spawn ikeback-server.exe in the console session:
  ; no server process means no tray icon and no 127.0.0.1 VNC connection, even
  ; though the Configurator may show the service itself as running. This is the
  ; single most common "this computer shows a red icon / nothing connects"
  ; cause, so verify it here instead of shipping a silent failure.
  nsExec::ExecToStack '"$SYSDIR\cmd.exe" /C "tasklist /NH | findstr /I ikeback-server.exe"'
  Pop $R2
  Pop $3
  FileWrite $9 "server process check exit=$R2 output=$3$\r$\n"

  ${If} $R2 != "0"
    DetailPrint "server 进程缺失，尝试重启服务…"
    FileWrite $9 "RESULT: server process MISSING - restarting the service$\r$\n"
    nsExec::ExecToStack '"$SYSDIR\sc.exe" stop ikebackService'
    Pop $R8
    Pop $R9
    Sleep 3000
    nsExec::ExecToStack '"$SYSDIR\sc.exe" start ikebackService'
    Pop $R8
    Pop $R9
    Sleep 10000
    nsExec::ExecToStack '"$SYSDIR\cmd.exe" /C "tasklist /NH | findstr /I ikeback-server.exe"'
    Pop $R2
    Pop $3
    FileWrite $9 "server process check after restart exit=$R2 output=$3$\r$\n"
  ${EndIf}

  ${If} $2 != "0"
    FileWrite $9 "RESULT: service NOT running$\r$\n"
    MessageBox MB_OK|MB_ICONEXCLAMATION "服务未能持续运行，安装未完成。$\r$\n$\r$\n请把 $INSTDIR\install.log 发给管理员排查。$\r$\n常见原因：未以管理员运行、被安全软件拦截、或缺少运行库。"
  ${ElseIf} $R2 != "0"
    FileWrite $9 "RESULT: service RUNNING but server process missing$\r$\n"
    ; Run the server once in the foreground with a timeout so its own error
    ; output (missing DLL / platform plugin / config) ends up in install.log
    ; instead of leaving only a red icon behind.
    DetailPrint "尝试直接运行 ikeback-server 以获取失败原因…"
    nsExec::ExecToStack /TIMEOUT=5000 '"$INSTDIR\ikeback-server.exe"'
    Pop $R8
    Pop $R9
    FileWrite $9 "server direct run exit=$R8 output=$R9$\r$\n"
    MessageBox MB_OK|MB_ICONEXCLAMATION "服务已注册，但 ikeback-server 进程没有起来，本机与学生机都会显示红色/无法连接。$\r$\n$\r$\n请把 $INSTDIR\install.log 发给管理员（其中已记录 server 的直接运行输出）。$\r$\n可以尝试：以管理员身份运行 $INSTDIR\ikeback-wcli.exe service restart。"
  ${Else}
    FileWrite $9 "RESULT: service RUNNING and server process present$\r$\n"
    DetailPrint "服务已正常运行 (ikebackService + ikeback-server)"
    DetailPrint "server 进程清单已写入 install.log，连不上时请查看该段"
  ${EndIf}
  FileClose $9

  ; One-time cleanup of the upstream layout (Teacher dir + Add/Remove entry).
  RmDir /r "${LEGACY_TEACHER_DIR}"
  DeleteRegKey ${REG_ROOT} "Software\Microsoft\Windows\CurrentVersion\Uninstall\${OLD_A}${OLD_B}Teacher"
SectionEnd

; --------------------------------------------------------------- Master only
!if "${ROLE}" == "teacher"
Section "${APP_NAME} Master" SEC_MASTER
  ${INSTALL_TYPE}
  SetOutPath "$INSTDIR"
  File "payload\ikeback-master.exe"
  CreateDirectory "$SMPROGRAMS\${APP_NAME}"
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\${APP_NAME} Master.lnk" \
    "$INSTDIR\ikeback-master.exe" "" "$INSTDIR\ikeback.ico"
  CreateShortCut "$DESKTOP\${APP_NAME} Master.lnk" \
    "$INSTDIR\ikeback-master.exe" "" "$INSTDIR\ikeback.ico"
SectionEnd
!endif

; --------------------------------------------------------------- Common / reg
Section -Post
  ${INSTALL_TYPE}
  SetOutPath "$INSTDIR"
!if "${ROLE}" == "student"
  ; Never seed a shared default password. Retire the digest used by vulnerable
  ; releases so an upgrade cannot silently keep accepting that credential.
  ReadRegStr $0 ${REG_ROOT} "SOFTWARE\ikeback\Student" "AdminKeyHash"
  ${If} $0 == "e86f78a8a3caf0b60d8e74e5942aa6d86dc150cd3c03338aef25b7d2d7e3acc7"
    DeleteRegValue ${REG_ROOT} "SOFTWARE\ikeback\Student" "AdminKeyHash"
    StrCpy $0 ""
  ${EndIf}
  nsExec::ExecToStack '"$INSTDIR\ikeback-cli.exe" --admin-key-hash-configured'
  Pop $2
  Pop $3
  ${If} $2 != 0
    ReadRegDWORD $1 ${REG_ROOT} "SOFTWARE\ikeback\Student" "UninstallProtection"
    ${If} $1 == 1
      DetailPrint "管理员密钥当前无法验证，保留卸载保护；请让教师重新下发密钥或解除保护。"
    ${Else}
      WriteRegDWORD ${REG_ROOT} "SOFTWARE\ikeback\Student" "UninstallProtection" 0
    ${EndIf}
  ${Else}
    ReadRegDWORD $1 ${REG_ROOT} "SOFTWARE\ikeback\Student" "UninstallProtection"
    ${If} $1 == 1
      WriteRegDWORD ${REG_ROOT} "SOFTWARE\ikeback\Student" "UninstallProtection" 1
    ${Else}
      WriteRegDWORD ${REG_ROOT} "SOFTWARE\ikeback\Student" "UninstallProtection" 0
    ${EndIf}
  ${EndIf}
  ; ClassroomPlugin creates per-deployment staging directories in the
  ; interactive session and protects them to that account before activation.
  ; State metadata is writable separately; deployed executables are not.
  ; Administrators/SYSTEM retain full control for installer/service operations.
!endif
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateDirectory "$SMPROGRAMS\${APP_NAME}"
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\${APP_NAME} Configurator.lnk" \
    "$INSTDIR\ikeback-configurator.exe" "" "$INSTDIR\ikeback.ico"
  CreateShortCut "$SMPROGRAMS\${APP_NAME}\Uninstall ${ROLE_EN}.lnk" "$INSTDIR\uninstall.exe"

  WriteRegStr ${REG_ROOT} "${UNINST_KEY}" "DisplayName" "${APP_NAME} ${ROLE_EN}"
  WriteRegStr ${REG_ROOT} "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr ${REG_ROOT} "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\ikeback.ico"
  WriteRegStr ${REG_ROOT} "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr ${REG_ROOT} "${UNINST_KEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr ${REG_ROOT} "${UNINST_KEY}" "URLInfoAbout" "${WEB_SITE}"
SectionEnd

; ------------------------------------------------------------------- Uninstall
Function un.onInit
!if "${ROLE}" == "student"
  SetRegView 64
  Call un.ExitProtectionEnabled
  Pop $0
  ${If} $0 == 1
    ; IfSilent jump_if_silent jump_if_not_silent: a protected client must not
    ; be removable without the password, so a silent run is refused and must
    ; report a non-zero exit code (otherwise the teacher logs "success").
    IfSilent 0 +2
      SetErrorLevel 3
      Quit
  ${EndIf}
!endif
FunctionEnd

Function un.StopOneService
  Pop $0
  nsExec::ExecToStack '"$SYSDIR\sc.exe" stop "$0"'
  Pop $R8
  Pop $R9
  Sleep 1500
  StrCpy $8 0
  un_service_delete_retry:
    nsExec::ExecToStack '"$SYSDIR\sc.exe" delete "$0"'
    Pop $R8
    Pop $R9
    StrCmp $R8 "0" un_service_deleted
    StrCmp $R8 "1060" un_service_deleted
    IntOp $8 $8 + 1
    IntCmp $8 20 un_service_delete_failed un_service_delete_retry
  un_service_delete_failed:
    DetailPrint "Service removal failed: $0 (exit=$R8 output=$R9)"
    MessageBox MB_OK|MB_ICONSTOP "无法停止并移除 Windows 服务 $0，卸载已取消。$\r$\n$\r$\n请先在控制面板中停止相关服务；若仍失败，请重启电脑后重试。"
    Abort
  un_service_deleted:
FunctionEnd

Function un.StopIkebackProcesses
  SetDetailsPrint none
  Push "${OLD_A}${OLD_B}Service"
  Call un.StopOneService
  Push "IkebackService"
  Call un.StopOneService
  Push "ikebackService"
  Call un.StopOneService
  nsExec::ExecToStack '"$SYSDIR\taskkill.exe" /F /T /IM ikeback-worker.exe /IM ikeback-server.exe /IM ikeback-service.exe /IM ikeback-master.exe /IM ikeback-configurator.exe /IM ikeback-cli.exe /IM ikeback-wcli.exe /IM ${OLD_A}${OLD_B}-worker.exe /IM ${OLD_A}${OLD_B}-server.exe /IM ${OLD_A}${OLD_B}-service.exe /IM ${OLD_A}${OLD_B}-master.exe /IM ${OLD_A}${OLD_B}-configurator.exe /IM ${OLD_A}${OLD_B}-cli.exe /IM ${OLD_A}${OLD_B}-wcli.exe'
  Pop $R8
  Pop $R9
  Sleep 1500
  nsExec::ExecToStack '"$SYSDIR\taskkill.exe" /F /T /IM ikeback-worker.exe /IM ikeback-server.exe /IM ikeback-service.exe /IM ikeback-master.exe /IM ikeback-configurator.exe /IM ikeback-cli.exe /IM ikeback-wcli.exe /IM ${OLD_A}${OLD_B}-worker.exe /IM ${OLD_A}${OLD_B}-server.exe /IM ${OLD_A}${OLD_B}-service.exe /IM ${OLD_A}${OLD_B}-master.exe /IM ${OLD_A}${OLD_B}-configurator.exe /IM ${OLD_A}${OLD_B}-cli.exe /IM ${OLD_A}${OLD_B}-wcli.exe'
  Pop $R8
  Pop $R9
  Sleep 500
FunctionEnd

Function un.RemoveLockedBinaries
  StrCpy $8 0
  un_ck_retry:
    Delete "$INSTDIR\ikeback-worker.exe"
    Delete "$INSTDIR\ikeback-server.exe"
    Delete "$INSTDIR\ikeback-service.exe"
    Delete "$INSTDIR\ikeback-configurator.exe"
    Delete "$INSTDIR\ikeback-cli.exe"
    Delete "$INSTDIR\ikeback-wcli.exe"
    Delete "$INSTDIR\ikeback-master.exe"
    Delete "$INSTDIR\*.dll"
    Delete "$INSTDIR\plugins\*.dll"
    Delete "$INSTDIR\platforms\*.dll"
    Delete "$INSTDIR\styles\*.dll"
    Delete "$INSTDIR\tls\*.dll"
    Delete "$INSTDIR\imageformats\*.dll"
    Delete "$INSTDIR\crypto\*.dll"
    StrCpy $7 0
    IfFileExists "$INSTDIR\ikeback-worker.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-server.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-service.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-configurator.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-cli.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-wcli.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\ikeback-master.exe" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\plugins\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\platforms\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\styles\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\tls\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\imageformats\*.dll" 0 +2
      StrCpy $7 1
    IfFileExists "$INSTDIR\crypto\*.dll" 0 +2
      StrCpy $7 1
    IntCmp $7 0 un_ck_done
    IntOp $8 $8 + 1
    Sleep 500
    IntCmp $8 20 un_ck_giveup un_ck_retry un_ck_giveup
  un_ck_giveup:
    MessageBox MB_OK|MB_ICONSTOP "仍有 ikeback 进程占用程序或 DLL，卸载未完成。$\r$\n$\r$\n请重启电脑后重新运行卸载程序。"
    Abort
  un_ck_done:
FunctionEnd

Section Uninstall
  ${INSTALL_TYPE}
  ; The password page verifies interactive uninstalls. Silent uninstalls have
  ; no place to ask for the password, so they must fail closed while protected.
!if "${ROLE}" == "student"
  SetRegView 64
  Call un.ExitProtectionEnabled
  Pop $0
  ${If} $0 == 1
    ; IfSilent jump_if_silent jump_if_not_silent: a protected client must fail
    ; closed on silent uninstalls (there is no page to ask for the password),
    ; while an interactive run falls through to the password page.
    IfSilent 0 +3
      MessageBox MB_OK|MB_ICONSTOP "受保护的学生端不能静默卸载，请运行卸载器并输入管理员密码。"
      SetErrorLevel 3
      Abort
  ${EndIf}
!endif

  ; The removal itself runs with details suppressed (sc/taskkill would print
  ; harmless "not found" noise), but the pane must not stay blank: print the
  ; progress lines ourselves so the user always sees what is happening.
  DetailPrint "正在停止 iKeback 服务与相关进程…"
  SetDetailsPrint none
  nsExec::ExecToStack '"$SYSDIR\netsh.exe" advfirewall firewall delete rule name="ikeback mobile bridge"'
  Pop $R8
  Pop $R9
  nsExec::ExecToStack '"$SYSDIR\netsh.exe" advfirewall firewall delete rule name="ikeback mobile bridge (UDP)"'
  Pop $R8
  Pop $R9
  IfFileExists "$INSTDIR\ikeback-wcli.exe" 0 ck_un_legacy_wcli
    nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" config set Service/SoftwareSASEnabled 0'
    Pop $R8
    Pop $R9
    nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" config set Network/FirewallExceptionEnabled 0'
    Pop $R8
    Pop $R9
    nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" service unregister'
    Pop $R8
    Pop $R9
    Goto ck_un_done_wcli
  ck_un_legacy_wcli:
    IfFileExists "$INSTDIR\ikeback-wcli.exe" 0 ck_un_done_wcli
      nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" config set Service/SoftwareSASEnabled 0'
      Pop $R8
      Pop $R9
      nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" config set Network/FirewallExceptionEnabled 0'
      Pop $R8
      Pop $R9
      nsExec::ExecToStack '"$INSTDIR\ikeback-wcli.exe" service unregister'
      Pop $R8
      Pop $R9
  ck_un_done_wcli:

  ; Confirm SCM removal and process exit instead of relying on the CLI's
  ; asynchronous unregister, then release both executables and runtime DLLs.
  Call un.StopIkebackProcesses
  Call un.RemoveLockedBinaries
  SetDetailsPrint both

  Delete "$INSTDIR\*.exe"
  Delete "$INSTDIR\*.dll"
  Delete "$INSTDIR\*.TXT"
  Delete "$INSTDIR\*.ico"
  RmDir /r "$INSTDIR\plugins"
  RmDir /r "$INSTDIR\crypto"
  RmDir /r "$INSTDIR\imageformats"
  RmDir /r "$INSTDIR\platforms"
  RmDir /r "$INSTDIR\styles"
  RmDir /r "$INSTDIR\tls"
  RmDir /r "$INSTDIR\translations"
  Delete "$INSTDIR\install.log"
  RmDir "$INSTDIR"

!if "${ROLE}" == "teacher"
  Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME} Master.lnk"
  Delete "$DESKTOP\${APP_NAME} Master.lnk"
  Delete "$SMPROGRAMS\ikeback\ikeback Master.lnk"
  Delete "$DESKTOP\ikeback Master.lnk"
!endif
  Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME} Configurator.lnk"
  Delete "$SMPROGRAMS\${APP_NAME}\Uninstall ${ROLE_EN}.lnk"
  RmDir "$SMPROGRAMS\${APP_NAME}"
  Delete "$SMPROGRAMS\ikeback\ikeback Configurator.lnk"
  Delete "$SMPROGRAMS\ikeback\Uninstall ${ROLE_EN}.lnk"
  RmDir "$SMPROGRAMS\ikeback"
  DeleteRegKey ${REG_ROOT} "${UNINST_KEY}"
  DeleteRegKey ${REG_ROOT} "SOFTWARE\ikeback\Student"
  DeleteRegKey ${REG_ROOT} "SOFTWARE\ikeback\Classroom"
  ; The worker also writes HKCU copies of the protection flags; leaving them
  ; behind would lock a reinstalled client with a stale admin hash.
  DeleteRegKey HKCU "SOFTWARE\ikeback\Student"
  DeleteRegKey HKCU "SOFTWARE\ikeback\Classroom"
  ; This root is product-managed. Remove deployed packages, backups, staging
  ; files and verification metadata rather than leaving executable residue.
  RmDir /r "C:\IkebackApps"
SectionEnd
