cmake_minimum_required(VERSION 3.24)

project(SantosDesk VERSION 0.1.0 LANGUAGES C CXX)

if(NOT WIN32)
    message(FATAL_ERROR "SantosDesk targets Windows 11 x64 only.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Force x64 check
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "SantosDesk requires an x64 build (-A x64).")
endif()

add_compile_definitions(
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
    _CRT_SECURE_NO_WARNINGS
)

if(MSVC)
    add_compile_options(
        /W4
        /utf-8
        /permissive-
        /Zc:__cplusplus
        /EHsc
        /MP
    )
endif()

# ----------------------------------------------------------------------------
# Dependencies (FetchContent, pinned tags)
# ----------------------------------------------------------------------------
include(FetchContent)

# D3D12MemoryAllocator
set(D3D12MA_BUILD_SAMPLE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    D3D12MemoryAllocator
    GIT_REPOSITORY https://github.com/GPUOpen-LibrariesAndSDKs/D3D12MemoryAllocator.git
    GIT_TAG v3.0.1
    GIT_SHALLOW TRUE
)

# MinHook
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    minhook
    GIT_REPOSITORY https://github.com/TsudaKageyu/minhook.git
    GIT_TAG v1.3.3
    GIT_SHALLOW TRUE
)

# nlohmann/json
set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
set(JSON_Install OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE
)

# cpp-httplib (header-only)
set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG v0.18.3
    GIT_SHALLOW TRUE
)

# Dear ImGui (no upstream CMakeLists.txt)
FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.6
    GIT_SHALLOW TRUE
)

FetchContent_MakeAvailable(
    D3D12MemoryAllocator
    nlohmann_json
    httplib
)

FetchContent_GetProperties(minhook)
if(NOT minhook_POPULATED)
    FetchContent_Populate(minhook)
endif()

add_library(santos_minhook STATIC
    ${minhook_SOURCE_DIR}/src/buffer.c
    ${minhook_SOURCE_DIR}/src/hook.c
    ${minhook_SOURCE_DIR}/src/trampoline.c
    ${minhook_SOURCE_DIR}/src/hde/hde64.c
)
target_include_directories(santos_minhook PUBLIC
    ${minhook_SOURCE_DIR}/include
)
if(MSVC)
    target_compile_options(santos_minhook PRIVATE /W0)
endif()

FetchContent_GetProperties(imgui)
if(NOT imgui_POPULATED)
    FetchContent_Populate(imgui)
endif()

add_library(santos_imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_win32.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp
)
target_include_directories(santos_imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(santos_imgui PUBLIC d3d12 dxgi dwmapi)
if(MSVC)
    target_compile_options(santos_imgui PRIVATE /W0)
endif()

# Normalize third-party warning noise
if(TARGET D3D12MemoryAllocator)
    if(MSVC)
        target_compile_options(D3D12MemoryAllocator PRIVATE /W0)
    endif()
endif()

# ----------------------------------------------------------------------------
# Locate Windows SDK dxc.exe for offline SM 6.0+ HLSL compilation
# ----------------------------------------------------------------------------
file(GLOB _WIN_SDK_DXC_HINTS "C:/Program Files (x86)/Windows Kits/10/bin/*/x64")
find_program(DXC_EXECUTABLE dxc
    HINTS
        "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64"
        ${_WIN_SDK_DXC_HINTS}
        "C:/Program Files (x86)/Windows Kits/10/bin/x64"
)
if(NOT DXC_EXECUTABLE)
    message(FATAL_ERROR "dxc.exe not found. Install Windows 10/11 SDK.")
endif()
message(STATUS "Found DXC: ${DXC_EXECUTABLE}")

function(santos_compile_hlsl OUT_LIST_VAR SRC_FILE PROFILE VAR_NAME OUT_HEADER)
    get_filename_component(_OUT_DIR "${OUT_HEADER}" DIRECTORY)
    add_custom_command(
        OUTPUT "${OUT_HEADER}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_OUT_DIR}"
        COMMAND "${DXC_EXECUTABLE}" -T ${PROFILE} -E main -O3 -Fh "${OUT_HEADER}" -Vn ${VAR_NAME} "${SRC_FILE}"
        DEPENDS "${SRC_FILE}"
        COMMENT "Compiling HLSL (${PROFILE}): ${SRC_FILE}"
        VERBATIM
    )
    list(APPEND ${OUT_LIST_VAR} "${OUT_HEADER}")
    set(${OUT_LIST_VAR} "${${OUT_LIST_VAR}}" PARENT_SCOPE)
endfunction()

# ----------------------------------------------------------------------------
# 3-Tier Modular Subprojects
# ----------------------------------------------------------------------------
add_subdirectory(shared)
add_subdirectory(core)
add_subdirectory(daemon)
add_subdirectory(testhost)
add_subdirectory(adapters/gta5_enhanced)
