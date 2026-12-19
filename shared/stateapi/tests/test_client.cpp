#include <gtest/gtest.h>
#include <httplib.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "astrosim/stateapi/client.hpp"
#include "astrosim/stateapi/server.hpp"

using namespace astrosim::stateapi;
using nlohmann::json;
using namespace std::chrono_literals;

namespace {

ChangeRequest map_request(const std::string& id, std::optional<std::uint64_t> base = std::nullopt) {
  MapSet change;
  change.value.id = id;
  return ChangeRequest{change, "client-test", base};
}

SubscriberOptions fast_options() {
  SubscriberOptions options;
  options.backoff_min = 20ms;
  options.backoff_max = 100ms;
  options.stale_timeout = 5s;
  return options;
}

/// Drains the subscriber until `count` events have arrived or the deadline passes.
std::vector<SubscriberEvent> collect(Subscriber& subscriber, std::size_t count,
                                     std::chrono::milliseconds timeout = 5s) {
  std::vector<SubscriberEvent> events;
  const auto deadline = std::chrono::steady_clock::now() + timeout;
  while (events.size() < count && std::chrono::steady_clock::now() < deadline) {
    for (auto& event : subscriber.drain()) {
      events.push_back(std::move(event));
    }
    if (events.size() < count) {
      std::this_thread::sleep_for(2ms);
    }
  }
  return events;
}

/// A state API server on a thread; `stop()` joins it.
class RunningServer {
 public:
  RunningServer(const std::string& epoch, int port = 0, ServerOptions options = {50ms, 256, 64 * 1024, 16, {}})
      : store_(epoch), server_(store_, std::move(options)) {
    if (port == 0) {
      port_ = server_.bind_to_any_port("127.0.0.1");
      thread_ = std::thread([this] { server_.listen_after_bind(); });
    } else {
      port_ = port;
      // The old listener may still be closing: retry the bind briefly.
      thread_ = std::thread([this, port] {
        const auto deadline = std::chrono::steady_clock::now() + 5s;
        while (!server_.listen("127.0.0.1", port) && std::chrono::steady_clock::now() < deadline) {
          std::this_thread::sleep_for(10ms);
        }
      });
    }
  }
  ~RunningServer() { stop(); }

  void stop() {
    server_.stop();
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  int port() const { return port_; }
  Store& store() { return store_; }

 private:
  Store store_;
  Server server_;
  std::thread thread_;
  int port_ = 0;
};

/// A free port that nothing listens on.
int closed_port() {
  httplib::Server server;
  const int port = server.bind_to_any_port("127.0.0.1");
  server.stop();
  return port;
}

}  // namespace

TEST(Client, GetStateReturnsTheServerSnapshot) {
  RunningServer server("epoch-1");
  Client client("127.0.0.1", server.port());
  const auto state = client.get_state();
  ASSERT_TRUE(state.ok());
  EXPECT_EQ(state.value(), server.store().snapshot());
  EXPECT_EQ(state.value().epoch, "epoch-1");
}

TEST(Client, PostAcceptedReturnsTheRevision) {
  RunningServer server("epoch-1");
  Client client("127.0.0.1", server.port());
  const auto revision = client.post(map_request("campus"));
  ASSERT_TRUE(revision.ok());
  EXPECT_EQ(revision.value(), 1U);
  EXPECT_EQ(server.store().snapshot().settings.map.id, "campus");
}

TEST(Client, PostValidatesBeforeSending) {
  RunningServer server("epoch-1");
  Client client("127.0.0.1", server.port());
  WeatherSet weather;
  weather.value.wind_speed_mps = 61.0;
  const auto result = client.post(ChangeRequest{weather, "client-test", std::nullopt});
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code, ErrorCode::InvalidPayload);
  EXPECT_NE(result.error().detail.find("windSpeedMps"), std::string::npos) << result.error().detail;
  EXPECT_EQ(server.store().snapshot().revision, 0U);
}

TEST(Client, PostRejectsAnEmptySourceWithoutSending) {
  RunningServer server("epoch-1");
  Client client("127.0.0.1", server.port());
  const auto result = client.post(ChangeRequest{MapSet{}, "", std::nullopt});
  ASSERT_FALSE(result.ok());
  EXPECT_EQ(result.error().code, ErrorCode::BadRequest);
  EXPECT_EQ(server.store().snapshot().revision, 0U);
}

