#pragma once
/**
 * @file properties.hpp
 * @brief Small macros for binding getters as read-only / read-write Godot properties.
 */
#include <godot_cpp/core/class_db.hpp>

/// Bind `get_<name>()` and expose it as the read-only property `<name>`.
#define ASTRO_RO_PROP(Class, VariantType, name)                                   \
  godot::ClassDB::bind_method(godot::D_METHOD("get_" #name), &Class::get_##name); \
  ADD_PROPERTY(godot::PropertyInfo(VariantType, #name), "", "get_" #name)

/// Bind `set_<name>()` / `get_<name>()` and expose them as the property `<name>`.
#define ASTRO_RW_PROP(Class, VariantType, name, ...)                                       \
  godot::ClassDB::bind_method(godot::D_METHOD("set_" #name, "value"), &Class::set_##name); \
  godot::ClassDB::bind_method(godot::D_METHOD("get_" #name), &Class::get_##name);          \
  ADD_PROPERTY(godot::PropertyInfo(VariantType, #name __VA_OPT__(, ) __VA_ARGS__), "set_" #name, "get_" #name)
