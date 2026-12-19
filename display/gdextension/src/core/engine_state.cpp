#include "core/engine_state.hpp"

#include <algorithm>
#include <cmath>

namespace astrosim::display {

bool DisplayState::finite() const {
  return std::isfinite(sim_time) && isFinite(position) && isFinite(rotation) && isFinite(linear_velocity) &&
         isFinite(angular_velocity_local) && isFinite(angular_velocity) &&
         std::all_of(motor_speeds.begin(), motor_speeds.end(), [](float v) { return std::isfinite(v); });
}

DisplayState toDisplay(const proto::StateMsg& msg, std::uint32_t seq) {
  DisplayState s;
  s.seq = seq;
  s.sim_time = msg.sim_time;
  s.position = enuToGodot(msg.pos[0], msg.pos[1], msg.pos[2]);
  s.rotation = enuQuatToGodot(msg.quat[0], msg.quat[1], msg.quat[2], msg.quat[3]);
  s.linear_velocity = enuToGodot(msg.vel[0], msg.vel[1], msg.vel[2]);
  s.angular_velocity_local = fluToGodotLocal(msg.ang_vel[0], msg.ang_vel[1], msg.ang_vel[2]);
  s.angular_velocity = rotate(s.rotation, s.angular_velocity_local);
  s.motor_speeds = msg.motor_speed;
  s.engine_ok = (msg.flags & proto::kEngineOk) != 0;
  s.control_active = (msg.flags & proto::kControlActive) != 0;
  s.deadman_tripped = (msg.flags & proto::kDeadmanTripped) != 0;
  s.echo_seq = msg.echo_seq;
  return s;
}

}  // namespace astrosim::display
