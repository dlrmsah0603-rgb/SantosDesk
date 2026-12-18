add_executable(SantosDesk.TestHost WIN32
    main.cpp
    testhost_adapter.hpp
    testhost_adapter.cpp
    debug_hud.hpp
    debug_hud.cpp
)

target_include_directories(SantosDesk.TestHost PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(SantosDesk.TestHost PRIVATE
    SantosDesk.Core
    santos_imgui
    d3d12
    dxgi
    shell32
)
