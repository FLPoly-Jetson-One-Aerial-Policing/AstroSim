/// @file
/// @brief Unit tests for the socket-free stream sessions.
#include <gtest/gtest.h>

#include <fstream>
#include <iterator>
#include <string>

#include "astrosim/proto/fc_telemetry.hpp"
#include "astrosim/proto/wire.hpp"
#include "core/session.hpp"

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

std::vector<std::byte> state(std::uint32_t seq) {
  return proto::wire::encode(proto::StateMsg{}, seq);
}

std::vector<std::byte> telemetry(std::uint32_t seq) {
  return proto::fc_wire::encode(proto::FcTelemetryMsg{}, seq);
}

std::uint64_t errorCount(const LinkStats& s, const char* key) {
  const auto it = s.decode_errors.find(key);
  return it == s.decode_errors.end() ? 0 : it->second;
}

EngineSession startedEngine(double now = 0) {
  EngineSession s;
  s.start(now);
  return s;
}

}  // namespace

TEST(Session, FirstTickSendsSubscribe) {
  auto s = startedEngine();
  const auto out = s.tick(0.0);
  ASSERT_TRUE(out.has_value());
  const auto result = proto::wire::decode(*out);
  const auto* packet = std::get_if<proto::wire::Packet>(&result);
  ASSERT_NE(packet, nullptr);
  EXPECT_NE(std::get_if<proto::SubscribeMsg>(&packet->msg), nullptr);
  EXPECT_EQ(s.stats().subscribes_sent, 1u);
}

TEST(Session, FcFirstTickSendsFcSubscribe) {
  FcSession s;
  s.start(0);
  const auto out = s.tick(0.0);
  ASSERT_TRUE(out.has_value());
  const auto result = proto::fc_wire::decode(*out);
  const auto* packet = std::get_if<proto::fc_wire::Packet>(&result);
  ASSERT_NE(packet, nullptr);
  EXPECT_NE(std::get_if<proto::SubscribeMsg>(&packet->msg), nullptr);
}

TEST(Session, SubscribeCadence) {
  auto s = startedEngine();
  EXPECT_TRUE(s.tick(0.0));
  EXPECT_FALSE(s.tick(0.2));
  EXPECT_FALSE(s.tick(0.49));
  EXPECT_TRUE(s.tick(0.5));
  EXPECT_FALSE(s.tick(0.9));
  EXPECT_TRUE(s.tick(1.0));
  EXPECT_EQ(s.stats().subscribes_sent, 3u);
}

TEST(Session, SubscribeSeqIncrements) {
  auto s = startedEngine();
  std::vector<std::uint32_t> seqs;
  for (double t : {0.0, 0.5, 1.0}) {
    const auto out = s.tick(t);
    ASSERT_TRUE(out);
    const auto result = proto::wire::decode(*out);
    const auto* packet = std::get_if<proto::wire::Packet>(&result);
    ASSERT_NE(packet, nullptr);
    seqs.push_back(packet->seq);
  }
  EXPECT_EQ(seqs, (std::vector<std::uint32_t>{1, 2, 3}));
}

TEST(Session, NoTickWhenStopped) {
  EngineSession s;
  EXPECT_FALSE(s.running());
  EXPECT_FALSE(s.tick(0.0));
  s.start(0);
  EXPECT_TRUE(s.running());
  s.stop();
  EXPECT_FALSE(s.running());
  EXPECT_FALSE(s.tick(5.0));
  EXPECT_FALSE(s.onDatagram(state(1), 5.0));
  EXPECT_EQ(s.stats().received, 0u);
}

TEST(Session, AcceptsStateAndConnects) {
  auto s = startedEngine();
  EXPECT_FALSE(s.connected());
  const auto got = s.onDatagram(state(10), 0.1);
  ASSERT_TRUE(got);
  EXPECT_EQ(got->seq, 10u);
  EXPECT_TRUE(s.connected());
  EXPECT_DOUBLE_EQ(s.stats().last_rx_s, 0.1);
  EXPECT_EQ(s.stats().accepted, 1u);
}

TEST(Session, SeqWrapAccepted) {
  auto s = startedEngine();
  for (std::uint32_t seq : {0xFFFFFFFEu, 0xFFFFFFFFu, 0u, 1u}) {
    const auto got = s.onDatagram(state(seq), 0.1);
    ASSERT_TRUE(got) << seq;
    EXPECT_EQ(got->seq, seq);
  }
  EXPECT_EQ(s.stats().accepted, 4u);
  EXPECT_EQ(s.stats().dropped_stale, 0u);
}

