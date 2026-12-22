; CodePoti · instalador común de la gama Tron (NSIS) · V1.1
; by DarthPoti · Copyright (C) 2026 DarthPoti
; SPDX-License-Identifier: GPL-3.0-or-later
;
; Dónde busca plugins cada OBS en Windows (comprobado en el código de OBS 30.2.3, 32.0.0 y 33.0.0):
;   OBS 30-32: C:\ProgramData\obs-studio\plugins\<id>\bin\64bit\<id>.dll  (+ data\)
;              y Program Files\obs-studio\obs-plugins\64bit (+ data\obs-plugins\<id>)
;   OBS 33+  : C:\ProgramData\obs-studio\plugins\<id>\<id>.dll  (+ data\)   <- ruta NUEVA, la única en OBS 34
;              las de arriba siguen cargando como «Legacy» y OBS se las SALTA si el plugin ya cargó de la nueva
;   Portátil : OBS 33+ <OBS>\plugins\<id>\<id>.dll ; OBS 30-32 solo <OBS>\obs-plugins\64bit
;
; Qué hace este instalador:
;   - Copia SIEMPRE en la ruta nueva (sirve para OBS 33, 34 y siguientes).
;   - Si el OBS instalado es 30-32 (o no se sabe), copia además el módulo en bin\64bit (los datos se comparten),
;     para que funcione ya y siga funcionando cuando actualice OBS. En OBS 33+ nunca carga dos veces.
;   - Con OBS 33 o más, quita la copia bin\64bit que ya no hace falta.
;   - Quita la copia antigua de Program Files (obs-plugins\64bit + data\obs-plugins\<id>) y su entrada
;     antigua de «Programas» (los instaladores viejos la dejaban en la vista de 32 bits).
;   - Cada plugin lleva su propia libvosk.dll en su carpeta (todas la misma versión: 0.3.45).
;
; Cada plugin define ANTES de incluir este archivo:
;   !define CP_ID      "censortron"          ; nombre de la DLL y de la carpeta
;   !define CP_NOMBRE  "Censortron"          ; nombre visible
;   !define CP_FRASE   "el plugin de OBS que censura palabras en directo"
;   !define CP_VOSK                          ; (opcional) si lleva libvosk.dll
;   !define CP_TERCEROS                      ; (opcional) si lleva TERCEROS.md
;   !macro CP_ARCHIVOS_EXTRA ... !macroend   ; (opcional) archivos sueltos más junto a la DLL (p. ej. tiktron-render.exe)
;   !macro CP_BORRAR_ANTIGUOS_EXTRA ... !macroend ; (opcional) borrar esos sueltos de la carpeta antigua ($R0 = raíz)
; y se compila igual que hasta ahora:
;   makensis -DVERSION=x.y.z -DPKG=<paquete> -DOUTFILE=<exe> <id>.nsi
; El paquete (PKG) NO cambia: obs-plugins\64bit\* + data\obs-plugins\<id>\ + LICENSE.

Unicode true
!include "MUI2.nsh"
!include "LogicLib.nsh"
!include "nsDialogs.nsh"
!include "StrFunc.nsh"
!include "FileFunc.nsh"
!include "x64.nsh"
${StrLoc}
${UnStrLoc}

!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef VIVERSION
  !define VIVERSION "${VERSION}"
!endif
!ifndef CP_ICONO
  !define CP_ICONO "${__FILEDIR__}\${CP_ID}.ico"
!endif
!define CP_UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${CP_NOMBRE}"
!define CP_DESINST "desinstalar-${CP_ID}.exe"
!define CP_INI "codepoti-instalacion.ini"

Name "${CP_NOMBRE} by DarthPoti ${VERSION}"
OutFile "${OUTFILE}"
RequestExecutionLevel admin
; la carpeta real (C:\ProgramData\...) se pone en .onInit, tras SetShellVarContext all
InstallDir "$PROGRAMFILES64\obs-studio"
BrandingText "${CP_NOMBRE} by DarthPoti"
SetCompressor /SOLID lzma

