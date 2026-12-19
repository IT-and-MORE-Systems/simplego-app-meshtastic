# SPDX-License-Identifier: AGPL-3.0-only
# Copyright (c) 2026 IT and More Systems (SimpleGo)
cmake_minimum_required(VERSION 3.16)
project(simplego_app_meshtastic VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(MESH_CORE_BUILD_TESTS "Build the PC tests (needs Mbed TLS for the PSA crypto port)" ON)
set(MESH_CORE_MBEDTLS_TARBALL "" CACHE FILEPATH "Local copy of mbedtls-3.6.8.tar.bz2 (otherwise downloaded)")

# Meshtastic protobufs (GPL-3.0-only), generated with nanopb 0.4.9.3, plus the nanopb runtime (zlib).
file(GLOB MESHTASTIC_PB_SOURCES CONFIGURE_DEPENDS
     ${CMAKE_CURRENT_SOURCE_DIR}/third_party/meshtastic-protobufs-nanopb/meshtastic/*.pb.c)
add_library(meshtastic_pb STATIC
    ${MESHTASTIC_PB_SOURCES}
    third_party/nanopb/pb_common.c
    third_party/nanopb/pb_encode.c
    third_party/nanopb/pb_decode.c)
target_include_directories(meshtastic_pb PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nanopb
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/meshtastic-protobufs-nanopb)

# mesh_core (AGPL-3.0)
add_library(mesh_core STATIC
    mesh_core/src/mc_aes.c
    mesh_core/src/mc_airtime.c
    mesh_core/src/mc_channel.c
    mesh_core/src/mc_common.c
    mesh_core/src/mc_header.c
    mesh_core/src/mc_nodes.c
    mesh_core/src/mc_payload.c
    mesh_core/src/mc_pki.c
    mesh_core/src/mc_region.c
    mesh_core/src/mc_router.c)
target_include_directories(mesh_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/mesh_core/include)
target_link_libraries(mesh_core PUBLIC meshtastic_pb)
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(mesh_core PRIVATE -Wall -Wextra -Wshadow -Wconversion -Wno-sign-conversion)
endif()

if(MESH_CORE_BUILD_TESTS)
    include(FetchContent)
    set(ENABLE_PROGRAMS OFF CACHE BOOL "" FORCE)
    set(ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(MBEDTLS_FATAL_WARNINGS OFF CACHE BOOL "" FORCE)
    if(MESH_CORE_MBEDTLS_TARBALL)
        set(_mbedtls_url ${MESH_CORE_MBEDTLS_TARBALL})
    else()
        set(_mbedtls_url https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-3.6.8/mbedtls-3.6.8.tar.bz2)
    endif()
    FetchContent_Declare(mbedtls
        URL ${_mbedtls_url}
        URL_HASH SHA256=bc54b818e87f49c0b3281dd85d24adaede0e63b4e822e3fbd49c005a38b9595b
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(mbedtls)

    add_library(mc_crypto_psa STATIC ports/psa/mc_crypto_psa.c)
    target_include_directories(mc_crypto_psa PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/ports/psa)
    target_link_libraries(mc_crypto_psa PUBLIC mesh_core mbedcrypto)

    enable_testing()
    add_executable(mesh_core_tests
        tests/test_main.c
        tests/test_util.c
        tests/fake_radio.c
        tests/test_header.c
        tests/test_channel.c
        tests/test_pki.c
        tests/test_payload.c
        tests/test_region.c
        tests/test_airtime.c
        tests/test_router.c)
    target_include_directories(mesh_core_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(mesh_core_tests PRIVATE mesh_core mc_crypto_psa)
    add_test(NAME mesh_core_tests COMMAND mesh_core_tests)
endif()
