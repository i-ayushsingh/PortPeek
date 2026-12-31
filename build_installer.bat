@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"
set "OUT_DIR=out\installer"
set "BUILD_EXE=out\batch\PortPeek.exe"
set "OUT_NAME=PortPeek-Setup-v0.3.0.exe"

if not "%~1"=="" set "BUILD_EXE=%~1"
if not "%~2"=="" set "OUT_DIR=%~2"
if not "%~3"=="" set "OUT_NAME=%~3"

echo ============================================================
echo  Building PortPeek NSIS Installer
echo ============================================================

if not exist "%BUILD_EXE%" (
    echo [!] Missing isolated build output: %BUILD_EXE%
    echo [!] Run build.bat first. The installer does not package stale root EXEs.
    exit /b 1
)

set "MAKENSIS="

if exist "C:\Program Files (x86)\NSIS\makensis.exe" (
    set "MAKENSIS=C:\Program Files (x86)\NSIS\makensis.exe"
) else if exist "C:\Program Files\NSIS\makensis.exe" (
    set "MAKENSIS=C:\Program Files\NSIS\makensis.exe"
) else if exist "C:\ProgramData\chocolatey\bin\makensis.exe" (
    set "MAKENSIS=C:\ProgramData\chocolatey\bin\makensis.exe"
) else (
    where makensis.exe >nul 2>&1
    if %ERRORLEVEL% EQU 0 (
        for /f "delims=" %%I in ('where makensis.exe') do (
            if not defined MAKENSIS set "MAKENSIS=%%I"
        )
    )
)

if not defined MAKENSIS (
    echo [!] NSIS compiler makensis.exe was not found on this system.
    echo [!] Please install NSIS from https://nsis.sourceforge.io
    exit /b 1
)

if not exist "%OUT_DIR%" (
    mkdir "%OUT_DIR%"
    if !ERRORLEVEL! NEQ 0 (
        echo [!] Could not create installer output directory: %OUT_DIR%
        exit /b 1
    )
)

echo [*] Using NSIS compiler: "%MAKENSIS%"
echo [*] Packaging binary:    "%BUILD_EXE%"
echo [*] Output installer:    "%OUT_DIR%\%OUT_NAME%"
"%MAKENSIS%" /V3 /DPORTPEEK_BUILD_EXE="%BUILD_EXE%" /DPORTPEEK_OUT_FILE="%OUT_DIR%\%OUT_NAME%" "installer.nsi"

if %ERRORLEVEL% EQU 0 (
    echo.
    echo ============================================================
    echo  [OK] Installer Build Succeeded: %OUT_DIR%\%OUT_NAME%
    echo ============================================================
) else (
    echo [!] NSIS compilation failed with error code %ERRORLEVEL%.
    exit /b %ERRORLEVEL%
)

endlocal
