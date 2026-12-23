add_executable(SantosDesk.Daemon WIN32
    main.cpp
    ipc_server.hpp
    ipc_server.cpp
    vdd/ivirtual_display_driver.hpp
    vdd/mtt_vdd_controller.hpp
    vdd/mtt_vdd_controller.cpp
    vdd/monitor_enumerator.hpp
    vdd/monitor_enumerator.cpp
    watchdog/process_watchdog.hpp
    watchdog/process_watchdog.cpp
    desktop_layer/desktop_shell_window.hpp
    desktop_layer/desktop_shell_window.cpp
    web_server/local_config_server.hpp
    web_server/local_config_server.cpp
)

target_include_directories(SantosDesk.Daemon PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(SantosDesk.Daemon PRIVATE
    SantosDesk.Shared
    httplib::httplib
    d2d1
    dwrite
    windowscodecs
    dxgi
    setupapi
    cfgmgr32
    shell32
    ole32
    ws2_32
    advapi32
    shlwapi
)

add_custom_command(TARGET SantosDesk.Daemon POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/SantosDesk_UI.url"
        "$<TARGET_FILE_DIR:SantosDesk.Daemon>/SantosDesk 제어판.url"
    COMMENT "Creating SantosDesk Web UI shortcut alongside SantosDesk.Daemon.exe"
)
