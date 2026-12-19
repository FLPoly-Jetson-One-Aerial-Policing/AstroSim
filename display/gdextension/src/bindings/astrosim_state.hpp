#pragma once
/**
 * @file astrosim_state.hpp
 * @brief AstroSimState: read-only snapshot of the aircraft state from the physics engine.
 */
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/transform3d.hpp>

#include "core/engine_state.hpp"
#include "core/session.hpp"

namespace astrosim::bindings {

/// @brief Immutable aircraft snapshot in Godot frames, exposed to scripts as read-only properties.
class AstroSimState : public godot::RefCounted {
  GDCLASS(AstroSimState, godot::RefCounted)

 public:
  /// @brief Session message type this wrapper is built from (used by the link template).
  using Msg = proto::StateMsg;

  /// @brief Build a wrapper from a decoded message.
  static godot::Ref<AstroSimState> from_message(const Msg& msg, std::uint32_t seq);
  /// @brief Whether all values are finite (non-finite states are never delivered).
  bool is_valid() const { return state_.finite(); }

  /// @brief Decode a raw State datagram; null (and a warning) if invalid or not a State.
  static godot::Ref<AstroSimState> decode(const godot::PackedByteArray& data);

  godot::Transform3D get_transform() const;
  godot::Vector3 get_position() const;
  godot::Basis get_basis() const;
  godot::Quaternion get_quaternion() const;
  godot::Vector3 get_linear_velocity() const;
  godot::Vector3 get_angular_velocity_local() const;
  godot::Vector3 get_angular_velocity() const;
  godot::PackedFloat32Array get_motor_speeds() const;
  double get_sim_time() const;
  int64_t get_seq() const;
  int64_t get_echo_seq() const;
  bool get_engine_ok() const;
  bool get_control_active() const;
  bool get_deadman_tripped() const;

 protected:
  static void _bind_methods();

 private:
  display::DisplayState state_;
};

}  // namespace astrosim::bindings
