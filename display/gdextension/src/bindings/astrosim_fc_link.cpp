#include "bindings/astrosim_fc_link.hpp"

#include <godot_cpp/core/class_db.hpp>

#include "bindings/properties.hpp"

namespace astrosim::bindings {

void AstroSimFcLink::_ready() {
  apply_poll_mode();
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  if (autostart_) start();
}

void AstroSimFcLink::start() {
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  core_.start();
}

void AstroSimFcLink::stop() {
  if (core_.stop()) emit_signal("connection_changed", false);
}

void AstroSimFcLink::poll() {
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  const auto r = core_.poll();
  if (r.connection_changed) emit_signal("connection_changed", r.connected);
  if (r.state.is_valid()) emit_signal("telemetry_received", r.state);
}

void AstroSimFcLink::_bind_methods() {
  using godot::Variant;
  ASTRO_LINK_BIND_COMMON(AstroSimFcLink);
  godot::ClassDB::bind_method(godot::D_METHOD("is_connected_to_fc"), &AstroSimFcLink::is_connected_to_fc);
  godot::ClassDB::bind_method(godot::D_METHOD("get_latest_telemetry"), &AstroSimFcLink::get_latest_telemetry);
  ADD_SIGNAL(godot::MethodInfo(
      "telemetry_received",
      godot::PropertyInfo(Variant::OBJECT, "telemetry", godot::PROPERTY_HINT_RESOURCE_TYPE, "AstroSimFcTelemetry")));
  ADD_SIGNAL(godot::MethodInfo("connection_changed", godot::PropertyInfo(Variant::BOOL, "connected")));
}

}  // namespace astrosim::bindings