TEST(Client, PostSurfacesTheConflictRevision) {
  RunningServer server("epoch-1");
  Client client("127.0.0.1", server.port());
  ASSERT_TRUE(client.post(map_request("campus")).ok());
  const auto stale = client.post(map_request("other", 0));
  ASSERT_FALSE(stale.ok());
  EXPECT_EQ(stale.error().code, ErrorCode::Conflict);
  ASSERT_TRUE(stale.error().revision.has_value());
  EXPECT_EQ(*stale.error().revision, 1U);
  EXPECT_EQ(server.store().snapshot().settings.map.id, "campus");
}

TEST(Client, UnreachableServerIsUnavailableWithinTheTimeout) {
  Client client("127.0.0.1", closed_port(), 500ms);
  const auto begin = std::chrono::steady_clock::now();
  const auto posted = client.post(map_request("campus"));
  const auto state = client.get_state();
  const auto elapsed = std::chrono::steady_clock::now() - begin;
  ASSERT_FALSE(posted.ok());
  EXPECT_EQ(posted.error().code, ErrorCode::Unavailable);
  ASSERT_FALSE(state.ok());
  EXPECT_EQ(state.error().code, ErrorCode::Unavailable);
  EXPECT_LT(elapsed, 1500ms);
}

TEST(Subscriber, YieldsConnectedSnapshotThenChanges) {
  RunningServer server("epoch-1");
  Subscriber subscriber("127.0.0.1", server.port(), fast_options());
  subscriber.start();
  auto events = collect(subscriber, 2);
  ASSERT_EQ(events.size(), 2U);
  ASSERT_TRUE(std::holds_alternative<Connected>(events[0]));
  EXPECT_TRUE(std::get<Connected>(events[0]).connected);
  ASSERT_TRUE(std::holds_alternative<SnapshotEvent>(events[1]));
  EXPECT_EQ(std::get<SnapshotEvent>(events[1]).snapshot, server.store().snapshot());

  Client client("127.0.0.1", server.port());
  ASSERT_TRUE(client.post(map_request("campus")).ok());
  ASSERT_TRUE(client.post(map_request("other")).ok());
  events = collect(subscriber, 2);
  ASSERT_EQ(events.size(), 2U);
  ASSERT_TRUE(std::holds_alternative<ChangeEvent>(events[0]));
  EXPECT_EQ(std::get<ChangeEvent>(events[0]).revision, 1U);
  EXPECT_EQ(std::get<ChangeEvent>(events[1]).revision, 2U);
  EXPECT_EQ(std::get<ChangeEvent>(events[1]).source, "client-test");
  subscriber.stop();
}

TEST(Subscriber, ReloadIsDeliveredAsReloadEvent) {
  RunningServer server("epoch-1");
  Subscriber subscriber("127.0.0.1", server.port(), fast_options());
  subscriber.start();
  ASSERT_EQ(collect(subscriber, 2).size(), 2U);
  Client client("127.0.0.1", server.port());
  ASSERT_TRUE(client.post(ChangeRequest{StateReload{}, "client-test", std::nullopt}).ok());
  const auto events = collect(subscriber, 1);
  ASSERT_EQ(events.size(), 1U);
  EXPECT_TRUE(std::holds_alternative<ReloadEvent>(events[0]));
}

TEST(Subscriber, ARestartedStateApiSurfacesAsEpochChanged) {
  auto server = std::make_unique<RunningServer>("epoch-1");
  const int port = server->port();
  Subscriber subscriber("127.0.0.1", port, fast_options());
  subscriber.start();
  ASSERT_EQ(collect(subscriber, 2).size(), 2U);

  server->stop();
  server.reset();
  RunningServer restarted("epoch-2", port);

  const auto events = collect(subscriber, 3);
  ASSERT_EQ(events.size(), 3U);
  ASSERT_TRUE(std::holds_alternative<Connected>(events[0]));
  EXPECT_FALSE(std::get<Connected>(events[0]).connected);
  ASSERT_TRUE(std::holds_alternative<Connected>(events[1]));
  EXPECT_TRUE(std::get<Connected>(events[1]).connected);
  ASSERT_TRUE(std::holds_alternative<EpochChanged>(events[2]));
  EXPECT_EQ(std::get<EpochChanged>(events[2]).snapshot.epoch, "epoch-2");
  subscriber.stop();
}

TEST(Subscriber, ReconnectingToTheSameEpochIsAPlainSnapshot) {
  auto server = std::make_unique<RunningServer>("epoch-1");
  const int port = server->port();
  Subscriber subscriber("127.0.0.1", port, fast_options());
  subscriber.start();
  ASSERT_EQ(collect(subscriber, 2).size(), 2U);
  server->stop();
  server.reset();
  // A new server with the same epoch string stands in for a dropped connection to the same run.
  RunningServer again("epoch-1", port);
  const auto events = collect(subscriber, 3);
  ASSERT_EQ(events.size(), 3U);
  EXPECT_TRUE(std::holds_alternative<SnapshotEvent>(events[2]));
  subscriber.stop();
}

