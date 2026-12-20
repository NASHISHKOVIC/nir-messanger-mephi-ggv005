set(NIR_SRC ${PROJECT_SOURCE_DIR}/src)

add_library(nir_common STATIC
    ${NIR_SRC}/common/frame.cpp
    ${NIR_SRC}/common/config.cpp
    ${NIR_SRC}/common/log.cpp
    ${NIR_SRC}/common/sha256.cpp
    ${NIR_SRC}/common/metrics.cpp
    ${NIR_SRC}/net/socket.cpp
    ${NIR_SRC}/crypto/tls.cpp
    ${NIR_SRC}/shaper/shaper.cpp
    ${NIR_SRC}/shaper/padding.cpp
    ${NIR_SRC}/shaper/scheduler.cpp
    ${NIR_SRC}/shaper/cover.cpp
)
add_library(nir::common ALIAS nir_common)

target_include_directories(nir_common PUBLIC ${PROJECT_SOURCE_DIR}/include)
target_link_libraries(nir_common PUBLIC OpenSSL::SSL OpenSSL::Crypto)
target_compile_definitions(nir_common PUBLIC NIR_VERSION="${PROJECT_VERSION}")

nir_target_settings(nir_common)
