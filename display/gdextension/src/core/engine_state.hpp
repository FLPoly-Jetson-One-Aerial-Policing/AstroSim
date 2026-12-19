#pragma once
/**
 * @file engine_state.hpp
 * @brief Engine State message converted to Godot-ready display values.
 */
#include <array>
#include <cstdint>

#include "astrosim/proto/messages.hpp"
#include "core/frames.hpp"

namespace astrosim::display {

/// @brief Aircraft state from the physics engine, already in Godot frames.
struct DisplayState {
  std::uint32_t seq = 0;                                ///< Engine datagram sequence number.
  double sim_time = 0;                                  ///< Simulation time, s.
  Vec3 position;                                        ///< Position, m, Godot world.
  Quat rotation;                                        ///< Godot node rotation (local -Z is the aircraft nose).
  Vec3 linear_velocity;                                 ///< Velocity, m/s, Godot world.
  Vec3 angular_velocity_local;                          ///< Angular velocity, rad/s, Godot node local axes.
  Vec3 angular_velocity;                                ///< Angular velocity, rad/s, Godot world.
  std::array<float, proto::kNumMotors> motor_speeds{};  ///< Rotor speed, rad/s, protocol motor order.
  bool engine_ok = false;                               ///< Engine state is fresh.
  bool control_active = false;                          ///< A controller holds the lease.
  bool deadman_tripped = false;                         ///< Motors were zeroed because Control stopped.
  std::uint32_t echo_seq = 0;                           ///< Sequence of the last Control the engine applied.

  /// @brief Check every float and double field.
  /// @return True if all are finite.
  bool finite() const;
};

/**
 * @brief Convert an engine State message to display values.
 * @param msg Decoded State message.
 * @param seq Datagram sequence number.
 * @return The converted state.
 */
DisplayState toDisplay(const proto::StateMsg& msg, std::uint32_t seq);

}  // namespace astrosim::display
