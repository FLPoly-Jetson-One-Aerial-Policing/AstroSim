#pragma once
/**
 * @file register_types.hpp
 * @brief GDExtension entry point and class registration.
 */
#include <godot_cpp/godot.hpp>

namespace astrosim::bindings {

/// @brief Register every AstroSim class (called at MODULE_INITIALIZATION_LEVEL_SCENE).
void initialize(godot::ModuleInitializationLevel level);
/// @brief Counterpart of initialize().
void uninitialize(godot::ModuleInitializationLevel level);

}  // namespace astrosim::bindings