VIProductVersion "${VIVERSION}.0"
VIAddVersionKey "ProductName" "${CP_NOMBRE}"
VIAddVersionKey "CompanyName" "DarthPoti"
VIAddVersionKey "LegalCopyright" "Copyright (C) 2026 DarthPoti - GPL-3.0-or-later"
VIAddVersionKey "FileDescription" "Instalador de ${CP_NOMBRE} by DarthPoti"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"

Var Portatil        ; 0 = OBS normal, 1 = OBS portátil
Var CarpetaOBS      ; carpeta raíz de OBS (la que tiene bin, data...)
Var OBSMayor        ; versión mayor de OBS (0 = no se sabe)
Var RadioNormal
Var RadioPortatil

!define MUI_ABORTWARNING
!define MUI_ICON "${CP_ICONO}"
!define MUI_UNICON "${CP_ICONO}"
!define MUI_WELCOMEFINISHPAGE_BITMAP "${__FILEDIR__}\instalador-bienvenida.bmp"
!define MUI_UNWELCOMEFINISHPAGE_BITMAP "${__FILEDIR__}\instalador-bienvenida.bmp"
!define MUI_HEADERIMAGE
!define MUI_HEADERIMAGE_RIGHT
!define MUI_HEADERIMAGE_BITMAP "${__FILEDIR__}\instalador-cabecera.bmp"
!define MUI_HEADERIMAGE_UNBITMAP "${__FILEDIR__}\instalador-cabecera.bmp"
!define MUI_WELCOMEPAGE_TITLE "${CP_NOMBRE} by DarthPoti ${VERSION}"
!define MUI_WELCOMEPAGE_TEXT "Este asistente instalará ${CP_NOMBRE}, ${CP_FRASE}.$\r$\n$\r$\nSirve para OBS Studio 30 o más nuevo, también para OBS 34.$\r$\n$\r$\nSi OBS está abierto, te pedirá que lo cierres antes de copiar los archivos."
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_TEXT "Abrir OBS Studio"
!define MUI_FINISHPAGE_RUN_FUNCTION CP_AbrirOBS

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${PKG}\LICENSE"
Page custom CP_PaginaTipo CP_PaginaTipoSalir
!define MUI_PAGE_CUSTOMFUNCTION_PRE CP_DirPre
!define MUI_DIRECTORYPAGE_TEXT_TOP "Elige la carpeta de tu OBS portátil (la que contiene bin, data y config)."
!define MUI_DIRECTORYPAGE_VARIABLE $CarpetaOBS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "Spanish"

; ---------- OBS abierto ----------
!macro CP_EsperarOBS
  esperar_obs:
    nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq obs64.exe" /NH'
    Pop $0
    Pop $1
    ${StrLoc} $2 $1 "obs64.exe" ">"
    ${If} $2 != ""
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "OBS Studio está abierto.$\r$\n$\r$\nCiérralo y pulsa Reintentar para continuar." /SD IDCANCEL IDRETRY esperar_obs
      Abort
    ${EndIf}
!macroend
!macro CP_UnEsperarOBS
  un_esperar_obs:
    nsExec::ExecToStack 'tasklist /FI "IMAGENAME eq obs64.exe" /NH'
    Pop $0
    Pop $1
    ${UnStrLoc} $2 $1 "obs64.exe" ">"
    ${If} $2 != ""
      MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "OBS Studio está abierto.$\r$\n$\r$\nCiérralo y pulsa Reintentar para continuar." /SD IDCANCEL IDRETRY un_esperar_obs
      Abort
    ${EndIf}
!macroend

; ---------- dónde está OBS y qué versión tiene ----------
Function CP_BuscarOBS
  ${If} $Portatil == 1
    Return
  ${EndIf}
  SetRegView 64
  ReadRegStr $0 HKLM "SOFTWARE\OBS Studio" ""
  ${If} $0 == ""
    SetRegView 32
    ReadRegStr $0 HKLM "SOFTWARE\OBS Studio" ""
    SetRegView 64
  ${EndIf}
  ${If} $0 != ""
  ${AndIf} ${FileExists} "$0\bin\64bit\obs64.exe"
    StrCpy $CarpetaOBS $0
  ${Else}
    StrCpy $CarpetaOBS "$PROGRAMFILES64\obs-studio"
  ${EndIf}
