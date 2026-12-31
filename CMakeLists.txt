cmake_minimum_required(VERSION 3.16)
project(PortPeek LANGUAGES CXX C)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Match build.bat's static MSVC runtime (/MT release).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# Shared source list for the application and the console test target.
set(CORE_AND_SERVICE_SOURCES
    src/ports.cpp
    src/ports.h
    src/process.cpp
    src/process_util.h
    src/probe.cpp
    src/probe.h
    src/theme.cpp
    src/theme.h
    src/config.cpp
    src/config.h
    src/qrcode.cpp
    src/qrcode.h
    src/qrcodegen.c
    src/qrcodegen.h
    src/lan.cpp
    src/lan.h
    src/tunnel.cpp
    src/tunnel.h
    src/alias.cpp
    src/alias.h
    src/app_discovery.cpp
    src/app_discovery.h
    src/canvas.cpp
    src/canvas.h
    src/canvas_process.cpp
    src/canvas_process.h
    src/radar.cpp
    src/radar.h
    src/core/process_model.h
    src/core/process_platform.h
    src/core/stop_policy.cpp
    src/core/stop_policy.h
    src/core/stop_executor.cpp
    src/core/stop_executor.h
    src/core/notification_policy.cpp
    src/core/notification_policy.h
    src/platform/win32_process.cpp
    src/platform/win32_process.h
    src/core/alias_store.cpp
    src/core/api_docs.cpp
    src/core/background_grouping.cpp
    src/core/background_grouping.h
    src/core/canvas_model.cpp
    src/core/canvas_model.h
    src/core/discovery_engine.cpp
    src/core/discovery_model.cpp
    src/core/probe_cache.cpp
    src/core/project_metadata.cpp
    src/core/runtime_detection.cpp
    src/core/service_classifier.cpp
    src/core/placement.cpp
    src/core/placement.h
    src/core/lan_policy.cpp
    src/core/lan_policy.h
    src/core/tunnel_policy.cpp
    src/core/tunnel_policy.h
    src/core/user_preferences.cpp
    src/core/user_preferences.h
    src/core/free_port.cpp
    src/core/free_port.h
    src/core/port_watch.cpp
    src/core/port_watch.h
    src/core/dev_history.cpp
    src/core/dev_history.h
    src/core/editor_integration.cpp
    src/core/editor_integration.h
    src/core/service_share.cpp
    src/core/service_share.h
    src/free_port_win32.cpp
    src/free_port_win32.h
    src/core/search_and_actions.cpp
    src/core/search_and_actions.h
    src/ui/design_tokens.cpp
    src/ui/design_tokens.h
    src/ui/icons.cpp
    src/ui/icons.h
    src/ui/d2d_renderer.cpp
    src/ui/d2d_renderer.h
    src/platform/win32_discovery_source.cpp
    src/platform/win32_http_probe.cpp
    src/services/discovery_coordinator.cpp
    src/services/discovery_projection.cpp
    src/services/live_alias_source.cpp
    src/resource.h
)

option(PORTPEEK_ENABLE_DEV_TOOLS "Include dev-only screenshot, verifier, and QA flags" OFF)

set(APP_SOURCES
    src/main.cpp
    src/tray.cpp
    src/tray.h
    src/services/tray_discovery.cpp
    src/shell/tray_placement.cpp
    src/shell/tray_placement.h
    src/ui/components.cpp
    src/ui/components.h
    src/ui/uia_provider.cpp
    src/ui/uia_provider.h
    src/ui/flyout_presenter.cpp
    src/ui/flyout_presenter.h
)

if(PORTPEEK_ENABLE_DEV_TOOLS)
    list(APPEND APP_SOURCES
        src/ui/screenshot_harness.cpp
        src/ui/screenshot_harness.h
        src/ui/canvas_verify.cpp
        src/ui/canvas_verify.h
    )
endif()

