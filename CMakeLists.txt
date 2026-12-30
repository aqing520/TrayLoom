cmake_minimum_required(VERSION 3.21)
project(TrayLoom VERSION 0.3.0 LANGUAGES CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "TrayLoom requires a 64-bit Windows MSVC toolchain.")
endif()
enable_language(RC)

# Both the monitor and its tests use the static C++ runtime.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_EXTENSIONS OFF)
add_library(trayloom_common INTERFACE)
target_compile_features(trayloom_common INTERFACE cxx_std_20)
target_include_directories(trayloom_common INTERFACE include)
target_compile_definitions(trayloom_common INTERFACE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN _WIN32_WINNT=0x0A00
)
target_compile_options(trayloom_common INTERFACE
    "$<$<COMPILE_LANGUAGE:CXX>:/W4;/permissive-;/utf-8>"
)

configure_file(resources/trayloom.rc.in trayloom.rc @ONLY)
add_executable(TrayLoom WIN32
    include/trayloom/caption.h
    include/trayloom/device_data.h
    include/trayloom/format.h
    include/trayloom/model.h
    include/trayloom/network_data.h
    src/main.cpp
    src/app/actions.cpp
    src/app/application.cpp
    src/app/application.h
    src/app/menu.cpp
    src/app/messages.cpp
    src/app/preference_actions.cpp
    src/app/preference_actions.h
    src/app/window.cpp
    src/core/alerts.h
    src/core/alerts.cpp
    src/core/archive.h
    src/core/archive.cpp
    src/core/config.h
    src/core/config.cpp
    src/core/detail_cache.h
    src/core/history.h
    src/core/worker.h
    src/core/worker.cpp
    src/monitors/devices.cpp
    src/monitors/engines.cpp
    src/monitors/gpu.cpp
    src/monitors/hardware.cpp
    src/monitors/network.cpp
    src/monitors/network_rank.cpp
    src/monitors/network_rank.h
    src/monitors/topology.h
    src/monitors/devices.h
    src/monitors/engines.h
    src/monitors/gpu.h
    src/monitors/hardware.h
    src/monitors/network.h
    src/monitors/ranking.h
    src/platform/taskbar.h
    src/platform/taskbar.cpp
    src/ui/painter.h
    src/ui/painter.cpp
    src/ui/panel_view.h
    src/ui/panel_view.cpp
    src/ui/charts.cpp
    src/ui/details.cpp
    src/ui/preferences.cpp
    src/ui/action.h
    src/ui/panel.h
    src/ui/strip.h
    src/ui/theme.h
    src/ui/selection.h
    src/ui/selection.cpp
    src/ui/panel.cpp
    src/ui/strip.cpp
    resources/trayloom.ico
    resources/trayloom.manifest
    "${CMAKE_CURRENT_BINARY_DIR}/trayloom.rc"
)
target_include_directories(TrayLoom PRIVATE src resources)
get_target_property(trayloom_sources TrayLoom SOURCES)
list(FILTER trayloom_sources EXCLUDE REGEX "trayloom[.]rc$")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${trayloom_sources})
target_link_libraries(TrayLoom PRIVATE
    trayloom_common
    user32 gdi32 shell32 advapi32 ole32 oleaut32 uuid wbemuuid
    iphlpapi ws2_32 wlanapi winhttp setupapi ntdll powrprof pdh
    dwmapi d2d1 dwrite delayimp onecore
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
    add_executable(trayloom_tests
        tests/unit.cpp
        src/app/preference_actions.cpp
        src/core/alerts.cpp
        src/core/archive.cpp
        src/core/config.cpp
        src/monitors/network.cpp
        src/ui/selection.cpp
    )
    target_include_directories(trayloom_tests PRIVATE src)
    target_link_libraries(trayloom_tests PRIVATE trayloom_common user32 advapi32 iphlpapi ws2_32 wlanapi winhttp)
    add_test(NAME unit COMMAND trayloom_tests)

    if(TRAYLOOM_SMOKE_TESTS)
        find_program(POWERSHELL_EXECUTABLE NAMES powershell.exe REQUIRED)
        add_test(NAME desktop COMMAND "${POWERSHELL_EXECUTABLE}"
            -NoProfile -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/tests/Smoke.ps1"
            -Executable "$<TARGET_FILE:TrayLoom>"
        )
        set_tests_properties(desktop PROPERTIES RUN_SERIAL TRUE)
    endif()
endif()
