cmake_minimum_required(VERSION 3.20)
project(astrosim_display LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ASTROSIM_DISPLAY_BUILD_EXTENSION "Build the Godot GDExtension (needs godot-cpp)" ON)
option(ASTROSIM_DISPLAY_BUILD_TESTS "Build the display core tests" ON)
option(ASTROSIM_SANITIZE "Build with AddressSanitizer and UBSan (GCC/Clang)" OFF)

# The static libraries below are linked into a shared GDExtension library.
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# MUST match the MSVC runtime godot-cpp is built with (static CRT, as godot-cpp defaults to), or linking fails.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(ASTROSIM_PROTO_BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../shared/proto shared/proto)

if(ASTROSIM_DISPLAY_BUILD_EXTENSION)
  # The extension talks to the state API through its client library. Added after CMAKE_MSVC_RUNTIME_LIBRARY above, so
  # its fetched dependencies (cpp-httplib, nlohmann/json) use the same static CRT.
  set(ASTROSIM_STATEAPI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(ASTROSIM_STATEAPI_BUILD_SERVER OFF CACHE BOOL "" FORCE)
  add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../../shared/stateapi shared/stateapi)
endif()

add_library(astrosim_display_core STATIC
  src/core/frames.cpp
  src/core/engine_state.cpp
  src/core/fc_state.cpp
  src/core/session.cpp)
add_library(astrosim::display_core ALIAS astrosim_display_core)
target_include_directories(astrosim_display_core PUBLIC src)
target_link_libraries(astrosim_display_core PUBLIC astrosim::proto)
astrosim_proto_configure(astrosim_display_core)

if(ASTROSIM_DISPLAY_BUILD_TESTS)
  enable_testing()
  find_package(GTest QUIET)
  if(NOT GTest_FOUND)
    include(FetchContent)
    set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
    # Static CRT on MSVC (see CMAKE_MSVC_RUNTIME_LIBRARY above), so gtest must not use the shared one.
    set(gtest_force_shared_crt OFF CACHE BOOL "" FORCE)
    FetchContent_Declare(googletest
      URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
      DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
    FetchContent_MakeAvailable(googletest)
  endif()
  include(GoogleTest)

  add_executable(astrosim_display_tests
    tests/test_frames.cpp
    tests/test_engine_state.cpp
    tests/test_fc_state.cpp
    tests/test_session.cpp)
  target_link_libraries(astrosim_display_tests PRIVATE astrosim::display_core GTest::gtest_main)
  target_compile_definitions(astrosim_display_tests PRIVATE
    GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../../shared/proto/testdata")
  astrosim_proto_configure(astrosim_display_tests)
  gtest_discover_tests(astrosim_display_tests)
endif()

if(ASTROSIM_DISPLAY_BUILD_EXTENSION)
  include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/extension.cmake)
endif()
