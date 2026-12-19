#include "bindings/astrosim_fc_telemetry.hpp"

#include <cmath>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "bindings/convert.hpp"
#include "bindings/properties.hpp"

namespace astrosim::bindings {

using godot::Ref;

Ref<AstroSimFcTelemetry> AstroSimFcTelemetry::from_message(const Msg& msg, std::uint32_t seq) {
  Ref<AstroSimFcTelemetry> out;
  out.instantiate();
  out->state_ = display::toDisplay(msg, seq);
  return out;
}

bool AstroSimFcTelemetry::is_valid() const {
  const auto& s = state_;
  for (const float v : {s.roll_deg, s.pitch_deg, s.heading_deg, s.course_deg, s.alt_msl_m, s.alt_agl_m, s.vspeed_mps,
                        s.ground_speed_mps, s.battery_pct, s.battery_v}) {
    if (!std::isfinite(v)) return false;
  }
  for (const float m : s.motors) {
    if (!std::isfinite(m)) return false;
  }
  return std::isfinite(s.time_s);
}

Ref<AstroSimFcTelemetry> AstroSimFcTelemetry::decode(const godot::PackedByteArray& data) {
  const auto decoded = display::FcTraits::decode(asBytes(data));
  if (decoded.kind != display::FcTraits::Decoded::Kind::Message) {
    godot::UtilityFunctions::push_warning("AstroSimFcTelemetry.decode: not a valid telemetry datagram");
    return {};
  }
  Ref<AstroSimFcTelemetry> out = from_message(decoded.msg, decoded.seq);
  if (!out->is_valid()) {
    godot::UtilityFunctions::push_warning("AstroSimFcTelemetry.decode: telemetry contains non-finite values");
    return {};
  }
  return out;
}

int64_t AstroSimFcTelemetry::get_seq() const {
  return state_.seq;
}
double AstroSimFcTelemetry::get_time_s() const {
  return state_.time_s;
}
bool AstroSimFcTelemetry::get_connected() const {
  return state_.connected;
}
bool AstroSimFcTelemetry::get_armed() const {
  return state_.armed;
}
bool AstroSimFcTelemetry::get_mode_refused() const {
  return state_.mode_refused;
}
int64_t AstroSimFcTelemetry::get_mode() const {
  return state_.mode;
}
godot::String AstroSimFcTelemetry::get_mode_name() const {
  return godot::String(state_.mode_name);
}
int64_t AstroSimFcTelemetry::get_gps_fix() const {
  return state_.gps_fix;
}
int64_t AstroSimFcTelemetry::get_gps_sats() const {
  return state_.gps_sats;
}
int64_t AstroSimFcTelemetry::get_provenance() const {
  return state_.provenance;
}
int64_t AstroSimFcTelemetry::get_warnings() const {
  return state_.warnings;
}
bool AstroSimFcTelemetry::get_sensors_synthesized() const {
  return state_.sensors_synthesized;
}
bool AstroSimFcTelemetry::get_pilot_spoofed() const {
  return state_.pilot_spoofed;
}
bool AstroSimFcTelemetry::get_warn_gps_lost() const {
  return state_.warn_gps_lost;
}
bool AstroSimFcTelemetry::get_warn_ekf_unhealthy() const {
  return state_.warn_ekf_unhealthy;
}
bool AstroSimFcTelemetry::get_warn_pilot_lost() const {
  return state_.warn_pilot_lost;
}
bool AstroSimFcTelemetry::get_warn_low_battery() const {
  return state_.warn_low_battery;
}
bool AstroSimFcTelemetry::get_warn_motor_failure() const {
  return state_.warn_motor_failure;
}
double AstroSimFcTelemetry::get_roll_deg() const {
  return state_.roll_deg;
}
double AstroSimFcTelemetry::get_pitch_deg() const {
  return state_.pitch_deg;
}
double AstroSimFcTelemetry::get_heading_deg() const {
  return state_.heading_deg;
}
double AstroSimFcTelemetry::get_course_deg() const {
  return state_.course_deg;
}
double AstroSimFcTelemetry::get_alt_msl_m() const {
  return state_.alt_msl_m;
}
double AstroSimFcTelemetry::get_alt_agl_m() const {
  return state_.alt_agl_m;
}
double AstroSimFcTelemetry::get_vspeed_mps() const {
  return state_.vspeed_mps;
}
double AstroSimFcTelemetry::get_ground_speed_mps() const {
  return state_.ground_speed_mps;
}
double AstroSimFcTelemetry::get_battery_pct() const {
  return state_.battery_pct;
}
double AstroSimFcTelemetry::get_battery_v() const {
  return state_.battery_v;
}
godot::PackedFloat32Array AstroSimFcTelemetry::get_motors() const {
  return toPacked(state_.motors);
}

void AstroSimFcTelemetry::_bind_methods() {
  using godot::Variant;
  godot::ClassDB::bind_static_method("AstroSimFcTelemetry", godot::D_METHOD("decode", "data"),
                                     &AstroSimFcTelemetry::decode);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::INT, seq);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, time_s);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, connected);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, armed);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, mode_refused);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::INT, mode);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::STRING, mode_name);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::INT, gps_fix);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::INT, gps_sats);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::INT, provenance);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::INT, warnings);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, sensors_synthesized);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, pilot_spoofed);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, warn_gps_lost);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, warn_ekf_unhealthy);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, warn_pilot_lost);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, warn_low_battery);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::BOOL, warn_motor_failure);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, roll_deg);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, pitch_deg);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, heading_deg);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, course_deg);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, alt_msl_m);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, alt_agl_m);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, vspeed_mps);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, ground_speed_mps);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, battery_pct);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::FLOAT, battery_v);
  ASTRO_RO_PROP(AstroSimFcTelemetry, Variant::PACKED_FLOAT32_ARRAY, motors);
  BIND_ENUM_CONSTANT(MODE_GPS_HOLD);
  BIND_ENUM_CONSTANT(MODE_NO_GPS_HOLD);
  BIND_ENUM_CONSTANT(GPS_NO_FIX);
  BIND_ENUM_CONSTANT(GPS_2D_FIX);
  BIND_ENUM_CONSTANT(GPS_3D_FIX);
}

}  // namespace astrosim::bindings
