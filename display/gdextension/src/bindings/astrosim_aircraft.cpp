#include "bindings/astrosim_aircraft.hpp"

#include <algorithm>

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/core/class_db.hpp>

#include "bindings/astrosim_engine_link.hpp"
#include "bindings/properties.hpp"

namespace astrosim::bindings {

using godot::Basis;
using godot::Quaternion;
using godot::Ref;
using godot::Transform3D;
using godot::Vector3;

void AstroSimAircraft::_ready() {
  set_process(!godot::Engine::get_singleton()->is_editor_hint());
}

void AstroSimAircraft::_process(double) {
  if (godot::Engine::get_singleton()->is_editor_hint() || link_.is_empty()) return;
  auto* link = godot::Object::cast_to<AstroSimEngineLink>(get_node_or_null(link_));
  if (link == nullptr) return;
  const Ref<AstroSimState> state = link->get_latest_state();
  if (state.is_null()) return;

  Vector3 position = state->get_position();
  Quaternion rotation = state->get_quaternion();
  if (extrapolate_) {
    const double age = std::clamp(link->get_latest_state_age(), 0.0, std::max(0.0, max_extrapolation_));
    position += state->get_linear_velocity() * static_cast<real_t>(age);
    const Vector3 w = state->get_angular_velocity();  // world axes
    const real_t angle = w.length() * static_cast<real_t>(age);
    if (angle > static_cast<real_t>(1e-9)) rotation = Quaternion(w.normalized(), angle) * rotation;
  }

  if (apply_rotation_) {
    const Basis basis = Basis(rotation.normalized()).scaled_local(get_scale());
    set_global_transform(Transform3D(basis, position));
  } else {
    set_global_position(position);
  }
}

void AstroSimAircraft::_bind_methods() {
  using godot::Variant;
  ASTRO_RW_PROP(AstroSimAircraft, Variant::NODE_PATH, link, godot::PROPERTY_HINT_NODE_PATH_VALID_TYPES,
                "AstroSimEngineLink");
  ASTRO_RW_PROP(AstroSimAircraft, Variant::BOOL, extrapolate);
  ASTRO_RW_PROP(AstroSimAircraft, Variant::FLOAT, max_extrapolation, godot::PROPERTY_HINT_RANGE,
                "0,0.5,0.005,suffix:s");
  ASTRO_RW_PROP(AstroSimAircraft, Variant::BOOL, apply_rotation);
}

}  // namespace astrosim::bindings
