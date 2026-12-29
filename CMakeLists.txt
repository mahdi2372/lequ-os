cmake_minimum_required(VERSION 3.24)
project(LequOS VERSION 2.1.0 LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(MSVC)
    add_compile_options(/W3 /EHsc /permissive- /utf-8 /bigobj)
    add_compile_definitions(UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} /MANIFEST:NO")
endif()

# Precompile HLSL shaders to C++ headers with fxc.exe for instant startup & CI verification
find_program(FXC_EXE NAMES fxc fxc.exe REQUIRED)
set(SHADER_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${SHADER_GEN_DIR}")

function(compile_hlsl_header HLSL_FILE ENTRY PROFILE VAR_NAME OUT_HEADER)
    add_custom_command(
        OUTPUT "${OUT_HEADER}"
        COMMAND "${FXC_EXE}" /nologo /O3 /T ${PROFILE} /E ${ENTRY} /Vn ${VAR_NAME} /Fh "${OUT_HEADER}" "${HLSL_FILE}"
        DEPENDS "${HLSL_FILE}"
        COMMENT "Compiling HLSL ${ENTRY} (${PROFILE})"
        VERBATIM
    )
endfunction()

compile_hlsl_header("${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/liquid_wallpaper.hlsl" VSMain vs_5_0 g_vsFullscreen "${SHADER_GEN_DIR}/vs_fullscreen.h")
compile_hlsl_header("${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/liquid_wallpaper.hlsl" PSMain ps_5_0 g_psLiquidWallpaper "${SHADER_GEN_DIR}/ps_liquid_wallpaper.h")
compile_hlsl_header("${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/liquid_glass_ui.hlsl" PSKawaseDown ps_5_0 g_psKawaseDown "${SHADER_GEN_DIR}/ps_kawase_down.h")
compile_hlsl_header("${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/liquid_glass_ui.hlsl" PSKawaseUp ps_5_0 g_psKawaseUp "${SHADER_GEN_DIR}/ps_kawase_up.h")
compile_hlsl_header("${CMAKE_CURRENT_SOURCE_DIR}/assets/shaders/liquid_glass_ui.hlsl" PSBlit ps_5_0 g_psBlit "${SHADER_GEN_DIR}/ps_blit.h")

set(GENERATED_SHADERS
    "${SHADER_GEN_DIR}/vs_fullscreen.h"
    "${SHADER_GEN_DIR}/ps_liquid_wallpaper.h"
    "${SHADER_GEN_DIR}/ps_kawase_down.h"
    "${SHADER_GEN_DIR}/ps_kawase_up.h"
    "${SHADER_GEN_DIR}/ps_blit.h"
)

set(CORE_SOURCES
    src/core/Types.cpp
    src/core/HardwareProfiler.cpp
    src/core/ThemeBackup.cpp
    src/core/BootPersistence.cpp
    src/core/SystemThemer.cpp
    src/core/WindowGlassifier.cpp
    src/core/AudioEngine.cpp
    src/core/SpotlightIndex.cpp
    src/core/WindowSnapper.cpp
)

set(GFX_SOURCES
    src/gfx/D3DContext.cpp
    src/gfx/KawaseBlurPass.cpp
    src/gfx/GlassRenderer.cpp
    src/gfx/CursorPackGen.cpp
)

set(UI_SOURCES
    src/ui/SplashWindow.cpp
    src/ui/WallpaperHost.cpp
    src/ui/TopBarWindow.cpp
    src/ui/DockWindow.cpp
    src/ui/ControlCenter.cpp
    src/ui/SpotlightWindow.cpp
    src/ui/WidgetsOverlay.cpp
    src/ui/ShellOverlay.cpp
    src/ui/StudioWindow.cpp
    src/ui/TrafficLightsOverlay.cpp
    src/ui/TrayController.cpp
)

add_executable(LequOS WIN32
    src/main.cpp
    ${CORE_SOURCES}
    ${GFX_SOURCES}
    ${UI_SOURCES}
    ${GENERATED_SHADERS}
    assets/lequ_os.rc
)

target_include_directories(LequOS PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${SHADER_GEN_DIR}"
)

target_link_libraries(LequOS PRIVATE
    d3d11
    dxgi
    d2d1
    dwrite
    dcomp
    dwmapi
    windowscodecs
    shell32
    shlwapi
    ole32
    oleaut32
    uuid
    comctl32
    advapi32
    winmm
    iphlpapi
    winhttp
    comdlg32
    uxtheme
    user32
    gdi32
    taskschd
    windowsapp
)

# Unit tests executable
enable_testing()
add_executable(core_tests
    tests/core_tests.cpp
    src/core/Types.cpp
    src/core/HardwareProfiler.cpp
    src/core/ThemeBackup.cpp
    src/core/SpotlightIndex.cpp
)
target_include_directories(core_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(core_tests PRIVATE shell32 shlwapi ole32 oleaut32 uuid advapi32 dxgi user32)
add_test(NAME core_tests COMMAND core_tests)
