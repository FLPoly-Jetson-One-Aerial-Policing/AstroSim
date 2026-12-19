#include <gtest/gtest.h>
#include <httplib.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "astrosim/stateapi/server.hpp"

using namespace astrosim::stateapi;
using nlohmann::json;
using namespace std::chrono_literals;

namespace {

std::string change_body(const std::string& map_id, const std::string& base = "") {
  std::string body = R"({"kind":"map.set","source":"test",)";
  if (!base.empty()) {
    body += R"("baseRevision":)" + base + ",";
  }
  return body + R"("payload":{"id":")" + map_id + R"("}})";
}

/// Reads /v1/events on its own thread and records what arrives.
class SseReader {
 public:
  SseReader(int port) : thread_([this, port] { run(port); }) {}
  ~SseReader() {
    stop_ = true;
    thread_.join();
  }

  template <class Pred>
  bool wait_for(Pred pred, std::chrono::milliseconds timeout = 5s) {
    std::unique_lock lock(mutex_);
    return cv_.wait_for(lock, timeout, [&] { return pred(*this); });
  }

  // These are called from wait_for predicates, which hold the lock.
  const std::vector<SseMessage>& messages() const { return messages_; }
  const std::string& raw() const { return raw_; }
  bool finished() const { return finished_; }

 private:
  void run(int port) {
    httplib::Client client("127.0.0.1", port);
    client.set_read_timeout(10, 0);
    client.Get("/v1/events", [this](const char* data, std::size_t length) {
      const std::lock_guard lock(mutex_);
      raw_.append(data, length);
      for (auto& message : parser_.feed(std::string_view(data, length))) {
        messages_.push_back(std::move(message));
      }
      cv_.notify_all();
      return !stop_.load();
    });
    const std::lock_guard lock(mutex_);
    finished_ = true;
    cv_.notify_all();
  }

  std::mutex mutex_;
  std::condition_variable cv_;
  std::vector<SseMessage> messages_;
  std::string raw_;
  SseParser parser_;
  bool finished_ = false;
  std::atomic<bool> stop_{false};
  std::thread thread_;
};

class ServerTest : public ::testing::Test {
 protected:
  void start(ServerOptions options = {50ms, 256, 64 * 1024, 16, {}}) {
    server_ = std::make_unique<Server>(store_, std::move(options));
    port_ = server_->bind_to_any_port("127.0.0.1");
    ASSERT_GT(port_, 0);
    thread_ = std::thread([this] { server_->listen_after_bind(); });
  }

  void TearDown() override {
    if (server_) {
      server_->stop();
    }
    if (thread_.joinable()) {
      thread_.join();
    }
  }

  httplib::Client client() {
    httplib::Client c("127.0.0.1", port_);
    c.set_read_timeout(10, 0);
    return c;
  }

  httplib::Result post(const std::string& body, const std::string& content_type = "application/json") {
    auto c = client();
    return c.Post("/v1/changes", body, content_type);
  }

  Store store_{"test-epoch"};
  std::unique_ptr<Server> server_;
  std::thread thread_;
  int port_ = 0;
};

}  // namespace

TEST_F(ServerTest, HealthReportsProtocolEpochAndRevision) {
  start();
  auto c = client();
  const auto res = c.Get("/v1/health");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  EXPECT_EQ(res->get_header_value("Content-Type"), "application/json");
  const json body = json::parse(res->body);
  EXPECT_EQ(body, (json{{"ok", true},
                        {"protocol", std::string(kProtocol)},
                        {"schemaHash", std::string(kSchemaHash)},
                        {"epoch", "test-epoch"},
                        {"revision", 0}}));
}

TEST_F(ServerTest, StateEqualsStoreSnapshot) {
  start();
  ASSERT_EQ(post(change_body("campus"))->status, 200);
  auto c = client();
  const auto res = c.Get("/v1/state");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  const auto parsed = snapshot_from_json(json::parse(res->body));
  ASSERT_TRUE(parsed.ok());
  EXPECT_EQ(parsed.value(), store_.snapshot());
  EXPECT_EQ(parsed.value().settings.map.id, "campus");
}

TEST_F(ServerTest, AcceptedChangeAnswers200WithRevision) {
  start();
  const auto res = post(change_body("campus"));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 200);
  EXPECT_EQ(json::parse(res->body), (json{{"accepted", true}, {"revision", 1}}));
  EXPECT_EQ(store_.snapshot().revision, 1U);
}

TEST_F(ServerTest, ContentTypeMayCarryACharset) {
  start();
  EXPECT_EQ(post(change_body("campus"), "application/json; charset=utf-8")->status, 200);
}

TEST_F(ServerTest, UnknownKindIs400) {
  start();
  const auto res = post(R"({"kind":"nope.set","source":"t","payload":{}})");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 400);
  const json body = json::parse(res->body);
  EXPECT_EQ(body["error"], "unknown_kind");
  EXPECT_TRUE(body["detail"].is_string());
}

