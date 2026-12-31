cmake_minimum_required(VERSION 3.21)
project(TrayLoom VERSION 0.5.0 LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "TrayLoom requires a 64-bit Windows MSVC toolchain.")
endif()
enable_language(RC)

# Both the monitor and its tests use the static C++ runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)
# Compile the implementation once. Each executable links only the objects it uses.
add_library(trayloom_runtime STATIC
    include/trayloom/caption.h
    include/trayloom/device_data.h
    include/trayloom/format.h
    include/trayloom/model.h
    include/trayloom/network_data.h
    src/app/actions.cpp
    src/app/process_actions.cpp
    src/app/application.cpp
    src/app/application.h
    src/app/menu.cpp
    src/app/messages.cpp
    src/app/preference_actions.cpp
    src/app/preference_actions.h
    src/app/window.cpp
    src/app/startup_dialog.cpp
    src/core/archive.cpp
    src/core/archive.h
    src/core/config.cpp
    src/core/config.h
    src/core/detail_cache.h
    src/core/history.h
    src/core/worker.cpp
    src/core/worker.h
    src/monitors/devices.cpp
    src/monitors/devices.h
    src/monitors/engines.cpp
    src/monitors/engines.h
    src/monitors/fps.cpp
    src/monitors/fps.h
    src/monitors/game_target.cpp
    src/monitors/game_target.h
    src/monitors/gpu.cpp
    src/monitors/gpu.h
    src/monitors/hardware.cpp
    src/monitors/hardware.h
    src/monitors/network.cpp
    src/monitors/network.h
    src/monitors/network_rank.cpp
    src/monitors/network_rank.h
    src/monitors/ranking.h
    src/monitors/topology.h
    src/platform/release_name.h
    src/platform/update.cpp
    src/platform/update.h
    src/platform/install.cpp
    src/platform/logon_task.cpp
    src/platform/logon_task.h
    src/platform/process.cpp
    src/platform/process.h
    src/platform/paths.cpp
    src/platform/paths.h
    src/platform/startup.cpp
    src/platform/startup.h
    src/platform/taskbar.cpp
    src/platform/taskbar.h
    src/ui/action.h
    src/ui/charts.cpp
    src/ui/details.cpp
    src/ui/painter.cpp
    src/ui/painter.h
    src/ui/panel.cpp
    src/ui/panel.h
    src/ui/panel_view.cpp
    src/ui/panel_view.h
    src/ui/preferences.cpp
    src/ui/selection.cpp
    src/ui/selection.h
    src/ui/game_overlay.h
    src/ui/game_overlay.cpp
    src/ui/strip.cpp
    src/ui/strip.h
    src/ui/theme.h
)
target_compile_features(trayloom_runtime PUBLIC cxx_std_20)
target_include_directories(trayloom_runtime PUBLIC include src)
target_compile_definitions(trayloom_runtime PUBLIC
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
)
target_compile_options(trayloom_runtime PUBLIC
    "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8>"
)

option(TRAYLOOM_STABLE "Identify this build as a stable release" OFF)
set(BUILD_LABEL "${PROJECT_VERSION}")
if(NOT TRAYLOOM_STABLE)
    string(APPEND BUILD_LABEL "-dev")
endif()
configure_file(resources/version.h.in generated/version.h @ONLY)
target_include_directories(trayloom_runtime PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/generated")
configure_file(resources/trayloom.rc.in trayloom.rc @ONLY)
add_executable(TrayLoom WIN32
    src/main.cpp
    resources/trayloom.ico
    resources/trayloom.manifest
    "${CMAKE_CURRENT_BINARY_DIR}/trayloom.rc"
)
target_include_directories(TrayLoom PRIVATE resources)
get_target_property(trayloom_sources trayloom_runtime SOURCES)
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${trayloom_sources})
target_link_libraries(TrayLoom PRIVATE trayloom_runtime)
target_link_libraries(trayloom_runtime PRIVATE
    user32 gdi32 shell32 advapi32 ole32 oleaut32 uuid wbemuuid
    iphlpapi ws2_32 wlanapi winhttp setupapi ntdll powrprof pdh
    dwmapi d2d1 dwrite delayimp onecore taskschd windowsapp bcrypt version
)
# Keep infrequently used providers out of the idle working set.
target_link_options(TrayLoom PRIVATE
    /DYNAMICBASE /NXCOMPAT /DELAY:UNLOAD
    /DELAYLOAD:ws2_32.dll /DELAYLOAD:wlanapi.dll /DELAYLOAD:winhttp.dll
    /DELAYLOAD:setupapi.dll /DELAYLOAD:d2d1.dll /DELAYLOAD:dwrite.dll /DELAYLOAD:pdh.dll
    "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>"
)
install(TARGETS TrayLoom RUNTIME DESTINATION .)

include(CTest)
option(TRAYLOOM_SMOKE_TESTS "Run interactive tests on an unlocked Windows desktop" OFF)
if(BUILD_TESTING)
    add_executable(trayloom_tests tests/unit.cpp)
    target_link_libraries(trayloom_tests PRIVATE trayloom_runtime)
    add_test(NAME unit COMMAND trayloom_tests)
    # Requires a DXGI device and permission to start a real-time ETW session.
    add_executable(trayloom_fps_test EXCLUDE_FROM_ALL tests/fps.cpp)
    target_link_libraries(trayloom_fps_test PRIVATE trayloom_runtime d3d11)

    if(TRAYLOOM_SMOKE_TESTS)
        find_program(POWERSHELL_EXECUTABLE NAMES powershell.exe REQUIRED)
        add_test(NAME desktop COMMAND "${POWERSHELL_EXECUTABLE}"
            -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/Smoke.ps1"
            -Executable "$<TARGET_FILE:TrayLoom>"
        )
        set_tests_properties(desktop PROPERTIES RUN_SERIAL TRUE)
    endif()
endif()