TEST(Session, DuplicateDropped) {
  auto s = startedEngine();
  EXPECT_TRUE(s.onDatagram(state(5), 0.1));
  EXPECT_FALSE(s.onDatagram(state(5), 0.2));
  EXPECT_EQ(s.stats().dropped_duplicate, 1u);
  EXPECT_EQ(s.stats().received, 2u);
}

TEST(Session, OutOfOrderDropped) {
  auto s = startedEngine();
  EXPECT_TRUE(s.onDatagram(state(5), 0.1));
  EXPECT_TRUE(s.onDatagram(state(7), 0.1));
  EXPECT_FALSE(s.onDatagram(state(6), 0.1));
  EXPECT_EQ(s.stats().dropped_stale, 1u);
  EXPECT_TRUE(s.onDatagram(state(8), 0.1));
}

TEST(Session, EngineRestartResyncs) {
  auto s = startedEngine();
  SessionConfig cfg = s.config();
  cfg.resync_after_stale = 5;
  s.setConfig(cfg);
  EXPECT_TRUE(s.onDatagram(state(1000), 0.1));
  for (std::uint32_t i = 1; i <= 5; ++i) EXPECT_FALSE(s.onDatagram(state(i), 0.1)) << i;
  EXPECT_EQ(s.stats().dropped_stale, 5u);
  const auto got = s.onDatagram(state(6), 0.1);
  ASSERT_TRUE(got);
  EXPECT_EQ(got->seq, 6u);
  EXPECT_EQ(s.stats().resyncs, 1u);
  EXPECT_TRUE(s.onDatagram(state(7), 0.1));
}

TEST(Session, StaleTimeoutDisconnectsAndResetsFilter) {
  auto s = startedEngine();
  EXPECT_TRUE(s.onDatagram(state(500), 0.0));
  EXPECT_TRUE(s.connected());
  s.tick(0.9);
  EXPECT_TRUE(s.connected());
  s.tick(1.1);
  EXPECT_FALSE(s.connected());
  const auto got = s.onDatagram(state(3), 1.2);  // older than 500, accepted since the filter was reset
  ASSERT_TRUE(got);
  EXPECT_TRUE(s.connected());
  EXPECT_EQ(s.stats().resyncs, 0u);
}

TEST(Session, StartResetsState) {
  auto s = startedEngine();
  EXPECT_TRUE(s.onDatagram(state(500), 0.0));
  s.start(2.0);
  EXPECT_FALSE(s.connected());
  EXPECT_TRUE(s.tick(2.0));
  EXPECT_TRUE(s.onDatagram(state(1), 2.1));
}

TEST(Session, DecodeErrorsCountedByKind) {
  auto s = startedEngine();
  EXPECT_FALSE(s.onDatagram(readGolden("fc_telemetry.bin"), 0.1));
  EXPECT_EQ(errorCount(s.stats(), "bad_magic"), 1u);

  auto truncated = state(1);
  truncated.resize(4);
  EXPECT_FALSE(s.onDatagram(truncated, 0.1));
  EXPECT_EQ(errorCount(s.stats(), "too_short"), 1u);

  auto bad_size = state(1);
  bad_size.pop_back();
  EXPECT_FALSE(s.onDatagram(bad_size, 0.1));
  EXPECT_EQ(errorCount(s.stats(), "bad_size"), 1u);

  EXPECT_EQ(s.stats().received, 3u);
  EXPECT_EQ(s.stats().accepted, 0u);
  EXPECT_FALSE(s.connected());
}

TEST(Session, WrongTypeNotForwarded) {
  auto s = startedEngine();
  EXPECT_FALSE(s.onDatagram(readGolden("control.bin"), 0.1));
  EXPECT_FALSE(s.onDatagram(readGolden("subscribe.bin"), 0.1));
  EXPECT_EQ(s.stats().wrong_type, 2u);
  EXPECT_TRUE(s.stats().decode_errors.empty());
  EXPECT_FALSE(s.connected());

  FcSession fc;
  fc.start(0);
  EXPECT_FALSE(fc.onDatagram(readGolden("fc_subscribe.bin"), 0.1));
  EXPECT_EQ(fc.stats().wrong_type, 1u);
  EXPECT_FALSE(fc.connected());
}

TEST(Session, FcSessionAcceptsTelemetry) {
  FcSession s;
  s.start(0);
  const auto got = s.onDatagram(readGolden("fc_telemetry.bin"), 0.1);
  ASSERT_TRUE(got);
  EXPECT_EQ(got->seq, 9u);
  EXPECT_EQ(got->msg.gps_sats, 12);
  EXPECT_TRUE(s.connected());
  EXPECT_TRUE(s.onDatagram(telemetry(10), 0.2));
  EXPECT_FALSE(s.onDatagram(readGolden("state.bin"), 0.3));
  EXPECT_EQ(errorCount(s.stats(), "bad_magic"), 1u);
}
