#pragma once
/**
 * @file astrosim_engine_link.hpp
 * @brief AstroSimEngineLink: node that receives the aircraft state from the physics engine.
 */
#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node.hpp>

#include "bindings/astrosim_state.hpp"
#include "bindings/link_core.hpp"

namespace astrosim::bindings {

/// @brief Subscribes to the physics engine State stream and emits `state_received` / `connection_changed`.
class AstroSimEngineLink : public godot::Node {
  GDCLASS(AstroSimEngineLink, godot::Node)

 public:
  AstroSimEngineLink() : core_(display::kEnginePort) {}

  void _ready() override;
  /// @brief Start (or restart) connecting to the engine.
  void start();
  /// @brief Stop connecting and close the socket.
  void stop();
  /// @brief Handle incoming data now (needed in MANUAL mode).
  void poll();
  /// @brief True while State packets are arriving.
  bool is_connected_to_engine() const { return core_.connected(); }
  /// @brief Most recent state, or null before the first.
  godot::Ref<AstroSimState> get_latest_state() const { return core_.latest(); }

 protected:
  static void _bind_methods();

  ASTRO_LINK_ACCESSORS()

 private:
  LinkCore<display::EngineSession, AstroSimState> core_;
};

}  // namespace astrosim::bindings

VARIANT_ENUM_CAST(astrosim::bindings::AstroSimEngineLink::PollMode)
