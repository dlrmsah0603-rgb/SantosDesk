set(SANTOS_GENERATED_SHADERS "")
set(SANTOS_SHADER_OUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated_shaders")

santos_compile_hlsl(SANTOS_GENERATED_SHADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tv_quad_vs.hlsl"
    "vs_6_0" "kTvQuadVS"
    "${SANTOS_SHADER_OUT_DIR}/tv_quad_vs.h"
)
santos_compile_hlsl(SANTOS_GENERATED_SHADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tv_blit_rcas_ps.hlsl"
    "ps_6_0" "kTvBlitRcasPS"
    "${SANTOS_SHADER_OUT_DIR}/tv_blit_rcas_ps.h"
)
santos_compile_hlsl(SANTOS_GENERATED_SHADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/shaders/tv_boot_anim_ps.hlsl"
    "ps_6_0" "kTvBootAnimPS"
    "${SANTOS_SHADER_OUT_DIR}/tv_boot_anim_ps.h"
)

add_library(SantosDesk.Core STATIC
    ${SANTOS_GENERATED_SHADERS}
    sources/desktop_duplication_source.cpp
    sources/libretro_source.cpp
    renderer/tv_blit_renderer.cpp
    input_vram/focus_input_guard.cpp
    input_vram/vram_manager.cpp
    session/ipc_client.cpp
    session/session_controller.cpp
)

target_include_directories(SantosDesk.Core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_include_directories(SantosDesk.Core PRIVATE
    ${SANTOS_SHADER_OUT_DIR}
)

target_link_libraries(SantosDesk.Core PUBLIC
    SantosDesk.Shared
    D3D12MemoryAllocator
    santos_minhook
    d3d12
    d3d11
    dxgi
    dxguid
    xinput
)
