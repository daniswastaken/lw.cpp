cmake_minimum_required(VERSION 3.25)
project(lwcpp LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Static CRT (/MT) without D9025 override warnings
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")
set(CMAKE_CXX_FLAGS_RELEASE "" CACHE STRING "" FORCE)
set(CMAKE_C_FLAGS_RELEASE "" CACHE STRING "" FORCE)
string(REPLACE "/EHsc" "" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")

option(WZ_SEGMENT_HEAP "Enable Windows SegmentHeap via application manifest" OFF)

find_program(FXC_EXE fxc
    HINTS
        "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64"
        "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22000.0/x64"
        "C:/Program Files (x86)/Windows Kits/10/bin/10.0.19041.0/x64"
    REQUIRED
)
message(STATUS "Using FXC: ${FXC_EXE}")

set(GEN_DIR "${CMAKE_BINARY_DIR}/gen")
file(MAKE_DIRECTORY "${GEN_DIR}")

function(compile_shader SRC PROFILE VARNAME OUT_HEADER)
    set(FULL_SRC "${CMAKE_SOURCE_DIR}/${SRC}")
    set(FULL_OUT "${GEN_DIR}/${OUT_HEADER}")
    add_custom_command(
        OUTPUT "${FULL_OUT}"
        COMMAND "${FXC_EXE}" /nologo /T ${PROFILE} /E main /O3 /Qstrip_reflect /Qstrip_debug /Vn ${VARNAME} /Fh "${FULL_OUT}" "${FULL_SRC}"
        DEPENDS "${FULL_SRC}"
        COMMENT "Compiling shader ${SRC} -> ${OUT_HEADER}"
        VERBATIM
    )
endfunction()

compile_shader("shaders/fullscreen_vs.hlsl"  "vs_4_0" "g_fullscreen_vs"  "fullscreen_vs.h")
compile_shader("shaders/nv12_to_rgb_ps.hlsl" "ps_4_0" "g_nv12_to_rgb_ps" "nv12_to_rgb_ps.h")
compile_shader("shaders/rgb_ps.hlsl"         "ps_4_0" "g_rgb_ps"         "rgb_ps.h")

set(SHADER_HEADERS
    "${GEN_DIR}/fullscreen_vs.h"
    "${GEN_DIR}/nv12_to_rgb_ps.h"
    "${GEN_DIR}/rgb_ps.h"
)

if(WZ_SEGMENT_HEAP)
    set(WZ_MANIFEST "${CMAKE_SOURCE_DIR}/lwcpp_segheap.manifest")
    message(STATUS "Manifest: SegmentHeap enabled")
else()
    set(WZ_MANIFEST "${CMAKE_SOURCE_DIR}/lwcpp.manifest")
    message(STATUS "Manifest: standard NT heap")
endif()

add_executable(lwcpp WIN32
    src/main.cpp
    src/workerw.cpp
    src/renderer.cpp
    src/decoder.cpp
    src/occlusion.cpp
    src/benchmark.cpp
    "${WZ_MANIFEST}"
    ${SHADER_HEADERS}
)

target_include_directories(lwcpp PRIVATE
    "${CMAKE_SOURCE_DIR}/src"
    "${GEN_DIR}"
)

target_compile_definitions(lwcpp PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _HAS_EXCEPTIONS=0
    _CRT_SECURE_NO_WARNINGS
)

target_compile_options(lwcpp PRIVATE
    /O2
    /Os
    /GL
    /GR-
    /W4
    /DNDEBUG
    /permissive-
    /utf-8
    /external:anglebrackets
    /external:W0
    /EHs-c-
)

target_link_options(lwcpp PRIVATE
    /LTCG
    /OPT:REF
    /OPT:ICF
    /SUBSYSTEM:WINDOWS
    /DELAYLOAD:mfplat.dll
    /DELAYLOAD:mfreadwrite.dll
    /DELAYLOAD:comdlg32.dll
    /DELAYLOAD:shell32.dll
)

target_link_libraries(lwcpp PRIVATE
    delayimp
    advapi32
    user32
    gdi32
    shell32
    comdlg32
    dwmapi
    wtsapi32
    psapi
    d3d11
    dxgi
    dxguid
    mfplat
    mfreadwrite
    mfuuid
    ole32
)

add_executable(wzpack
    tools/wzpack.cpp
)

target_compile_definitions(wzpack PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _HAS_EXCEPTIONS=0
    _CRT_SECURE_NO_WARNINGS
)

target_compile_options(wzpack PRIVATE
    /O2
    /GL
    /GR-
    /W4
    /DNDEBUG
    /permissive-
    /utf-8
    /EHs-c-
)

target_link_options(wzpack PRIVATE
    /LTCG
    /OPT:REF
    /OPT:ICF
    /SUBSYSTEM:CONSOLE
)

set(LWCPP_EXE_PATH    "${CMAKE_BINARY_DIR}/lwcpp.exe")
set(WZPACK_EXE_PATH   "${CMAKE_BINARY_DIR}/wzpack.exe")
set(README_PATH       "${CMAKE_SOURCE_DIR}/README.md")
set(LICENSE_PATH      "${CMAKE_SOURCE_DIR}/LICENSE")
set(PREPARE_PS1_PATH  "${CMAKE_SOURCE_DIR}/tools/prepare_wallpaper.ps1")
set(UNINSTALL_PS1_PATH "${CMAKE_SOURCE_DIR}/tools/uninstall.ps1")
set(SETUP_RC_OUT      "${GEN_DIR}/setup.rc")

configure_file("${CMAKE_SOURCE_DIR}/tools/setup.rc.in" "${SETUP_RC_OUT}" @ONLY)

add_executable(lwcpp-setup WIN32
    tools/setup.cpp
    "${SETUP_RC_OUT}"
)

add_dependencies(lwcpp-setup lwcpp wzpack)

set_source_files_properties("${SETUP_RC_OUT}" PROPERTIES
    OBJECT_DEPENDS "${LWCPP_EXE_PATH};${WZPACK_EXE_PATH};${README_PATH};${LICENSE_PATH};${PREPARE_PS1_PATH};${UNINSTALL_PS1_PATH}"
)

target_compile_definitions(lwcpp-setup PRIVATE
    UNICODE
    _UNICODE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
    _HAS_EXCEPTIONS=0
    _CRT_SECURE_NO_WARNINGS
)

target_compile_options(lwcpp-setup PRIVATE
    /O2
    /Os
    /GL
    /GR-
    /W4
    /DNDEBUG
    /permissive-
    /utf-8
    /EHs-c-
)

target_link_options(lwcpp-setup PRIVATE
    /LTCG
    /OPT:REF
    /OPT:ICF
    /SUBSYSTEM:WINDOWS
)

target_link_libraries(lwcpp-setup PRIVATE
    advapi32
    comdlg32
    user32
    shell32
    ole32
)
