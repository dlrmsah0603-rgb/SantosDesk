add_library(SantosDesk.Shared INTERFACE)

target_include_directories(SantosDesk.Shared INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(SantosDesk.Shared INTERFACE
    nlohmann_json::nlohmann_json
)
