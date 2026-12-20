cmake_minimum_required(VERSION 3.25)

project(nir_messenger
    VERSION 0.4.0
    DESCRIPTION "Мини-мессенджер для НИР: защита метаданных"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Тип сборки" FORCE)
endif()

option(NIR_ENABLE_ASAN "Сборка с AddressSanitizer и UBSan" OFF)
option(NIR_WERROR "Предупреждения считать ошибками" OFF)
option(NIR_BUILD_TESTS "Собирать тесты GoogleTest" ON)

include(${PROJECT_SOURCE_DIR}/cmake/NirWarnings.cmake)

find_package(OpenSSL 3.5 REQUIRED)

add_subdirectory(src/common)
add_subdirectory(src/server)
add_subdirectory(src/client)

if(NIR_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

message(STATUS "nir_messenger ${PROJECT_VERSION}: ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}, "
               "${CMAKE_BUILD_TYPE}, OpenSSL ${OPENSSL_VERSION}, ASan ${NIR_ENABLE_ASAN}, тесты ${NIR_BUILD_TESTS}")
