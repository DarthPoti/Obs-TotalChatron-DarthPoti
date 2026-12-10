@echo off
rem TotalChatron by DarthPoti - parte Qt para Windows (totalchatron-ui.dll):
rem dibujo de las tarjetas del chat (y mas adelante panel, guia y menu).
rem Copyright (C) 2026 DarthPoti
rem SPDX-License-Identifier: GPL-3.0-or-later
rem
rem Se compila con MSVC porque el Qt que trae OBS para Windows esta hecho con
rem MSVC. El resto del plugin se compila con MinGW (build-windows.sh) y solo
rem habla con esta DLL en C (raster-api.h).
rem Uso (Visual Studio 2022): set QT_DIR=ruta\qt6 & scripts\build-ui-windows.cmd
setlocal
if "%QT_DIR%"=="" (echo Indica QT_DIR ^(Qt6 de obs-deps^) & exit /b 1)
set ROOT=%~dp0..
set OUT=%ROOT%\build\ui-windows
if not exist "%OUT%" mkdir "%OUT%"

where cl >nul 2>nul
if errorlevel 1 (
  for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VSDIR=%%i
)
if not "%VSDIR%"=="" call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul

cl /nologo /std:c++17 /O2 /MD /EHsc /W3 /utf-8 /permissive- /Zc:__cplusplus /DNDEBUG ^
  /DCT_GUIDE_DLL /DQT_NO_DEBUG /DUNICODE /D_UNICODE ^
  /I"%QT_DIR%\include" /I"%QT_DIR%\include\QtCore" /I"%QT_DIR%\include\QtGui" /I"%QT_DIR%\include\QtWidgets" ^
  "%ROOT%\src\raster-qt.cpp" "%ROOT%\src\guide-qt.cpp" "%ROOT%\src\panel-qt.cpp" /LD /Fo"%OUT%\\" /Fe"%OUT%\totalchatron-ui.dll" ^
  /link /NOLOGO "%QT_DIR%\lib\Qt6Widgets.lib" "%QT_DIR%\lib\Qt6Gui.lib" "%QT_DIR%\lib\Qt6Core.lib"
if errorlevel 1 exit /b 1
dumpbin /exports "%OUT%\totalchatron-ui.dll" | findstr tc_raster_card || exit /b 1
dumpbin /exports "%OUT%\totalchatron-ui.dll" | findstr tc_panel_show || exit /b 1
dumpbin /dependents "%OUT%\totalchatron-ui.dll"
echo Listo: %OUT%\totalchatron-ui.dll
