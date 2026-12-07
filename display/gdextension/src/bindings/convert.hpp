#pragma once
/**
 * @file convert.hpp
 * @brief Conversions between the Godot-free core types and godot-cpp types.
 */
#include <array>
#include <cstddef>
#include <span>
#include <vector>

#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/quaternion.hpp>
#include <godot_cpp/variant/vector3.hpp>

#include "core/frames.hpp"

namespace astrosim::bindings {

/// @brief Core vector to Godot vector.
inline godot::Vector3 toGodot(const display::Vec3& v) {
  return godot::Vector3(static_cast<real_t>(v.x), static_cast<real_t>(v.y), static_cast<real_t>(v.z));
}

/// @brief Core quaternion to Godot quaternion.
inline godot::Quaternion toGodot(const display::Quat& q) {
  return godot::Quaternion(static_cast<real_t>(q.x), static_cast<real_t>(q.y), static_cast<real_t>(q.z),
                           static_cast<real_t>(q.w));
}

/// @brief Float array to PackedFloat32Array.
template <std::size_t N>
godot::PackedFloat32Array toPacked(const std::array<float, N>& a) {
  godot::PackedFloat32Array out;
  out.resize(static_cast<int64_t>(N));
  for (std::size_t i = 0; i < N; ++i) {
    out.set(static_cast<int64_t>(i), a[i]);
  }
  return out;
}

/// @brief View a PackedByteArray as core bytes (valid while the array lives and is unchanged).
inline std::span<const std::byte> asBytes(const godot::PackedByteArray& a) {
  return {reinterpret_cast<const std::byte*>(a.ptr()), static_cast<std::size_t>(a.size())};
}

/// @brief Core byte vector to PackedByteArray.
inline godot::PackedByteArray toPacked(const std::vector<std::byte>& v) {
  godot::PackedByteArray out;
  out.resize(static_cast<int64_t>(v.size()));
  for (std::size_t i = 0; i < v.size(); ++i) {
    out.set(static_cast<int64_t>(i), static_cast<uint8_t>(v[i]));
  }
  return out;
}

}  // namespace astrosim::bindings
