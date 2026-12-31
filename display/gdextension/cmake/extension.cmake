# Builds the Godot GDExtension (astrosim_gd). Included from ../CMakeLists.txt when ASTROSIM_DISPLAY_BUILD_EXTENSION=ON.
#
# godot-cpp builds ONE flavour per configure, chosen by GODOTCPP_TARGET (template_debug | template_release), not by
# the build configuration. So even with Visual Studio, configure once per flavour (see CMakePresets.json).

set(GODOTCPP_TARGET "template_debug" CACHE STRING "godot-cpp target: template_debug or template_release")
if(NOT GODOTCPP_TARGET MATCHES "^template_(debug|release)$")
  message(FATAL_ERROR "GODOTCPP_TARGET must be template_debug or template_release (got '${GODOTCPP_TARGET}')")
endif()

# The core uses std::variant, std::vector and friends, so exceptions stay on (godot-cpp turns them off by default and
# propagates -fno-exceptions to dependants). Mark godot-cpp headers SYSTEM so our -Werror does not trip on them.
set(GODOTCPP_DISABLE_EXCEPTIONS OFF CACHE BOOL "" FORCE)
set(GODOTCPP_SYSTEM_HEADERS ON CACHE BOOL "" FORCE)
set(GODOTCPP_PRECISION "single" CACHE STRING "" FORCE)

# Pinned to the commit the godot-4.5-stable tag points at, by URL and SHA-256. A fixed archive has no update step, so a
# build tree restored from the CI cache is reused as is instead of being re-fetched and rebuilt.
include(FetchContent)
FetchContent_Declare(godot-cpp
  URL https://github.com/godotengine/godot-cpp/archive/e83fd0904c13356ed1d4c3d09f8bb9132bdc6b77.tar.gz
  URL_HASH SHA256=d4c03daf46c8bef4544614182b0762c3e32789151c7f8f44e8eb2053d5cddeba
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(godot-cpp)

# The state API's Godot classes (Resources per settings section, typed requests and signals) are generated from the
# schema into the build directory, never committed.
find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
set(_stateapi_dir ${CMAKE_CURRENT_SOURCE_DIR}/../../shared/stateapi)
set(_godot_gen_dir ${CMAKE_CURRENT_BINARY_DIR}/godot_gen)
file(GLOB _stateapi_codegen_sources CONFIGURE_DEPENDS ${_stateapi_dir}/codegen/astrosim_stateapi_codegen/*.py)
set(_godot_gen_outputs
  ${_godot_gen_dir}/state_resources.hpp
  ${_godot_gen_dir}/state_resources.cpp
  ${_godot_gen_dir}/state_link_methods.inc
  ${_godot_gen_dir}/state_link_gen.cpp)
add_custom_command(
  OUTPUT ${_godot_gen_outputs}
  COMMAND ${Python3_EXECUTABLE} -I ${_stateapi_dir}/codegen/generate.py
          --schema ${_stateapi_dir}/schema/kinds.toml --godot-out ${_godot_gen_dir}
  DEPENDS ${_stateapi_dir}/schema/kinds.toml ${_stateapi_dir}/codegen/generate.py ${_stateapi_codegen_sources}
  COMMENT "Generating the Godot state API classes from kinds.toml"
  VERBATIM)

add_library(astrosim_gd SHARED
  src/bindings/register_types.cpp
  src/bindings/astrosim_state.cpp
  src/bindings/astrosim_fc_telemetry.cpp
  src/bindings/astrosim_engine_link.cpp
  src/bindings/astrosim_fc_link.cpp
  src/bindings/astrosim_aircraft.cpp
  src/bindings/astrosim_state_link.cpp
  ${_godot_gen_outputs})
target_include_directories(astrosim_gd PRIVATE src ${_godot_gen_dir})
target_link_libraries(astrosim_gd PRIVATE astrosim::display_core astrosim::stateapi godot-cpp)
astrosim_proto_configure(astrosim_gd)
if(MSVC)
  # ASTRO_RW_PROP uses __VA_OPT__, which MSVC only supports with its conforming preprocessor.
  target_compile_options(astrosim_gd PRIVATE /Zc:preprocessor)
endif()

# godot-cpp names its own library with the platform/target/arch suffix; reuse it for ours.
get_target_property(_gd_suffix godot-cpp GODOTCPP_SUFFIX)
if(WIN32)
  set(_gd_prefix "")
else()
  set(_gd_prefix "lib")
endif()
set_target_properties(astrosim_gd PROPERTIES
  PREFIX "${_gd_prefix}"
  OUTPUT_NAME "astrosim${_gd_suffix}")

# Normalize install() destinations (CMake 3.31+) and silence the policy warning.
if(POLICY CMP0177)
  cmake_policy(SET CMP0177 NEW)
endif()
# Every Godot project in the repository that uses the add-on. The variable is not named ASTROSIM_ADDON_DIR any more
# because build trees, including the ones CI restores, still cache that one with the old path.
set(_display_dir ${CMAKE_CURRENT_SOURCE_DIR}/..)
set(ASTROSIM_ADDON_DIRS "${_display_dir}/godot-test/addons/astrosim;${_display_dir}/app/addons/astrosim"
  CACHE STRING "Add-on folders that `cmake --install` fills")
# The .gdextension files are committed in godot-test only; the other projects get copies.
set(_addon_source_dir ${_display_dir}/godot-test/addons/astrosim)
foreach(_addon_dir IN LISTS ASTROSIM_ADDON_DIRS)
  # No ARCHIVE destination: the Windows import library (.lib/.exp) and the PDB do not belong in the addon.
  install(TARGETS astrosim_gd
    RUNTIME DESTINATION "${_addon_dir}/bin"
    LIBRARY DESTINATION "${_addon_dir}/bin")
  # On godot-test itself the source and destination are the same file, which CMake leaves alone.
  install(FILES ${_addon_source_dir}/astrosim.gdextension ${_addon_source_dir}/astrosim.gdextension.uid
    DESTINATION "${_addon_dir}")
endforeach()
