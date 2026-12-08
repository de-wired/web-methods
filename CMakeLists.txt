cmake_minimum_required(VERSION 3.20)

include(FetchContent)

function(add_external_subproject name)
    set(root "${CMAKE_CURRENT_SOURCE_DIR}/external/${name}")
    if(NOT EXISTS "${root}/CMakeLists.txt")
        message(FATAL_ERROR "Missing external dependency: ${name} (${root})")
    endif()
    message(STATUS "Adding external subproject: ${name}")
    add_subdirectory("${root}" "external_build/${name}" EXCLUDE_FROM_ALL)
endfunction()

project(web_methods VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(OPENSSL_ROOT_DIR "C:/msys64/mingw64")
set(QUIC_OPENSSL_ROOT_DIR "C:/msys64/mingw64")

set(MSQUIC_HEADERS "${CMAKE_CURRENT_SOURCE_DIR}/external/msquic/src/inc")
set(QUIC_TLS_LIB "openssl" CACHE STRING "" FORCE)
set(QUIC_USE_EXTERNAL_OPENSSL ON CACHE BOOL "" FORCE)
set(QUIC_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(QUIC_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(WTF_USE_EXTERNAL_MSQUIC ON CACHE BOOL "Don't build MsQuic tools" FORCE)

find_package(OpenSSL REQUIRED COMPONENTS SSL Crypto)

FetchContent_Declare(
        msquic
        SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/msquic"
        BINARY_DIR "${CMAKE_CURRENT_BINARY_DIR}/external_build/msquic"
        OVERRIDE_FIND_PACKAGE
        EXCLUDE_FROM_ALL
)

FetchContent_MakeAvailable(msquic)
target_include_directories(msquic INTERFACE
        $<BUILD_INTERFACE:${MSQUIC_HEADERS}>
)

add_external_subproject(libwtf)

add_library(web_methods STATIC
        src/server_socket.cpp
        src/client_event.cpp
        src/web_methods/tls.cpp
)

target_include_directories(web_methods PUBLIC include)

target_link_libraries(web_methods PUBLIC
        WebTransport::wtf
)

target_link_libraries(web_methods PRIVATE
        OpenSSL::Crypto
        msquic
)

if (WIN32)
    target_link_libraries(web_methods PRIVATE ws2_32)
endif()

add_subdirectory(samples)
