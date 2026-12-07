#pragma once
/**
 * @file astrosim_fc_telemetry.hpp
 * @brief AstroSimFcTelemetry: read-only snapshot of the flight computer's avionics telemetry.
 */
#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_float32_array.hpp>
#include <godot_cpp/variant/string.hpp>

#include "core/fc_state.hpp"
#include "core/session.hpp"

namespace astrosim::bindings {

/// @brief Immutable flight computer telemetry snapshot, exposed to scripts as read-only properties.
class AstroSimFcTelemetry : public godot::RefCounted {
  GDCLASS(AstroSimFcTelemetry, godot::RefCounted)

 public:
  /// @brief Flight mode values of the `mode` property.
  enum Mode { MODE_GPS_HOLD = 0, MODE_NO_GPS_HOLD = 1 };
  /// @brief GPS fix values of the `gps_fix` property.
  enum GpsFix { GPS_NO_FIX = 0, GPS_2D_FIX = 2, GPS_3D_FIX = 3 };

  /// @brief Session message type this wrapper is built from (used by the link template).
  using Msg = proto::FcTelemetryMsg;

  /// @brief Build a wrapper from a decoded message.
  static godot::Ref<AstroSimFcTelemetry> from_message(const Msg& msg, std::uint32_t seq);
  /// @brief Whether the values are usable (every float finite).
  bool is_valid() const;

  /// @brief Decode a raw telemetry datagram; null (and a warning) if invalid or not telemetry.
  static godot::Ref<AstroSimFcTelemetry> decode(const godot::PackedByteArray& data);

  int64_t get_seq() const;
  double get_time_s() const;
  bool get_connected() const;
  bool get_armed() const;
  bool get_mode_refused() const;
  int64_t get_mode() const;
  godot::String get_mode_name() const;
  int64_t get_gps_fix() const;
  int64_t get_gps_sats() const;
  int64_t get_provenance() const;
  int64_t get_warnings() const;
  bool get_sensors_synthesized() const;
  bool get_pilot_spoofed() const;
  bool get_warn_gps_lost() const;
  bool get_warn_ekf_unhealthy() const;
  bool get_warn_pilot_lost() const;
  bool get_warn_low_battery() const;
  bool get_warn_motor_failure() const;
  double get_roll_deg() const;
  double get_pitch_deg() const;
  double get_heading_deg() const;
  double get_course_deg() const;
  double get_alt_msl_m() const;
  double get_alt_agl_m() const;
  double get_vspeed_mps() const;
  double get_ground_speed_mps() const;
  double get_battery_pct() const;
  double get_battery_v() const;
  godot::PackedFloat32Array get_motors() const;

 protected:
  static void _bind_methods();

 private:
  display::DisplayFcTelemetry state_;
};

}  // namespace astrosim::bindings

VARIANT_ENUM_CAST(astrosim::bindings::AstroSimFcTelemetry::Mode)
VARIANT_ENUM_CAST(astrosim::bindings::AstroSimFcTelemetry::GpsFix)
