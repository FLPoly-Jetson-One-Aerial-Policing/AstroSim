/// @file
/// @brief Unit tests for FC telemetry to display conversion.
#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>
#include <variant>

#include "astrosim/proto/fc_telemetry.hpp"
#include "core/fc_state.hpp"

using namespace astrosim;
using namespace astrosim::display;

namespace {

std::vector<std::byte> readGolden(const char* name) {
  const std::string path = std::string(GOLDEN_DIR) + "/" + name;
  std::ifstream in(path, std::ios::binary);
  EXPECT_TRUE(in.good()) << "missing golden file " << path;
  const std::vector<char> raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  return {reinterpret_cast<const std::byte*>(raw.data()), reinterpret_cast<const std::byte*>(raw.data()) + raw.size()};
}

constexpr double kRadToDeg = 57.29577951308232;

}  // namespace

TEST(FcState, GoldenTelemetryConverts) {
  const auto bytes = readGolden("fc_telemetry.bin");
  const auto result = proto::fc_wire::decode(bytes);
  const auto* packet = std::get_if<proto::fc_wire::Packet>(&result);
  ASSERT_NE(packet, nullptr);
  const auto* msg = std::get_if<proto::FcTelemetryMsg>(&packet->msg);
  ASSERT_NE(msg, nullptr);

  const DisplayFcTelemetry t = toDisplay(*msg, packet->seq);
  EXPECT_EQ(t.seq, 9u);
  EXPECT_DOUBLE_EQ(t.time_s, 123.456);
  EXPECT_TRUE(t.connected);
  EXPECT_TRUE(t.armed);
  EXPECT_FALSE(t.mode_refused);
  EXPECT_EQ(t.mode, 1);
  EXPECT_STREQ(t.mode_name, "no_gps_hold");
  EXPECT_EQ(t.gps_fix, 3);
  EXPECT_EQ(t.gps_sats, 12);
  EXPECT_EQ(t.provenance, 3);
  EXPECT_EQ(t.warnings, 10);
  EXPECT_TRUE(t.sensors_synthesized);
  EXPECT_TRUE(t.pilot_spoofed);
  EXPECT_FALSE(t.warn_gps_lost);
  EXPECT_TRUE(t.warn_ekf_unhealthy);
  EXPECT_FALSE(t.warn_pilot_lost);
  EXPECT_TRUE(t.warn_low_battery);
  EXPECT_FALSE(t.warn_motor_failure);
  EXPECT_NEAR(t.roll_deg, 0.05 * kRadToDeg, 1e-4);
  EXPECT_NEAR(t.pitch_deg, -0.1 * kRadToDeg, 1e-4);
  EXPECT_NEAR(t.heading_deg, 1.5 * kRadToDeg, 1e-4);
  EXPECT_NEAR(t.course_deg, 3.0 * kRadToDeg, 1e-4);
  EXPECT_FLOAT_EQ(t.alt_msl_m, 160.5f);
  EXPECT_FLOAT_EQ(t.alt_agl_m, 10.25f);
  EXPECT_FLOAT_EQ(t.vspeed_mps, 0.75f);
  EXPECT_FLOAT_EQ(t.ground_speed_mps, 2.5f);
  EXPECT_FLOAT_EQ(t.battery_pct, 87.5f);
  EXPECT_FLOAT_EQ(t.battery_v, 48.25f);
  for (std::size_t i = 0; i < proto::kNumMotors; ++i) EXPECT_NEAR(t.motors[i], 0.1f * (i + 1), 1e-6);
}

TEST(FcState, GpsHoldModeNameAndWarnings) {
  proto::FcTelemetryMsg m;
  m.mode = proto::FlightMode::kGpsHold;
  m.warnings = proto::kWarnGpsLost | proto::kWarnPilotLost | proto::kWarnMotorFailure;
  const DisplayFcTelemetry t = toDisplay(m, 0);
  EXPECT_STREQ(t.mode_name, "gps_hold");
  EXPECT_EQ(t.mode, 0);
  EXPECT_TRUE(t.warn_gps_lost);
  EXPECT_FALSE(t.warn_ekf_unhealthy);
  EXPECT_TRUE(t.warn_pilot_lost);
  EXPECT_FALSE(t.warn_low_battery);
  EXPECT_TRUE(t.warn_motor_failure);
  EXPECT_FALSE(t.sensors_synthesized);
}
