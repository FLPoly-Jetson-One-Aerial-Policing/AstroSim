/// @file
/// @brief Unit tests for State message to display conversion.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>

#include "astrosim/proto/wire.hpp"
#include "core/engine_state.hpp"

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

}  // namespace

TEST(EngineState, GoldenStateConverts) {
  const auto bytes = readGolden("state.bin");
  const auto result = proto::wire::decode(bytes);
  const auto* packet = std::get_if<proto::wire::Packet>(&result);
  ASSERT_NE(packet, nullptr);
  const auto* msg = std::get_if<proto::StateMsg>(&packet->msg);
  ASSERT_NE(msg, nullptr);

  const DisplayState s = toDisplay(*msg, packet->seq);
  EXPECT_EQ(s.seq, 0xFFFFFFFEu);
  EXPECT_EQ(s.echo_seq, 4242u);
  EXPECT_DOUBLE_EQ(s.sim_time, 123.456);
  EXPECT_NEAR(s.position.x, 1234.5, 1e-9);
  EXPECT_NEAR(s.position.y, 90.125, 1e-9);
  EXPECT_NEAR(s.position.z, 678.25, 1e-9);
  EXPECT_NEAR(s.linear_velocity.x, 1.5, 1e-6);
  EXPECT_NEAR(s.linear_velocity.y, 3.5, 1e-6);
  EXPECT_NEAR(s.linear_velocity.z, 2.5, 1e-6);
  EXPECT_NEAR(s.angular_velocity_local.x, 0.02, 1e-6);
  EXPECT_NEAR(s.angular_velocity_local.y, 0.03, 1e-6);
  EXPECT_NEAR(s.angular_velocity_local.z, -0.01, 1e-6);

  const Quat q = enuQuatToGodot(0.1f, -0.2f, 0.3f, 0.9273618f);
  EXPECT_NEAR(s.rotation.x, q.x, 1e-6);
  EXPECT_NEAR(s.rotation.y, q.y, 1e-6);
  EXPECT_NEAR(s.rotation.z, q.z, 1e-6);
  EXPECT_NEAR(s.rotation.w, q.w, 1e-6);

  const Vec3 w = rotate(s.rotation, s.angular_velocity_local);
  EXPECT_NEAR(s.angular_velocity.x, w.x, 1e-9);
  EXPECT_NEAR(s.angular_velocity.y, w.y, 1e-9);
  EXPECT_NEAR(s.angular_velocity.z, w.z, 1e-9);

  for (std::size_t i = 0; i < proto::kNumMotors; ++i) EXPECT_FLOAT_EQ(s.motor_speeds[i], 100.f * (i + 1));
  EXPECT_TRUE(s.engine_ok);
  EXPECT_TRUE(s.control_active);
  EXPECT_FALSE(s.deadman_tripped);
  EXPECT_TRUE(s.finite());
}

TEST(EngineState, DeadmanFlag) {
  proto::StateMsg m;
  m.flags = proto::kDeadmanTripped;
  const DisplayState s = toDisplay(m, 1);
  EXPECT_TRUE(s.deadman_tripped);
  EXPECT_FALSE(s.engine_ok);
  EXPECT_FALSE(s.control_active);
}

TEST(EngineState, FiniteDetectsNanAndInf) {
  const proto::StateMsg base;
  EXPECT_TRUE(toDisplay(base, 0).finite());

  const float nan = std::numeric_limits<float>::quiet_NaN();
  const float inf = std::numeric_limits<float>::infinity();

  proto::StateMsg m = base;
  m.sim_time = std::numeric_limits<double>::infinity();
  EXPECT_FALSE(toDisplay(m, 0).finite());
  m = base;
  m.pos[1] = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(toDisplay(m, 0).finite());
  m = base;
  m.vel[2] = inf;
  EXPECT_FALSE(toDisplay(m, 0).finite());
  m = base;
  m.ang_vel[0] = nan;
  EXPECT_FALSE(toDisplay(m, 0).finite());
  m = base;
  m.motor_speed[7] = -inf;
  EXPECT_FALSE(toDisplay(m, 0).finite());

  // Non-finite attitude falls back to identity, so the state stays finite.
  m = base;
  m.quat[0] = nan;
  EXPECT_TRUE(toDisplay(m, 0).finite());

  DisplayState s = toDisplay(base, 0);
  s.rotation.w = nan;
  EXPECT_FALSE(s.finite());
}
