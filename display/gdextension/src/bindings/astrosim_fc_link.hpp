#pragma once
/**
 * @file astrosim_fc_link.hpp
 * @brief AstroSimFcLink: node that receives the aircraft state from the flight computer.
 */
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node.hpp>

#include "bindings/astrosim_fc_telemetry.hpp"
#include "bindings/link_core.hpp"

namespace astrosim::bindings {

/// @brief Subscribes to the flight computer telemetry stream and emits `telemetry_received` / `connection_changed`.
class AstroSimFcLink : public godot::Node {
  GDCLASS(AstroSimFcLink, godot::Node)

 public:
  AstroSimFcLink() : core_(proto::fc_wire::kDefaultPort) {}

  void _ready() override;
  /// @brief Start (or restart) connecting to the flight computer.
  void start();
  /// @brief Stop connecting and close the socket.
  void stop();
  /// @brief Handle incoming data now (needed in MANUAL mode).
  void poll();
  /// @brief True while telemetry packets are arriving.
  bool is_connected_to_fc() const { return core_.connected(); }
  /// @brief Most recent telemetry, or null before the first.
  godot::Ref<AstroSimFcTelemetry> get_latest_telemetry() const { return core_.latest(); }

 protected:
  static void _bind_methods();

  ASTRO_LINK_ACCESSORS()

 private:
  LinkCore<display::FcSession, AstroSimFcTelemetry> core_;
};

}  // namespace astrosim::bindings

VARIANT_ENUM_CAST(astrosim::bindings::AstroSimFcLink::PollMode)