FunctionEnd

Function CP_VersionOBS
  StrCpy $OBSMayor 0
  ClearErrors
  GetDLLVersion "$CarpetaOBS\bin\64bit\obs.dll" $0 $1
  ${If} ${Errors}
    ClearErrors
    GetDLLVersion "$CarpetaOBS\bin\64bit\obs64.exe" $0 $1
  ${EndIf}
  ${IfNot} ${Errors}
    IntOp $OBSMayor $0 >> 16
    IntOp $OBSMayor $OBSMayor & 0xFFFF
  ${EndIf}
  DetailPrint "OBS Studio encontrado en $CarpetaOBS (versión mayor: $OBSMayor; 0 = no se sabe)"
FunctionEnd

Function .onInit
  SetShellVarContext all
  SetRegView 64
  StrCpy $Portatil 0
  StrCpy $INSTDIR "$APPDATA\obs-studio\plugins\${CP_ID}"   ; $APPDATA = C:\ProgramData (contexto all)
  StrCpy $CarpetaOBS "$PROGRAMFILES64\obs-studio"
  ; instalación silenciosa en OBS portátil:  instalador.exe /S /PORTATIL=D:\OBS
  ClearErrors
  ${GetParameters} $0
  ${GetOptions} $0 "/PORTATIL=" $1
  ${IfNot} ${Errors}
    StrCpy $Portatil 1
    StrCpy $CarpetaOBS $1
  ${EndIf}
FunctionEnd

; ---------- página: ¿OBS normal o portátil? ----------
Function CP_PaginaTipo
  !insertmacro MUI_HEADER_TEXT "¿Dónde usas OBS Studio?" "Casi todo el mundo usa la opción recomendada."
  nsDialogs::Create 1018
  Pop $0
  ${NSD_CreateRadioButton} 0 10u 100% 12u "OBS Studio instalado normal (recomendado)"
  Pop $RadioNormal
  ${NSD_CreateLabel} 12u 24u 95% 20u "Se instala en C:\ProgramData\obs-studio\plugins\${CP_ID}, la carpeta de OBS 33, 34 y siguientes."
  Pop $0
  ${NSD_CreateRadioButton} 0 52u 100% 12u "OBS Studio portátil (en una carpeta o un USB)"
  Pop $RadioPortatil
  ${NSD_CreateLabel} 12u 66u 95% 20u "Se instala dentro de la carpeta de tu OBS portátil."
  Pop $0
  ${If} $Portatil == 1
    ${NSD_Check} $RadioPortatil
  ${Else}
    ${NSD_Check} $RadioNormal
  ${EndIf}
  nsDialogs::Show
FunctionEnd

Function CP_PaginaTipoSalir
  ${NSD_GetState} $RadioPortatil $0
  ${If} $0 == ${BST_CHECKED}
    StrCpy $Portatil 1
  ${Else}
    StrCpy $Portatil 0
  ${EndIf}
FunctionEnd

Function CP_DirPre
  ${If} $Portatil != 1
    Abort   ; OBS normal: no hace falta elegir carpeta
  ${EndIf}
FunctionEnd

Function .onVerifyInstDir
  ${If} $Portatil == 1
    IfFileExists "$CarpetaOBS\bin\64bit\obs64.exe" +2
      Abort
  ${EndIf}
FunctionEnd

Function CP_AbrirOBS
  ${If} ${FileExists} "$CarpetaOBS\bin\64bit\obs64.exe"
    SetOutPath "$CarpetaOBS\bin\64bit"
    ${If} $Portatil == 1
      Exec '"$CarpetaOBS\bin\64bit\obs64.exe" --portable'
    ${Else}
      Exec '"$CarpetaOBS\bin\64bit\obs64.exe"'
    ${EndIf}
  ${EndIf}
