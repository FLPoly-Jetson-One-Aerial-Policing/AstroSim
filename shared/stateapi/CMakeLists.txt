cmake_minimum_required(VERSION 3.16)
project(astrosim_stateapi LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
  set(_astrosim_stateapi_top_level ON)
else()
  set(_astrosim_stateapi_top_level OFF)
endif()

option(ASTROSIM_STATEAPI_BUILD_TESTS "Build the astrosim_stateapi tests" ${_astrosim_stateapi_top_level})
option(ASTROSIM_STATEAPI_BUILD_SERVER "Build the server library (the display extension only needs the client)" ON)
option(ASTROSIM_SANITIZE "Build with AddressSanitizer and UBSan (GCC/Clang)" OFF)

# Warnings and sanitizers apply to this project's own targets only.
function(astrosim_stateapi_configure target)
  if(MSVC)
    target_compile_options(${target} PRIVATE /W4 /WX)
  else()
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    if(ASTROSIM_SANITIZE)
      target_compile_options(${target} PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
      target_link_options(${target} PRIVATE -fsanitize=address,undefined)
    endif()
  endif()
endfunction()

# nlohmann/json: a parent project may already provide the target.
if(NOT TARGET nlohmann_json::nlohmann_json)
  include(FetchContent)
  FetchContent_Declare(nlohmann_json
    URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
    URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(nlohmann_json)
endif()

# The message kinds come from the schema; the C++ for them is generated into the build directory.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)

set(_stateapi_schema ${CMAKE_CURRENT_SOURCE_DIR}/schema/kinds.toml)
set(_stateapi_generator ${CMAKE_CURRENT_SOURCE_DIR}/codegen/generate.py)
set(_stateapi_generated_root ${CMAKE_CURRENT_BINARY_DIR}/generated)
set(_stateapi_generated_dir ${_stateapi_generated_root}/astrosim/stateapi/generated)
file(GLOB _stateapi_codegen_sources CONFIGURE_DEPENDS
  ${CMAKE_CURRENT_SOURCE_DIR}/codegen/astrosim_stateapi_codegen/*.py)

add_custom_command(
  OUTPUT ${_stateapi_generated_dir}/kinds.hpp ${_stateapi_generated_dir}/kinds.cpp
  COMMAND ${Python3_EXECUTABLE} -I ${_stateapi_generator}
          --schema ${_stateapi_schema} --cpp-out ${_stateapi_generated_root}
  DEPENDS ${_stateapi_schema} ${_stateapi_generator} ${_stateapi_codegen_sources}
  COMMENT "Generating the state API C++ from kinds.toml"
  VERBATIM)

# cpp-httplib: header-only here, without its optional OpenSSL, zlib, brotli and zstd.
if(NOT TARGET httplib::httplib)
  include(FetchContent)
  set(HTTPLIB_USE_OPENSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_WOLFSSL_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_MBEDTLS_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZLIB_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_BROTLI_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_USE_ZSTD_IF_AVAILABLE OFF CACHE BOOL "" FORCE)
  set(HTTPLIB_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.69.0.tar.gz
    URL_HASH SHA256=b3c60c5bc4c86dfa5b84281229d31c5ac975bc1b99707104fa912f9982e342f1
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(httplib)
endif()

find_package(Threads REQUIRED)

add_library(astrosim_stateapi
  src/wire.cpp
  src/store.cpp
  src/version.cpp
  src/client.cpp
  ${_stateapi_generated_dir}/kinds.cpp)
add_library(astrosim::stateapi ALIAS astrosim_stateapi)
target_include_directories(astrosim_stateapi PUBLIC include ${_stateapi_generated_root})
target_compile_features(astrosim_stateapi PUBLIC cxx_std_20)
target_link_libraries(astrosim_stateapi
  PUBLIC nlohmann_json::nlohmann_json
  PRIVATE httplib::httplib Threads::Threads)
if(WIN32)
  target_link_libraries(astrosim_stateapi PRIVATE ws2_32)
endif()
astrosim_stateapi_configure(astrosim_stateapi)

if(ASTROSIM_STATEAPI_BUILD_SERVER)
  # Logging for accepted changes. Only the server uses it: the client library stays free of <format> (GCC 11).
  if(NOT TARGET astrosim::log)
    add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../log shared/log)
  endif()

  add_library(astrosim_stateapi_server src/server.cpp)
  add_library(astrosim::stateapi_server ALIAS astrosim_stateapi_server)
  target_include_directories(astrosim_stateapi_server PUBLIC include)
  target_compile_features(astrosim_stateapi_server PUBLIC cxx_std_20)
  target_link_libraries(astrosim_stateapi_server
    PUBLIC astrosim::stateapi
    PRIVATE astrosim::log httplib::httplib Threads::Threads)
  if(WIN32)
    target_link_libraries(astrosim_stateapi_server PRIVATE ws2_32)
  endif()
  astrosim_stateapi_configure(astrosim_stateapi_server)
endif()

if(ASTROSIM_STATEAPI_BUILD_TESTS)
  if(NOT ASTROSIM_STATEAPI_BUILD_SERVER)
    message(FATAL_ERROR "ASTROSIM_STATEAPI_BUILD_TESTS needs ASTROSIM_STATEAPI_BUILD_SERVER")
  endif()
  enable_testing()
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(googletest)
  endif()
  include(GoogleTest)

  add_executable(astrosim_stateapi_tests
    tests/test_generated.cpp
    tests/test_wire.cpp
    tests/test_store.cpp
    tests/test_version.cpp
    tests/test_server.cpp
    tests/test_client.cpp)
  target_link_libraries(astrosim_stateapi_tests PRIVATE astrosim::stateapi astrosim::stateapi_server
    httplib::httplib Threads::Threads GTest::gtest_main)
  target_compile_definitions(astrosim_stateapi_tests PRIVATE
    GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/testdata")
  astrosim_stateapi_configure(astrosim_stateapi_tests)
  gtest_discover_tests(astrosim_stateapi_tests)
endif()
