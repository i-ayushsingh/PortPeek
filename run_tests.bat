@echo off
setlocal enabledelayedexpansion

cd /d "%~dp0"
set "OUT_DIR=out\tests"
if not "%~1"=="" set "OUT_DIR=%~1"

where cl >nul 2>&1
if %ERRORLEVEL% NEQ 0 (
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

if not exist "%OUT_DIR%" (
    mkdir "%OUT_DIR%"
    if !ERRORLEVEL! NEQ 0 (
        echo [!] Could not create test output directory: %OUT_DIR%
        exit /b 1
    )
)

cl.exe /nologo /O1 /EHsc /std:c++17 /utf-8 /DNOMINMAX /W4 /WX- /Isrc tests\fake_tunnel_provider.cpp /Fo"%OUT_DIR%\\" /Fe:"%OUT_DIR%\fake_tunnel_provider.exe"
if %ERRORLEVEL% NEQ 0 (
    echo [!] Fake tunnel provider compilation failed.
    exit /b %ERRORLEVEL%
)

cl.exe /nologo /O1 /EHsc /std:c++17 /utf-8 /DNOMINMAX /DPORTPEEK_ENABLE_TEST_HOOKS /W4 /WX- /Isrc /Ithird_party\webview2\include tests\test_runner.cpp tests\phase2_tests.cpp src\ports.cpp src\process.cpp src\probe.cpp src\theme.cpp src\config.cpp src\alias.cpp src\lan.cpp src\qrcode.cpp src\qrcodegen.c src\tunnel.cpp src\app_discovery.cpp src\canvas.cpp src\radar.cpp src\core\stop_policy.cpp src\core\stop_executor.cpp src\core\notification_policy.cpp src\platform\win32_process.cpp ^
    src\core\alias_store.cpp src\core\api_docs.cpp src\core\background_grouping.cpp src\core\canvas_model.cpp src\core\discovery_engine.cpp src\core\discovery_model.cpp ^
    src\ui\d2d_renderer.cpp src\ui\icons.cpp ^
    tests\phase3_tests.cpp tests\batch3_tests.cpp tests\batch3_5_tests.cpp tests\batch4_tests.cpp tests\batch5_tests.cpp tests\batch6_tests.cpp ^
    src\core\probe_cache.cpp src\core\project_metadata.cpp src\core\runtime_detection.cpp src\core\service_classifier.cpp ^
    src\core\placement.cpp src\core\lan_policy.cpp src\core\tunnel_policy.cpp src\core\user_preferences.cpp src\core\free_port.cpp src\core\port_watch.cpp src\core\dev_history.cpp src\core\editor_integration.cpp src\core\service_share.cpp src\free_port_win32.cpp src\core\search_and_actions.cpp src\ui\design_tokens.cpp ^
    src\platform\win32_discovery_source.cpp src\platform\win32_http_probe.cpp ^
    src\services\discovery_coordinator.cpp src\services\discovery_projection.cpp src\services\live_alias_source.cpp ^
    /Fo"%OUT_DIR%\\" ^
    /Fe:"%OUT_DIR%\test_runner.exe" ^
    ws2_32.lib iphlpapi.lib psapi.lib dwmapi.lib uxtheme.lib shell32.lib comdlg32.lib user32.lib advapi32.lib gdi32.lib version.lib winhttp.lib d2d1.lib dwrite.lib windowscodecs.lib uiautomationcore.lib ole32.lib oleaut32.lib third_party\webview2\x64\WebView2LoaderStatic.lib

if %ERRORLEVEL% EQU 0 (
    echo.
    echo [*] Running Test Suite:
    echo.
    "%OUT_DIR%\test_runner.exe"
    set TEST_ERR=!ERRORLEVEL!
    if !TEST_ERR! NEQ 0 (
        echo [!] Tests failed with code !TEST_ERR!.
        exit /b !TEST_ERR!
    )
) else (
    echo [!] Test compilation failed.
    exit /b %ERRORLEVEL%
)

endlocal
