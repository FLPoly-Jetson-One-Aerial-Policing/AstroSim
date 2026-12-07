#include "core/fc_state.hpp"

#include <numbers>

namespace astrosim::display {

namespace {

float toDeg(float rad) {
  return static_cast<float>(static_cast<double>(rad) * 180.0 / std::numbers::pi);
}

const char* modeName(proto::FlightMode m) {
  switch (m) {
    case proto::FlightMode::kGpsHold: return "gps_hold";
    case proto::FlightMode::kNoGpsHold: return "no_gps_hold";
  }
  return "unknown";
}

}  // namespace

DisplayFcTelemetry toDisplay(const proto::FcTelemetryMsg& msg, std::uint32_t seq) {
  DisplayFcTelemetry t;
  t.seq = seq;
  t.time_s = msg.time_s;
  t.connected = msg.connected;
  t.armed = msg.armed;
  t.mode_refused = msg.mode_refused;
  t.mode = static_cast<int>(msg.mode);
  t.mode_name = modeName(msg.mode);
  t.gps_fix = msg.gps_fix;
  t.gps_sats = msg.gps_sats;
  t.provenance = msg.provenance;
  t.warnings = msg.warnings;
  t.sensors_synthesized = (msg.provenance & proto::kSensorsSynthesized) != 0;
  t.pilot_spoofed = (msg.provenance & proto::kPilotSpoofed) != 0;
  t.warn_gps_lost = (msg.warnings & proto::kWarnGpsLost) != 0;
  t.warn_ekf_unhealthy = (msg.warnings & proto::kWarnEkfUnhealthy) != 0;
  t.warn_pilot_lost = (msg.warnings & proto::kWarnPilotLost) != 0;
  t.warn_low_battery = (msg.warnings & proto::kWarnLowBattery) != 0;
  t.warn_motor_failure = (msg.warnings & proto::kWarnMotorFailure) != 0;
  t.roll_deg = toDeg(msg.roll_rad);
  t.pitch_deg = toDeg(msg.pitch_rad);
  t.heading_deg = toDeg(msg.heading_rad);
  t.course_deg = toDeg(msg.course_rad);
  t.alt_msl_m = msg.alt_msl_m;
  t.alt_agl_m = msg.alt_agl_m;
  t.vspeed_mps = msg.vspeed_mps;
  t.ground_speed_mps = msg.ground_speed_mps;
  t.battery_pct = msg.battery_pct;
  t.battery_v = msg.battery_v;
  t.motors = msg.motors;
  return t;
}

}  // namespace astrosim::display
