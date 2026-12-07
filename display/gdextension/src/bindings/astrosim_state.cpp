#include "bindings/astrosim_state.hpp"

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "bindings/convert.hpp"
#include "bindings/properties.hpp"

namespace astrosim::bindings {

using godot::Basis;
using godot::Quaternion;
using godot::Ref;
using godot::Transform3D;
using godot::Vector3;

Ref<AstroSimState> AstroSimState::from_message(const Msg& msg, std::uint32_t seq) {
  Ref<AstroSimState> out;
  out.instantiate();
  out->state_ = display::toDisplay(msg, seq);
  return out;
}

Ref<AstroSimState> AstroSimState::decode(const godot::PackedByteArray& data) {
  const auto decoded = display::EngineTraits::decode(asBytes(data));
  if (decoded.kind != display::EngineTraits::Decoded::Kind::Message) {
    godot::UtilityFunctions::push_warning("AstroSimState.decode: not a valid State datagram");
    return {};
  }
  Ref<AstroSimState> out = from_message(decoded.msg, decoded.seq);
  if (!out->is_valid()) {
    godot::UtilityFunctions::push_warning("AstroSimState.decode: State contains non-finite values");
    return {};
  }
  return out;
}

Transform3D AstroSimState::get_transform() const {
  return Transform3D(get_basis(), get_position());
}
Vector3 AstroSimState::get_position() const {
  return toGodot(state_.position);
}
Basis AstroSimState::get_basis() const {
  return Basis(get_quaternion());
}
Quaternion AstroSimState::get_quaternion() const {
  return toGodot(state_.rotation);
}
Vector3 AstroSimState::get_linear_velocity() const {
  return toGodot(state_.linear_velocity);
}
Vector3 AstroSimState::get_angular_velocity_local() const {
  return toGodot(state_.angular_velocity_local);
}
Vector3 AstroSimState::get_angular_velocity() const {
  return toGodot(state_.angular_velocity);
}
godot::PackedFloat32Array AstroSimState::get_motor_speeds() const {
  return toPacked(state_.motor_speeds);
}
double AstroSimState::get_sim_time() const {
  return state_.sim_time;
}
int64_t AstroSimState::get_seq() const {
  return state_.seq;
}
int64_t AstroSimState::get_echo_seq() const {
  return state_.echo_seq;
}
bool AstroSimState::get_engine_ok() const {
  return state_.engine_ok;
}
bool AstroSimState::get_control_active() const {
  return state_.control_active;
}
bool AstroSimState::get_deadman_tripped() const {
  return state_.deadman_tripped;
}

void AstroSimState::_bind_methods() {
  using godot::Variant;
  godot::ClassDB::bind_static_method("AstroSimState", godot::D_METHOD("decode", "data"), &AstroSimState::decode);
  ASTRO_RO_PROP(AstroSimState, Variant::TRANSFORM3D, transform);
  ASTRO_RO_PROP(AstroSimState, Variant::VECTOR3, position);
  ASTRO_RO_PROP(AstroSimState, Variant::BASIS, basis);
  ASTRO_RO_PROP(AstroSimState, Variant::QUATERNION, quaternion);
  ASTRO_RO_PROP(AstroSimState, Variant::VECTOR3, linear_velocity);
  ASTRO_RO_PROP(AstroSimState, Variant::VECTOR3, angular_velocity_local);
  ASTRO_RO_PROP(AstroSimState, Variant::VECTOR3, angular_velocity);
  ASTRO_RO_PROP(AstroSimState, Variant::PACKED_FLOAT32_ARRAY, motor_speeds);
  ASTRO_RO_PROP(AstroSimState, Variant::FLOAT, sim_time);
  ASTRO_RO_PROP(AstroSimState, Variant::INT, seq);
  ASTRO_RO_PROP(AstroSimState, Variant::INT, echo_seq);
  ASTRO_RO_PROP(AstroSimState, Variant::BOOL, engine_ok);
  ASTRO_RO_PROP(AstroSimState, Variant::BOOL, control_active);
  ASTRO_RO_PROP(AstroSimState, Variant::BOOL, deadman_tripped);
}

}  // namespace astrosim::bindings
