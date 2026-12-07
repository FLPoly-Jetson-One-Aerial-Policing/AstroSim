#include "bindings/astrosim_engine_link.hpp"

#include <godot_cpp/core/class_db.hpp>

#include "bindings/properties.hpp"

namespace astrosim::bindings {

void AstroSimEngineLink::_ready() {
  apply_poll_mode();
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  if (autostart_) start();
}

void AstroSimEngineLink::start() {
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  core_.start();
}

void AstroSimEngineLink::stop() {
  if (core_.stop()) emit_signal("connection_changed", false);
}

void AstroSimEngineLink::poll() {
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  const auto r = core_.poll();
  if (r.connection_changed) emit_signal("connection_changed", r.connected);
  if (r.state.is_valid()) emit_signal("state_received", r.state);
}

void AstroSimEngineLink::_bind_methods() {
  using godot::Variant;
  ASTRO_LINK_BIND_COMMON(AstroSimEngineLink);
  godot::ClassDB::bind_method(godot::D_METHOD("is_connected_to_engine"), &AstroSimEngineLink::is_connected_to_engine);
  godot::ClassDB::bind_method(godot::D_METHOD("get_latest_state"), &AstroSimEngineLink::get_latest_state);
  ADD_SIGNAL(godot::MethodInfo(
      "state_received",
      godot::PropertyInfo(Variant::OBJECT, "state", godot::PROPERTY_HINT_RESOURCE_TYPE, "AstroSimState")));
  ADD_SIGNAL(godot::MethodInfo("connection_changed", godot::PropertyInfo(Variant::BOOL, "connected")));
}

}  // namespace astrosim::bindings
