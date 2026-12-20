find_package(GTest CONFIG QUIET)
if(NOT GTest_FOUND)
    message(STATUS "GoogleTest не найден в системе, скачиваю v1.17.0")
    include(FetchContent)
    FetchContent_Declare(googletest
        URL https://github.com/google/googletest/archive/refs/tags/v1.17.0.tar.gz
    )
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)
endif()

include(GoogleTest)

add_executable(nir_tests
    unit/frame_test.cpp
    unit/config_test.cpp
    unit/sha256_test.cpp
    unit/padding_test.cpp
    unit/scheduler_test.cpp
    unit/cover_test.cpp
    unit/shaper_test.cpp
)
target_link_libraries(nir_tests PRIVATE nir::common GTest::gtest_main)
nir_target_settings(nir_tests)
gtest_discover_tests(nir_tests PROPERTIES LABELS unit)

find_program(NIR_OPENSSL_BIN openssl REQUIRED)

add_executable(nir_e2e_tests
    integration/e2e_test.cpp
)
target_link_libraries(nir_e2e_tests PRIVATE nir::common GTest::gtest_main)
target_compile_definitions(nir_e2e_tests PRIVATE
    NIR_SERVER_BIN="$<TARGET_FILE:nir_server>"
    NIR_CLIENT_BIN="$<TARGET_FILE:nir_client>"
    NIR_OPENSSL_BIN="${NIR_OPENSSL_BIN}"
)
add_dependencies(nir_e2e_tests nir_server nir_client)
nir_target_settings(nir_e2e_tests)
gtest_discover_tests(nir_e2e_tests PROPERTIES LABELS e2e TIMEOUT 120)
