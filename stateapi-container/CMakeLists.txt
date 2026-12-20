cmake_minimum_required(VERSION 3.20)
project(astrosim_stateapi_container LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(ASTROSIM_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(ASTROSIM_STATEAPI_CONTAINER_BUILD_TESTS "Build the stateapi-container tests and those of shared/stateapi" ON)

# Applied before add_subdirectory so the whole tree is sanitized the same way.
if(ASTROSIM_SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined)
  add_link_options(-fsanitize=address,undefined)
endif()

if(ASTROSIM_STATEAPI_CONTAINER_BUILD_TESTS)
  enable_testing()
  set(ASTROSIM_STATEAPI_BUILD_TESTS ON CACHE BOOL "" FORCE)
else()
  set(ASTROSIM_STATEAPI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
endif()
# The log library's own tests run in its own build; here it is only a dependency.
set(ASTROSIM_LOG_BUILD_TESTS OFF CACHE BOOL "" FORCE)

add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../shared/log shared/log)
add_subdirectory(${CMAKE_CURRENT_SOURCE_DIR}/../shared/stateapi shared/stateapi)
find_package(Threads REQUIRED)

add_library(astrosim_stateapi_config STATIC src/config.cpp)
target_include_directories(astrosim_stateapi_config PUBLIC src)
target_link_libraries(astrosim_stateapi_config PUBLIC astrosim::stateapi astrosim::log)
astrosim_stateapi_configure(astrosim_stateapi_config)

set(ASTROSIM_STATEAPI_VERSION "dev" CACHE STRING "Version reported in the startup log line")

# POSIX-only (container-only): signals are handled with sigwait.
add_executable(astrosim-stateapi src/main.cpp)
target_link_libraries(astrosim-stateapi PRIVATE astrosim_stateapi_config astrosim::stateapi_server astrosim::log
  Threads::Threads)
target_compile_definitions(astrosim-stateapi PRIVATE ASTROSIM_STATEAPI_VERSION="${ASTROSIM_STATEAPI_VERSION}")
astrosim_stateapi_configure(astrosim-stateapi)

include(GNUInstallDirs)
install(TARGETS astrosim-stateapi RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(ASTROSIM_STATEAPI_CONTAINER_BUILD_TESTS)
  # shared/stateapi found or fetched GoogleTest in its own directory scope; imported targets do not leak out of it.
  if(NOT TARGET GTest::gtest_main)
    find_package(GTest REQUIRED)
  endif()
  include(GoogleTest)
  add_executable(test_config tests/test_config.cpp)
  target_link_libraries(test_config PRIVATE astrosim_stateapi_config GTest::gtest_main)
  astrosim_stateapi_configure(test_config)
  gtest_discover_tests(test_config)
endif()