FunctionEnd

; ---------- copia antigua (estructura obs-plugins\64bit) ----------
; $R0 = carpeta raíz de OBS con la estructura antigua (bin, data, obs-plugins)
!macro CP_BorrarAntigua
  ${If} ${FileExists} "$R0\obs-plugins\64bit\${CP_ID}.dll"
  ${OrIf} ${FileExists} "$R0\data\obs-plugins\${CP_ID}\*.*"
    DetailPrint "Quitando la copia antigua de $R0"
    Delete "$R0\obs-plugins\64bit\${CP_ID}.dll"
    Delete "$R0\obs-plugins\64bit\${CP_ID}-guia.dll"
    !ifmacrodef CP_BORRAR_ANTIGUOS_EXTRA
      !insertmacro CP_BORRAR_ANTIGUOS_EXTRA
    !endif
    RMDir /r "$R0\data\obs-plugins\${CP_ID}"
    !ifdef CP_VOSK
      ; libvosk.dll antigua: compartida entre plugins de voz de la gama Tron;
      ; solo se borra si ya no queda ninguno en la carpeta antigua
      ${IfNot} ${FileExists} "$R0\obs-plugins\64bit\censortron.dll"
      ${AndIfNot} ${FileExists} "$R0\obs-plugins\64bit\clipatron.dll"
      ${AndIfNot} ${FileExists} "$R0\obs-plugins\64bit\tiktron.dll"
      ${AndIfNot} ${FileExists} "$R0\obs-plugins\64bit\welcometron.dll"
      ${AndIfNot} ${FileExists} "$R0\obs-plugins\64bit\ritmotron.dll"
        Delete "$R0\obs-plugins\64bit\libvosk.dll"
      ${EndIf}
    !endif
    ; las DLL de MinGW antiguas se dejan: pueden ser de otros plugins
  ${EndIf}
!macroend

; copia el módulo y sus DLL en la carpeta antigua de un OBS portátil 30-32 ($R0 = raíz)
!macro CP_CopiarAntigua
  SetOutPath "$R0\obs-plugins\64bit"
  File "${PKG}\obs-plugins\64bit\*.dll"
  !ifmacrodef CP_ARCHIVOS_EXTRA
    !insertmacro CP_ARCHIVOS_EXTRA
  !endif
  RMDir /r "$R0\data\obs-plugins\${CP_ID}"
  SetOutPath "$R0\data\obs-plugins\${CP_ID}"
  File /r "${PKG}\data\obs-plugins\${CP_ID}\*.*"
!macroend