set(COMMON_MsvcCompileOptions
    /O1
    /GL
    /Gy
    /utf-8
    /DNOMINMAX
    /W4
    /WX-
    /EHsc
)

set(COMMON_LINK_LIBRARIES
    ws2_32
    iphlpapi
    psapi
    dwmapi
    uxtheme
    comctl32
    shell32
    comdlg32
    user32
    gdi32
    gdiplus
    advapi32
    version
    winhttp
    d2d1
    dwrite
    windowscodecs
    uiautomationcore
    ole32
    oleaut32
    "${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/x64/WebView2LoaderStatic.lib"
)

add_executable(PortPeek WIN32
    ${APP_SOURCES}
    ${CORE_AND_SERVICE_SOURCES}
    res/resource.rc
)

target_include_directories(PortPeek PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/include
)

target_link_libraries(PortPeek PRIVATE ${COMMON_LINK_LIBRARIES})
if(PORTPEEK_ENABLE_DEV_TOOLS)
    target_compile_definitions(PortPeek PRIVATE PORTPEEK_ENABLE_DEV_TOOLS)
endif()
if(MSVC)
    target_link_options(PortPeek PRIVATE /DYNAMICBASE /NXCOMPAT /HIGHENTROPYVA)
endif()

add_executable(portpeek_tests
    tests/test_runner.cpp
    tests/phase2_tests.cpp
    tests/phase2_tests.h
    tests/phase3_tests.cpp
    tests/batch3_tests.cpp
    tests/batch3_tests.h
    tests/batch3_5_tests.cpp
    tests/batch3_5_tests.h
    tests/batch4_tests.cpp
    tests/batch4_tests.h
    tests/batch5_tests.cpp
    tests/batch5_tests.h
    tests/batch6_tests.cpp
    tests/batch6_tests.h
    ${CORE_AND_SERVICE_SOURCES}
)

target_include_directories(portpeek_tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/webview2/include
)

target_link_libraries(portpeek_tests PRIVATE ${COMMON_LINK_LIBRARIES})
target_compile_definitions(portpeek_tests PRIVATE PORTPEEK_ENABLE_TEST_HOOKS)

add_executable(fake_tunnel_provider tests/fake_tunnel_provider.cpp)
add_dependencies(portpeek_tests fake_tunnel_provider)

enable_testing()
add_test(NAME PortPeekRegression COMMAND portpeek_tests)
add_test(NAME PortPeekPhase2Tests COMMAND portpeek_tests --phase2)
add_test(NAME PortPeekPhase3Tests COMMAND portpeek_tests --phase3)
add_test(NAME PortPeekBatch3Tests COMMAND portpeek_tests --batch3)
add_test(NAME PortPeekBatch35Tests COMMAND portpeek_tests --batch3.5)
add_test(NAME PortPeekBatch4Tests COMMAND portpeek_tests --batch4)
add_test(NAME PortPeekBatch5Tests COMMAND portpeek_tests --batch5)
add_test(NAME PortPeekBatch6Tests COMMAND portpeek_tests --batch6)
set_tests_properties(PortPeekRegression PortPeekPhase2Tests PortPeekPhase3Tests PortPeekBatch3Tests PortPeekBatch35Tests PortPeekBatch4Tests PortPeekBatch5Tests PortPeekBatch6Tests PROPERTIES
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" RUN_SERIAL TRUE TIMEOUT 60)

if(MSVC)
    target_compile_options(PortPeek PRIVATE ${COMMON_MsvcCompileOptions})
    target_link_options(PortPeek PRIVATE
        /LTCG
        /OPT:REF
        /OPT:ICF
        /SUBSYSTEM:WINDOWS
        /MANIFEST:EMBED
        /MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/res/app.manifest
    )
    target_compile_options(portpeek_tests PRIVATE /utf-8 /DNOMINMAX /W4 /WX- /EHsc)
    target_link_options(portpeek_tests PRIVATE /SUBSYSTEM:CONSOLE)
endif()