TEST_F(ServerTest, InvalidPayloadIs400) {
  start();
  const auto res = post(R"({"kind":"map.set","source":"t","payload":{"id":"Not Valid!"}})");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 400);
  EXPECT_EQ(json::parse(res->body)["error"], "invalid_payload");
  EXPECT_EQ(store_.snapshot().revision, 0U);
}

TEST_F(ServerTest, HostileRequestsAreRefusedAndLeaveTheRevisionAlone) {
  start();
  ASSERT_EQ(post(change_body("campus"))->status, 200);

  struct Case {
    std::string name;
    std::string body;
    std::string content_type;
    int status;
    std::string error;
  };
  const std::string padding(70 * 1024, 'x');
  const std::vector<Case> cases = {
      {"oversize", R"({"kind":"map.set","source":"t","payload":{"id":")" + padding + R"("}})", "application/json", 413,
       "bad_request"},
      {"not json", "{nope", "application/json", 400, "bad_request"},
      {"not an object", "[1,2]", "application/json", 400, "bad_request"},
      {"missing kind", R"({"source":"t","payload":{}})", "application/json", 400, "bad_request"},
      {"empty source", R"({"kind":"state.reload","source":"","payload":{}})", "application/json", 400, "bad_request"},
      {"long source", R"({"kind":"state.reload","source":")" + std::string(65, 's') + R"(","payload":{}})",
       "application/json", 400, "bad_request"},
      {"unknown key", R"({"kind":"state.reload","source":"t","payload":{},"extra":1})", "application/json", 400,
       "bad_request"},
      {"wrong content type", change_body("other"), "text/plain", 415, "bad_request"},
  };
  for (const auto& c : cases) {
    const auto res = post(c.body, c.content_type);
    ASSERT_TRUE(res) << c.name;
    EXPECT_EQ(res->status, c.status) << c.name;
    EXPECT_EQ(json::parse(res->body)["error"], c.error) << c.name;
    EXPECT_EQ(store_.snapshot().revision, 1U) << c.name;
    EXPECT_EQ(store_.snapshot().settings.map.id, "campus") << c.name;
  }
}

TEST_F(ServerTest, ASecondServerCannotBindTheSamePort) {
  start();
  Store other_store{"other-epoch"};
  Server other(other_store, ServerOptions{});
  EXPECT_FALSE(other.bind_to_port("127.0.0.1", port_));
}

TEST_F(ServerTest, UnknownRouteIs404Json) {
  start();
  auto c = client();
  const auto res = c.Get("/v1/nope");
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 404);
  EXPECT_EQ(json::parse(res->body)["error"], "not_found");
}

TEST_F(ServerTest, RacingWritersWithTheSameBaseRevisionGetOneAcceptAndOneConflict) {
  start();
  std::atomic<bool> go{false};
  std::vector<int> statuses(2, 0);
  std::vector<std::string> bodies(2);
  std::vector<std::thread> threads;
  for (int i = 0; i < 2; ++i) {
    threads.emplace_back([&, i] {
      while (!go) {
        std::this_thread::yield();
      }
      const auto res = post(change_body(i == 0 ? "alpha" : "beta", "0"));
      statuses[i] = res ? res->status : -1;
      bodies[i] = res ? res->body : "";
    });
  }
  go = true;
  for (auto& t : threads) {
    t.join();
  }
  const int ok = (statuses[0] == 200) + (statuses[1] == 200);
  const int conflict = (statuses[0] == 409) + (statuses[1] == 409);
  EXPECT_EQ(ok, 1);
  EXPECT_EQ(conflict, 1);
  const std::string& loser = statuses[0] == 409 ? bodies[0] : bodies[1];
  EXPECT_EQ(json::parse(loser), (json{{"error", "conflict"}, {"revision", 1}}));
  EXPECT_EQ(store_.snapshot().revision, 1U);
}

TEST_F(ServerTest, StreamSendsSnapshotThenChangeThenReloadAndPings) {
  start();
  SseReader reader(port_);
  ASSERT_TRUE(reader.wait_for([](const SseReader& r) { return r.messages().size() >= 1; }));
  EXPECT_EQ(reader.messages()[0].event, "snapshot");

  ASSERT_EQ(post(change_body("campus"))->status, 200);
  ASSERT_EQ(post(R"({"kind":"state.reload","source":"t","payload":{}})")->status, 200);
  ASSERT_TRUE(reader.wait_for([](const SseReader& r) { return r.messages().size() >= 3; }));

  const auto& messages = reader.messages();
  EXPECT_EQ(messages[1].event, "change");
  EXPECT_EQ(messages[1].id, "1");
  EXPECT_EQ(messages[2].event, "reload");
  EXPECT_EQ(messages[2].id, "1");
  const auto change = decode_event(messages[1]);
  ASSERT_TRUE(change.ok());
  EXPECT_EQ(std::get<ChangeEvent>(change.value()).source, "test");
  const auto reload = decode_event(messages[2]);
  ASSERT_TRUE(reload.ok());
  EXPECT_EQ(std::get<ReloadEvent>(reload.value()).snapshot, store_.snapshot());

  EXPECT_TRUE(reader.wait_for([](const SseReader& r) { return r.raw().find(": ping") != std::string::npos; }, 200ms));
}