; ---------- instalación ----------
Section "${CP_NOMBRE}" SecMain
  !insertmacro CP_EsperarOBS
  Call CP_BuscarOBS
  Call CP_VersionOBS
  ${If} $Portatil == 1
    StrCpy $INSTDIR "$CarpetaOBS\plugins\${CP_ID}"
  ${Else}
    StrCpy $INSTDIR "$APPDATA\obs-studio\plugins\${CP_ID}"
  ${EndIf}

  ; 1) quitar copias antiguas (si no, OBS 30-32 cargaría el plugin dos veces)
  ${If} $Portatil == 1
    ${If} $OBSMayor >= 33
      StrCpy $R0 $CarpetaOBS
      !insertmacro CP_BorrarAntigua
    ${EndIf}
  ${Else}
    StrCpy $R0 $CarpetaOBS
    !insertmacro CP_BorrarAntigua
    ${If} $CarpetaOBS != "$PROGRAMFILES64\obs-studio"
      StrCpy $R0 "$PROGRAMFILES64\obs-studio"
      !insertmacro CP_BorrarAntigua
    ${EndIf}
  ${EndIf}
  RMDir /r "$INSTDIR\bin"
  ; entrada vieja de «Programas» (instaladores anteriores, vista de 32 bits)
  SetRegView 32
  DeleteRegKey HKLM "${CP_UNINST_KEY}"
  SetRegView 64

  ; 2) ruta nueva: módulo y sus DLL juntos (OBS 33+ busca ahí las dependencias)
  SetOutPath "$INSTDIR"
  File "${PKG}\obs-plugins\64bit\*.dll"
  !ifmacrodef CP_ARCHIVOS_EXTRA
    !insertmacro CP_ARCHIVOS_EXTRA
  !endif
  File "${PKG}\LICENSE"
  !ifdef CP_TERCEROS
    File "${PKG}\TERCEROS.md"
  !endif
  SetOutPath "$INSTDIR\data"
  File /r "${PKG}\data\obs-plugins\${CP_ID}\*.*"

  ; 3) OBS 30-32 (o versión desconocida): además donde lo busca esa versión
  ${If} $OBSMayor < 33
    ${If} $Portatil == 1
      DetailPrint "OBS $OBSMayor portátil: copia también en obs-plugins\64bit"
      StrCpy $R0 $CarpetaOBS
      !insertmacro CP_CopiarAntigua
      WriteINIStr "$INSTDIR\${CP_INI}" "legado" "raiz" "$CarpetaOBS"
    ${Else}
      DetailPrint "OBS $OBSMayor: copia también en bin\64bit (OBS 33+ usará la nueva)"
      SetOutPath "$INSTDIR\bin\64bit"
      File "${PKG}\obs-plugins\64bit\*.dll"
      !ifmacrodef CP_ARCHIVOS_EXTRA
        !insertmacro CP_ARCHIVOS_EXTRA
      !endif
    ${EndIf}
  ${EndIf}
  WriteINIStr "$INSTDIR\${CP_INI}" "instalacion" "version" "${VERSION}"
  WriteINIStr "$INSTDIR\${CP_INI}" "instalacion" "obs_mayor" "$OBSMayor"
  WriteINIStr "$INSTDIR\${CP_INI}" "instalacion" "portatil" "$Portatil"

  WriteUninstaller "$INSTDIR\${CP_DESINST}"
  ${If} $Portatil != 1
    WriteRegStr HKLM "${CP_UNINST_KEY}" "DisplayName" "${CP_NOMBRE} by DarthPoti (plugin de OBS)"
    WriteRegStr HKLM "${CP_UNINST_KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKLM "${CP_UNINST_KEY}" "Publisher" "DarthPoti"
    WriteRegStr HKLM "${CP_UNINST_KEY}" "DisplayIcon" "$INSTDIR\${CP_DESINST}"
    WriteRegStr HKLM "${CP_UNINST_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKLM "${CP_UNINST_KEY}" "UninstallString" '"$INSTDIR\${CP_DESINST}"'
    WriteRegDWORD HKLM "${CP_UNINST_KEY}" "NoModify" 1
    WriteRegDWORD HKLM "${CP_UNINST_KEY}" "NoRepair" 1
  ${EndIf}
SectionEnd

; ---------- desinstalación ----------
Function un.onInit
  SetShellVarContext all
  SetRegView 64
FunctionEnd

Section "Uninstall"
  !insertmacro CP_UnEsperarOBS
  ; copia extra de un OBS portátil 30-32
  ReadINIStr $R0 "$INSTDIR\${CP_INI}" "legado" "raiz"
  ${If} $R0 != ""
    !insertmacro CP_BorrarAntigua
  ${EndIf}
  ; seguridad: solo se borra la carpeta si es de verdad la del plugin
  ${If} ${FileExists} "$INSTDIR\${CP_ID}.dll"
    RMDir /r "$INSTDIR"
  ${Else}
    Delete "$INSTDIR\${CP_DESINST}"
  ${EndIf}
  ; carpeta plugins de ProgramData: solo si queda vacía (RMDir sin /r no borra si hay algo)
  RMDir "$APPDATA\obs-studio\plugins"
  DeleteRegKey HKLM "${CP_UNINST_KEY}"
  ; tus ajustes (en %APPDATA%\obs-studio\plugin_config\${CP_ID}) no se borran
SectionEnd
