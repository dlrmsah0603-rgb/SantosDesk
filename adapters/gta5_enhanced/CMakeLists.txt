add_library(SantosDesk.Adapter.GTA5E SHARED
    dllmain.cpp
    anticheat_guard.hpp
    anticheat_guard.cpp
    gta5e_adapter.hpp
    gta5e_adapter.cpp
    dx12_hook.hpp
    dx12_hook.cpp
    dx12_rt_tracker.hpp
    dx12_rt_tracker.cpp
    dx12_inspector.hpp
    dx12_inspector.cpp
    scripthook_bridge.hpp
    scripthook_bridge.cpp
)

set_target_properties(SantosDesk.Adapter.GTA5E PROPERTIES
    SUFFIX ".asi"
    PREFIX ""
)

target_include_directories(SantosDesk.Adapter.GTA5E PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(SantosDesk.Adapter.GTA5E PRIVATE
    SantosDesk.Core
    santos_minhook
    santos_imgui
    d3d12
    dxgi
    shell32
)