namespace {

/// A stand-in server whose health reports `protocol`; its stream sends one snapshot, then stays silent.
class StubServer {
 public:
  explicit StubServer(std::string protocol) : protocol_(std::move(protocol)) {
    svr_.Get("/v1/health", [this](const httplib::Request&, httplib::Response& res) {
      ++health_requests_;
      res.set_content(json{{"ok", true},
                           {"protocol", protocol_},
                           {"schemaHash", std::string(kSchemaHash)},
                           {"epoch", "stub"},
                           {"revision", 0}}
                          .dump(),
                      "application/json");
    });
    svr_.Get("/v1/events", [this](const httplib::Request&, httplib::Response& res) {
      ++stream_requests_;
      Snapshot snapshot;
      snapshot.protocol = protocol_;
      snapshot.schema_hash = std::string(kSchemaHash);
      snapshot.epoch = "stub";
      res.set_chunked_content_provider("text/event-stream",
                                       [this, frame = encode_sse(Event{SnapshotEvent{snapshot}}), sent = false](
                                           std::size_t, httplib::DataSink& sink) mutable {
                                         if (!sent) {
                                           sent = true;
                                           sink.write(frame.data(), frame.size());
                                           return true;
                                         }
                                         std::unique_lock lock(mutex_);
                                         cv_.wait(lock, [&] { return released_; });
                                         sink.done();
                                         return true;
                                       });
    });
    port_ = svr_.bind_to_any_port("127.0.0.1");
    thread_ = std::thread([this] { svr_.listen_after_bind(); });
  }
  ~StubServer() {
    {
      const std::lock_guard lock(mutex_);
      released_ = true;
    }
    cv_.notify_all();
    svr_.stop();
    thread_.join();
  }

  int port() const { return port_; }
  int requests() const { return health_requests_ + stream_requests_; }
  int stream_requests() const { return stream_requests_; }

 private:
  std::string protocol_;
  httplib::Server svr_;
  std::thread thread_;
  int port_ = 0;
  std::atomic<int> health_requests_{0};
  std::atomic<int> stream_requests_{0};
  std::mutex mutex_;
  std::condition_variable cv_;
  bool released_ = false;
};

}  // namespace

TEST(Subscriber, IncompatibleMajorYieldsOneVersionProblemAndNoRetries) {
  StubServer stub(std::to_string(kProtocolMajor + 1) + ".0");
  Subscriber subscriber("127.0.0.1", stub.port(), fast_options());
  subscriber.start();
  const auto events = collect(subscriber, 1);
  ASSERT_EQ(events.size(), 1U);
  ASSERT_TRUE(std::holds_alternative<VersionProblem>(events[0]));
  EXPECT_FALSE(std::get<VersionProblem>(events[0]).message.empty());
  const int requests = stub.requests();

  std::this_thread::sleep_for(1s);  // negative check: nothing may happen in this window
  EXPECT_TRUE(subscriber.drain().empty());
  EXPECT_EQ(stub.requests(), requests);
  EXPECT_FALSE(subscriber.last_error().empty());
  subscriber.stop();
}

TEST(Subscriber, ASilentStreamIsReconnectedAfterTheStaleTimeout) {
  StubServer stub{std::string(kProtocol)};
  SubscriberOptions options = fast_options();
  options.stale_timeout = 200ms;
  Subscriber subscriber("127.0.0.1", stub.port(), options);
  subscriber.start();
  const auto events = collect(subscriber, 5);
  ASSERT_EQ(events.size(), 5U);
  EXPECT_TRUE(std::holds_alternative<Connected>(events[0]));
  EXPECT_TRUE(std::holds_alternative<SnapshotEvent>(events[1]));
  ASSERT_TRUE(std::holds_alternative<Connected>(events[2]));
  EXPECT_FALSE(std::get<Connected>(events[2]).connected);
  EXPECT_TRUE(std::holds_alternative<Connected>(events[3]));
  EXPECT_TRUE(std::holds_alternative<SnapshotEvent>(events[4]));
  EXPECT_GE(stub.stream_requests(), 2);
  subscriber.stop();
}

TEST(Subscriber, StopReturnsPromptlyOnAnOpenStream) {
  RunningServer server("epoch-1", 0, ServerOptions{15s, 256, 64 * 1024, 16, {}});
  SubscriberOptions options = fast_options();
  options.stale_timeout = 45s;
  Subscriber subscriber("127.0.0.1", server.port(), options);
  subscriber.start();
  ASSERT_EQ(collect(subscriber, 2).size(), 2U);
  const auto begin = std::chrono::steady_clock::now();
  subscriber.stop();
  EXPECT_LT(std::chrono::steady_clock::now() - begin, 300ms);
}

