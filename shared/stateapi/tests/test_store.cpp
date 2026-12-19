#include <gtest/gtest.h>

#include <atomic>
#include <limits>
#include <thread>
#include <vector>

#include "astrosim/stateapi/store.hpp"

using namespace astrosim::stateapi;

namespace {

ChangeRequest map_request(const std::string& id, std::optional<std::uint64_t> base = std::nullopt) {
  MapSet change;
  change.value.id = id;
  return ChangeRequest{change, "test", base};
}

}  // namespace

TEST(Store, StartsAtRevisionZeroWithDefaults) {
  const Store store("epoch-1");
  const Snapshot snapshot = store.snapshot();
  EXPECT_EQ(snapshot.revision, 0U);
  EXPECT_EQ(snapshot.epoch, "epoch-1");
  EXPECT_EQ(snapshot.protocol, std::string(kProtocol));
  EXPECT_EQ(snapshot.schema_hash, std::string(kSchemaHash));
  EXPECT_EQ(snapshot.settings, Settings{});
}

TEST(Store, MapSetBumpsRevisionAndChangesSettings) {
  Store store("e");
  const auto event = store.apply(map_request("campus"));
  ASSERT_TRUE(event.ok()) << event.error().detail;
  EXPECT_EQ(event.value().revision, 1U);
  EXPECT_EQ(event.value().source, "test");
  EXPECT_EQ(store.snapshot().revision, 1U);
  EXPECT_EQ(store.snapshot().settings.map.id, "campus");
}

TEST(Store, ReloadKeepsRevisionAndSettings) {
  Store store("e");
  ASSERT_TRUE(store.apply(map_request("campus")).ok());
  const ReloadEvent reload = store.reload();
  EXPECT_EQ(reload.snapshot.revision, 1U);
  EXPECT_EQ(reload.snapshot, store.snapshot());
}

TEST(Store, StateReloadChangeDoesNotBumpRevision) {
  Store store("e");
  const auto event = store.apply(ChangeRequest{StateReload{}, "test", std::nullopt});
  ASSERT_TRUE(event.ok());
  EXPECT_EQ(event.value().revision, 0U);
  EXPECT_EQ(store.snapshot().revision, 0U);
}

TEST(Store, StaleBaseRevisionConflictsWithoutChange) {
  Store store("e");
  ASSERT_TRUE(store.apply(map_request("campus")).ok());
  const Snapshot before = store.snapshot();
  const auto stale = store.apply(map_request("other", 0));
  ASSERT_FALSE(stale.ok());
  EXPECT_EQ(stale.error().code, ErrorCode::Conflict);
  EXPECT_FALSE(stale.error().detail.empty());
  ASSERT_TRUE(stale.error().revision.has_value());
  EXPECT_EQ(*stale.error().revision, 1U);
  EXPECT_EQ(store.snapshot(), before);
  EXPECT_TRUE(store.apply(map_request("other", 1)).ok());
  EXPECT_EQ(store.snapshot().settings.map.id, "other");
}

TEST(Store, InvalidChangeIsRejectedWithoutChange) {
  Store store("e");
  const Snapshot before = store.snapshot();
  WeatherSet weather;
  weather.value.wind_speed_mps = std::numeric_limits<double>::quiet_NaN();
  const auto result = store.apply(ChangeRequest{weather, "test", std::nullopt});
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code, ErrorCode::InvalidPayload);
  EXPECT_EQ(store.snapshot(), before);
}

TEST(Store, SameBaseRevisionRaceAcceptsExactlyOne) {
  Store store("e");
  std::vector<std::thread> threads;
  std::atomic<int> accepted{0};
  for (int i = 0; i < 8; ++i) {
    threads.emplace_back([&store, &accepted, i] {
      if (store.apply(map_request("m" + std::to_string(i), 0)).ok()) {
        ++accepted;
      }
    });
  }
  for (auto& thread : threads) {
    thread.join();
  }
  EXPECT_EQ(accepted.load(), 1);
  EXPECT_EQ(store.snapshot().revision, 1U);
}