TEST_F(ServerTest, EventsReachSubscribersInRevisionOrder) {
  start();
  SseReader reader(port_);
  ASSERT_TRUE(reader.wait_for([](const SseReader& r) { return !r.messages().empty(); }));
  constexpr int kPerThread = 10;
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&, t] {
      for (int i = 0; i < kPerThread; ++i) {
        post(change_body("w" + std::to_string(t)));
      }
    });
  }
  for (auto& t : threads) {
    t.join();
  }
  ASSERT_TRUE(reader.wait_for([](const SseReader& r) { return r.messages().size() >= 1 + 4 * kPerThread; }));
  std::uint64_t last = 0;
  for (std::size_t i = 1; i < 1 + 4 * kPerThread; ++i) {
    const std::uint64_t revision = std::stoull(reader.messages()[i].id);
    EXPECT_EQ(revision, last + 1);
    last = revision;
  }
}

TEST_F(ServerTest, StalledSubscriberIsClosedWithoutBlockingOthers) {
  std::mutex mutex;
  std::condition_variable cv;
  bool stalled_entered = false;
  bool release = false;
  ServerOptions options{50ms, 4, 64 * 1024, 16, {}};
  options.before_write = [&](std::size_t id) {
    if (id != 1) {
      return;
    }
    std::unique_lock lock(mutex);
    stalled_entered = true;
    cv.notify_all();
    cv.wait_for(lock, 10s, [&] { return release; });
  };
  start(std::move(options));

  SseReader stalled(port_);  // subscriber 1: its first write blocks, as if its socket were full
  {
    std::unique_lock lock(mutex);
    ASSERT_TRUE(cv.wait_for(lock, 5s, [&] { return stalled_entered; }));
  }
  SseReader healthy(port_);
  ASSERT_TRUE(healthy.wait_for([](const SseReader& r) { return !r.messages().empty(); }));

  for (int i = 0; i < 5; ++i) {
    const auto begin = std::chrono::steady_clock::now();
    const auto res = post(change_body("m" + std::to_string(i)));
    const auto elapsed = std::chrono::steady_clock::now() - begin;
    ASSERT_TRUE(res);
    EXPECT_EQ(res->status, 200);
    EXPECT_LT(elapsed, 100ms) << "post " << i;
  }
  ASSERT_TRUE(healthy.wait_for([](const SseReader& r) { return r.messages().size() >= 6; }));
  EXPECT_EQ(healthy.messages().back().id, "5");

  {
    const std::lock_guard lock(mutex);
    release = true;
  }
  cv.notify_all();
  EXPECT_TRUE(stalled.wait_for([](const SseReader& r) { return r.finished(); }));
  EXPECT_FALSE(healthy.finished());
}

TEST_F(ServerTest, StopEndsOpenStreams) {
  start();
  SseReader reader(port_);
  ASSERT_TRUE(reader.wait_for([](const SseReader& r) { return !r.messages().empty(); }));
  server_->stop();
  EXPECT_TRUE(reader.wait_for([](const SseReader& r) { return r.finished(); }));
}

TEST_F(ServerTest, StreamsOverTheCapGet503AndOtherRoutesStayResponsive) {
  ServerOptions options{50ms, 256, 64 * 1024, 2, {}};
  start(std::move(options));
  SseReader first(port_);
  SseReader second(port_);
  ASSERT_TRUE(first.wait_for([](const SseReader& r) { return !r.messages().empty(); }));
  ASSERT_TRUE(second.wait_for([](const SseReader& r) { return !r.messages().empty(); }));

  auto c = client();
  const auto refused = c.Get("/v1/events");
  ASSERT_TRUE(refused);
  EXPECT_EQ(refused->status, 503);
  EXPECT_EQ(json::parse(refused->body), (json{{"error", "unavailable"}, {"detail", "too many event streams"}}));

  const auto begin = std::chrono::steady_clock::now();
  const auto health = client().Get("/v1/health");
  const auto posted = post(change_body("campus"));
  const auto elapsed = std::chrono::steady_clock::now() - begin;
  ASSERT_TRUE(health);
  ASSERT_TRUE(posted);
  EXPECT_EQ(health->status, 200);
  EXPECT_EQ(posted->status, 200);
  EXPECT_LT(elapsed, 500ms);
}

TEST_F(ServerTest, ConflictBodyCarriesTheCurrentRevision) {
  start();
  ASSERT_EQ(post(change_body("campus"))->status, 200);
  const auto res = post(change_body("other", "0"));
  ASSERT_TRUE(res);
  EXPECT_EQ(res->status, 409);
  EXPECT_EQ(json::parse(res->body), (json{{"error", "conflict"}, {"revision", 1}}));
}
