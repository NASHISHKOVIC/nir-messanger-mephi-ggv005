add_executable(nir_server
    main.cpp
    relay.cpp
    server_log.cpp
)
target_link_libraries(nir_server PRIVATE nir::common)
nir_target_settings(nir_server)
