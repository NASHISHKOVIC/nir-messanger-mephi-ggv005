add_executable(nir_client
    main.cpp
    console.cpp
    messages.cpp
    labels.cpp
)
target_link_libraries(nir_client PRIVATE nir::common)
nir_target_settings(nir_client)
