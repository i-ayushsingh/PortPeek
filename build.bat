@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"

echo ============================================================
echo  Building PortPeek (Release x64)
echo ============================================================

set "OUT_DIR=out\batch"
if not "%~1"=="" set "OUT_DIR=%~1"
set "OUT_NAME=PortPeek.exe"
if not "%~2"=="" set "OUT_NAME=%~2"
set "DEV_MODE=1"
if /I "%~3"=="production" set "DEV_MODE=0"

:: 1. Ensure MSVC environment is loaded
where cl >nul 2>&1
if %ERRORLEVEL% NEQ 0 (
    echo [*] Initializing Visual Studio build tools...
    if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
        call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
    ) else if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" (
        call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
    ) else if exist "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" (
        call "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
    ) else if exist "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat" (
        call "C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
    ) else (
        echo [!] Error: Visual Studio / MSVC build tools not found!
        exit /b 1
    )
)

:: 2. Ensure resources are generated
if not exist "res\appicon.ico" (
    echo [*] Generating icon resources...
    python generate_icons.py
    if !ERRORLEVEL! NEQ 0 (
        echo [!] Icon generation failed.
        exit /b !ERRORLEVEL!
    )
)

if not exist "%OUT_DIR%" (
    mkdir "%OUT_DIR%"
    if !ERRORLEVEL! NEQ 0 (
        echo [!] Could not create output directory: %OUT_DIR%
        exit /b 1
    )
)

:: 3. Compile Windows Resource script into the isolated output directory
echo [*] Compiling resource script (res\resource.rc)...
rc.exe /nologo /fo "%OUT_DIR%\resource.res" "res\resource.rc"
if %ERRORLEVEL% NEQ 0 (
    echo [!] Resource compilation failed.
    exit /b %ERRORLEVEL%
)

:: 4. Compile C++ sources and link. No running PortPeek instance is stopped
::    or overwritten; output is written only under %OUT_DIR%.
echo [*] Compiling C++ source files...
if "%DEV_MODE%"=="1" (
    set "EXTRA_DEFS=/DPORTPEEK_ENABLE_DEV_TOOLS"
    set "EXTRA_SRCS=src\ui\screenshot_harness.cpp src\ui\canvas_verify.cpp"
) else (
    set "EXTRA_DEFS="
    set "EXTRA_SRCS="
)
cl.exe /nologo /O1 /MT /GL /Gy /EHsc /std:c++17 /utf-8 /DNOMINMAX /W4 /WX- %EXTRA_DEFS% /I"src" /I"third_party\webview2\include" ^
    src\main.cpp src\tray.cpp src\ports.cpp src\process.cpp src\probe.cpp src\theme.cpp src\config.cpp ^
    src\qrcode.cpp src\qrcodegen.c src\lan.cpp src\tunnel.cpp src\alias.cpp src\app_discovery.cpp ^
    src\canvas.cpp src\canvas_process.cpp src\radar.cpp ^
    src\core\stop_policy.cpp src\core\stop_executor.cpp src\core\notification_policy.cpp ^
    src\core\alias_store.cpp src\core\api_docs.cpp src\core\background_grouping.cpp src\core\canvas_model.cpp src\core\discovery_engine.cpp src\core\discovery_model.cpp ^
    src\core\probe_cache.cpp src\core\project_metadata.cpp src\core\runtime_detection.cpp src\core\service_classifier.cpp ^
    src\core\placement.cpp src\core\lan_policy.cpp src\core\tunnel_policy.cpp src\core\user_preferences.cpp src\core\free_port.cpp src\core\port_watch.cpp src\core\dev_history.cpp src\core\editor_integration.cpp src\core\service_share.cpp src\free_port_win32.cpp src\core\search_and_actions.cpp ^
    src\platform\win32_process.cpp src\platform\win32_discovery_source.cpp src\platform\win32_http_probe.cpp ^
    src\services\discovery_coordinator.cpp src\services\discovery_projection.cpp src\services\live_alias_source.cpp src\services\tray_discovery.cpp ^
    src\shell\tray_placement.cpp ^
    src\ui\design_tokens.cpp src\ui\icons.cpp src\ui\d2d_renderer.cpp src\ui\components.cpp src\ui\uia_provider.cpp src\ui\flyout_presenter.cpp %EXTRA_SRCS% ^
    "%OUT_DIR%\resource.res" ^
    /Fo"%OUT_DIR%\\" ^
    /Fe:"%OUT_DIR%\%OUT_NAME%" ^
    /link /NOLOGO /SUBSYSTEM:WINDOWS /LTCG /OPT:REF /OPT:ICF /LIBPATH:"third_party\webview2\x64" ^
    /MANIFEST:EMBED /MANIFESTINPUT:"res\app.manifest" ^
    /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA ^
    ws2_32.lib iphlpapi.lib psapi.lib dwmapi.lib uxtheme.lib comctl32.lib comdlg32.lib shell32.lib user32.lib gdi32.lib gdiplus.lib advapi32.lib version.lib winhttp.lib d2d1.lib dwrite.lib windowscodecs.lib uiautomationcore.lib ole32.lib oleaut32.lib WebView2LoaderStatic.lib

if %ERRORLEVEL% EQU 0 (
    echo.
    echo ============================================================
    echo  [OK] Build Succeeded: %OUT_DIR%\%OUT_NAME%
    echo ============================================================
) else (
    echo [!] Build Failed with error code %ERRORLEVEL%.
    exit /b %ERRORLEVEL%
)

endlocal