TEST(Subscriber, StopReturnsPromptlyDuringBackoff) {
  Subscriber subscriber("127.0.0.1", closed_port(), SubscriberOptions{60s, 60s, 45s});
  subscriber.start();
  EXPECT_TRUE(collect(subscriber, 1, 100ms).empty());  // never connected, so nothing to report
  const auto begin = std::chrono::steady_clock::now();
  subscriber.stop();
  EXPECT_LT(std::chrono::steady_clock::now() - begin, 300ms);
}

TEST(Subscriber, CanBeRestartedAfterStop) {
  RunningServer server("epoch-1");
  Subscriber subscriber("127.0.0.1", server.port(), fast_options());
  subscriber.start();
  ASSERT_EQ(collect(subscriber, 2).size(), 2U);
  subscriber.stop();
  subscriber.start();
  const auto events = collect(subscriber, 2);
  ASSERT_EQ(events.size(), 2U);
  EXPECT_TRUE(std::holds_alternative<Connected>(events[0]));
  EXPECT_TRUE(std::holds_alternative<SnapshotEvent>(events[1]));
}

TEST(Subscriber, AnUndrainedQueueIsBoundedAndRecoversWithAFreshSnapshot) {
  RunningServer server("epoch-1");
  SubscriberOptions options = fast_options();
  options.max_queued_events = 8;
  Subscriber subscriber("127.0.0.1", server.port(), options);
  subscriber.start();
  Client client("127.0.0.1", server.port());
  std::this_thread::sleep_for(200ms);  // connected, and nobody drains
  for (int i = 0; i < 40; ++i) {
    ASSERT_TRUE(client.post(map_request("map-" + std::to_string(i))).ok());
  }
  std::this_thread::sleep_for(600ms);

  const auto events = subscriber.drain();
  EXPECT_LE(events.size(), 12U);  // the cap plus the connection markers
  EXPECT_NE(subscriber.last_error().find("overflow"), std::string::npos) << subscriber.last_error();
  bool snapshot_seen = false;
  std::uint64_t revision = 0;
  for (const auto& event : events) {
    if (const auto* snapshot = std::get_if<SnapshotEvent>(&event)) {
      snapshot_seen = true;
      revision = snapshot->snapshot.revision;
    } else if (const auto* change = std::get_if<ChangeEvent>(&event)) {
      revision = change->revision;
    }
  }
  EXPECT_TRUE(snapshot_seen);
  EXPECT_EQ(revision, 40U);  // what the owner sees ends at the current state
  subscriber.stop();
}

TEST(Subscriber, AnOverflowThatDropsAnEpochChangeStillReportsIt) {
  auto server = std::make_unique<RunningServer>("epoch-1");
  const int port = server->port();
  SubscriberOptions options = fast_options();
  options.max_queued_events = 8;
  Subscriber subscriber("127.0.0.1", port, options);
  subscriber.start();
  ASSERT_EQ(collect(subscriber, 2).size(), 2U);
  server.reset();
  server = std::make_unique<RunningServer>("epoch-2", port);
  std::this_thread::sleep_for(400ms);  // reconnected; the EpochChanged is queued and not drained
  Client client("127.0.0.1", port);
  for (int i = 0; i < 40; ++i) {
    ASSERT_TRUE(client.post(map_request("map-" + std::to_string(i))).ok());
  }
  std::this_thread::sleep_for(600ms);

  bool epoch_changed = false;
  bool plain_snapshot = false;
  for (const auto& event : subscriber.drain()) {
    epoch_changed = epoch_changed || std::holds_alternative<EpochChanged>(event);
    plain_snapshot = plain_snapshot || std::holds_alternative<SnapshotEvent>(event);
  }
  EXPECT_TRUE(epoch_changed);
  EXPECT_FALSE(plain_snapshot);
  subscriber.stop();
}

TEST(Subscriber, StopReturnsPromptlyWhileConnectingToABlackHole) {
  SubscriberOptions options = fast_options();  // default connect timeout
  Subscriber subscriber("192.0.2.1", 9, options);
  subscriber.start();
  std::this_thread::sleep_for(50ms);  // inside the first connect attempt
  const auto begin = std::chrono::steady_clock::now();
  subscriber.stop();
  EXPECT_LT(std::chrono::steady_clock::now() - begin, 1500ms);
}
