#pragma once
/**
 * @file fc_state.hpp
 * @brief Flight computer telemetry converted to display values (degrees, booleans, mode name).
 */
#include <array>
#include <cstdint>

#include "astrosim/proto/fc_telemetry.hpp"

namespace astrosim::display {

/// @brief Flight computer telemetry in display units.
struct DisplayFcTelemetry {
  std::uint32_t seq = 0;                          ///< FC datagram sequence number.
  double time_s = 0;                              ///< Simulation time of the sensor frame, s.
  bool connected = false;                         ///< The FC adapter link is alive.
  bool armed = false;                             ///< Motors armed.
  bool mode_refused = false;                      ///< The requested flight mode was refused.
  int mode = 0;                                   ///< proto::FlightMode value.
  const char* mode_name = "";                     ///< "gps_hold" or "no_gps_hold" (static string).
  int gps_fix = 0;                                ///< proto::FcGpsFix value.
  int gps_sats = 0;                               ///< Satellites used.
  std::uint8_t provenance = 0;                    ///< Raw proto::FcProvenance mask.
  std::uint16_t warnings = 0;                     ///< Raw proto::FcWarning mask.
  bool sensors_synthesized = false;               ///< Sensors are synthesized from engine truth.
  bool pilot_spoofed = false;                     ///< Pilot input is a scripted spoof.
  bool warn_gps_lost = false;                     ///< GPS lost warning.
  bool warn_ekf_unhealthy = false;                ///< Estimator unhealthy warning.
  bool warn_pilot_lost = false;                   ///< Pilot input lost warning.
  bool warn_low_battery = false;                  ///< Low battery warning.
  bool warn_motor_failure = false;                ///< Motor failure warning.
  float roll_deg = 0;                             ///< Roll, degrees, right wing down positive.
  float pitch_deg = 0;                            ///< Pitch, degrees, nose up positive.
  float heading_deg = 0;                          ///< Heading, degrees clockwise from north.
  float course_deg = 0;                           ///< Course over ground, degrees clockwise from north.
  float alt_msl_m = 0;                            ///< Altitude above mean sea level, m.
  float alt_agl_m = 0;                            ///< Altitude above ground level, m.
  float vspeed_mps = 0;                           ///< Vertical speed, m/s, positive up.
  float ground_speed_mps = 0;                     ///< Ground speed, m/s.
  float battery_pct = 0;                          ///< Battery remaining, percent.
  float battery_v = 0;                            ///< Battery voltage, V.
  std::array<float, proto::kNumMotors> motors{};  ///< Commanded motor outputs in [0,1].
};

/**
 * @brief Convert an FC telemetry message to display values.
 * @param msg Decoded telemetry message.
 * @param seq Datagram sequence number.
 * @return The converted telemetry.
 */
DisplayFcTelemetry toDisplay(const proto::FcTelemetryMsg& msg, std::uint32_t seq);

}  // namespace astrosim::display
