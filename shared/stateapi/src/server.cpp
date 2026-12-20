#include "astrosim/stateapi/server.hpp"

#include <httplib.h>

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <utility>
#include <variant>
#include <vector>

#include "astrosim/log/log.hpp"

namespace astrosim::stateapi {

namespace {

using nlohmann::json;

constexpr const char* kJson = "application/json";
constexpr std::size_t kRegularWorkers = 8;  ///< Pool threads beyond the stream cap, for the short routes.

/// @brief One connected event stream: a bounded queue of encoded frames, drained by the stream's writer thread.
struct Subscriber {
  explicit Subscriber(std::size_t id_in) : id(id_in) {}

  const std::size_t id;
  std::mutex mutex;
  std::condition_variable cv;
  std::deque<std::string> frames;
  bool closed = false;

  void close() {
    {
      const std::lock_guard lock(mutex);
      closed = true;
      frames.clear();
    }
    cv.notify_all();
  }
};

int status_for(ErrorCode code) {
  return code == ErrorCode::Conflict ? 409 : 400;
}

void set_json(httplib::Response& res, int status, const json& body) {
  res.status = status;
  res.set_content(body.dump(), kJson);
}

void set_error(httplib::Response& res, int status, std::string_view code, const std::string& detail) {
  set_json(res, status, json{{"error", std::string(code)}, {"detail", detail}});
}

/// @brief True for `application/json`, optionally followed by parameters such as `; charset=utf-8`.
bool is_json_content_type(std::string value) {
  const auto semicolon = value.find(';');
  if (semicolon != std::string::npos) {
    value.erase(semicolon);
  }
  const auto not_space = [](unsigned char c) { return !std::isspace(c); };
  value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
  value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
  std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) { return std::tolower(c); });
  return value == kJson;
}

}  // namespace

/// @cond INTERNAL
struct Server::Impl {
  Impl(Store& store_in, ServerOptions options_in) : store(store_in), options(std::move(options_in)) {
    // httplib's default also sets SO_REUSEPORT on Linux, which lets a second process bind the same port and split the
    // clients between two stores. Allow a quick restart (SO_REUSEADDR) but never a shared port.
    svr.set_socket_options([](socket_t sock) {
#ifdef _WIN32
      // SO_REUSEADDR on Windows would let another process hijack the port.
      httplib::set_socket_opt(sock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
#else
      httplib::set_socket_opt(sock, SOL_SOCKET, SO_REUSEADDR, 1);
#endif
    });
    svr.set_payload_max_length(options.max_body);
    // Every stream occupies a worker for its whole life. Eight more workers keep POST and health responsive.
    const std::size_t workers = options.max_streams + kRegularWorkers;
    svr.new_task_queue = [workers] { return new httplib::ThreadPool(workers); };
    svr.set_error_handler([](const httplib::Request&, httplib::Response& res) {
      if (!res.body.empty()) {
        return;
      }
      switch (res.status) {
        case 404: set_error(res, 404, "not_found", "no such route"); break;
        case 405: set_error(res, 405, "bad_request", "method not allowed"); break;
        case 413: set_error(res, 413, to_string(ErrorCode::BadRequest), "body is larger than the limit"); break;
        default: set_error(res, res.status, to_string(ErrorCode::BadRequest), "request refused"); break;
      }
    });
    svr.Get("/v1/health", [this](const httplib::Request&, httplib::Response& res) { health(res); });
    svr.Get("/v1/state", [this](const httplib::Request&, httplib::Response& res) {
      res.set_content(to_json(store.snapshot()).dump(), kJson);
    });
    svr.Post("/v1/changes", [this](const httplib::Request& req, httplib::Response& res) { change(req, res); });
    svr.Get("/v1/events", [this](const httplib::Request&, httplib::Response& res) { events(res); });
  }

  void health(httplib::Response& res) {
    const Snapshot snapshot = store.snapshot();
    set_json(res, 200,
             json{{"ok", true},
                  {"protocol", snapshot.protocol},
                  {"schemaHash", snapshot.schema_hash},
                  {"epoch", snapshot.epoch},
                  {"revision", snapshot.revision}});
  }

  void change(const httplib::Request& req, httplib::Response& res) {
    if (req.body.size() > options.max_body) {
      set_error(res, 413, to_string(ErrorCode::BadRequest), "body is larger than the limit");
      return;
    }
    if (!is_json_content_type(req.get_header_value("Content-Type"))) {
      set_error(res, 415, to_string(ErrorCode::BadRequest), "Content-Type must be application/json");
      return;
    }
    const auto request = decode_request(req.body);
    if (!request.ok()) {
      const Error& error = request.error();
      set_error(res, status_for(error.code), to_string(error.code), error.detail);
      return;
    }

    // Apply and enqueue under one lock, so every subscriber sees events in revision order.
    const std::lock_guard lock(broadcast_mutex);
    const auto applied = store.apply(request.value());
    if (!applied.ok()) {
      const Error& error = applied.error();
      if (error.code == ErrorCode::Conflict) {
        set_json(res, 409, json{{"error", to_string(error.code)}, {"revision", error.revision.value_or(0)}});
      } else {
        set_error(res, status_for(error.code), to_string(error.code), error.detail);
      }
      return;
    }
    const ChangeEvent& accepted = applied.value();
    log::info("state change accepted: kind={} source={} revision={}", kind_name(accepted.change), accepted.source,
              accepted.revision);
    if (std::holds_alternative<StateReload>(accepted.change)) {
      broadcast(encode_sse(Event{store.reload()}));
    } else {
      broadcast(encode_sse(Event{accepted}));
    }
    set_json(res, 200, json{{"accepted", true}, {"revision", accepted.revision}});
  }

  /// Caller holds `broadcast_mutex`. Never blocks: a full queue closes that subscriber.
  void broadcast(const std::string& frame) {
    for (auto& subscriber : subscribers) {
      bool overflow = false;
      {
        const std::lock_guard lock(subscriber->mutex);
        if (subscriber->closed) {
          continue;
        }
        if (subscriber->frames.size() >= options.subscriber_queue) {
          overflow = true;
        } else {
          subscriber->frames.push_back(frame);
        }
      }
      if (overflow) {
        log::warn("closing stalled event subscriber {}", subscriber->id);
        subscriber->close();
      } else {
        subscriber->cv.notify_one();
      }
    }
  }

  void events(httplib::Response& res) {
    std::shared_ptr<Subscriber> subscriber;
    {
      // The snapshot and the registration are atomic with respect to broadcasts: no event is missed or repeated.
      const std::lock_guard lock(broadcast_mutex);
      if (stopping) {
        set_error(res, 503, to_string(ErrorCode::Unavailable), "server is stopping");
        return;
      }
      if (subscribers.size() >= options.max_streams) {
        set_error(res, 503, to_string(ErrorCode::Unavailable), "too many event streams");
        return;
      }
      subscriber = std::make_shared<Subscriber>(++next_subscriber_id);
      subscriber->frames.push_back(encode_sse(Event{SnapshotEvent{store.snapshot()}}));
      subscribers.push_back(subscriber);
    }
    res.set_header("Cache-Control", "no-cache");
    res.set_chunked_content_provider(
        "text/event-stream",
        [this, subscriber](std::size_t, httplib::DataSink& sink) {
          std::vector<std::string> batch;
          {
            std::unique_lock lock(subscriber->mutex);
            subscriber->cv.wait_for(lock, options.ping_interval,
                                    [&] { return subscriber->closed || !subscriber->frames.empty(); });
            if (subscriber->closed) {
              sink.done();
              return true;
            }
            batch.assign(subscriber->frames.begin(), subscriber->frames.end());
            subscriber->frames.clear();
          }
          if (options.before_write) {
            options.before_write(subscriber->id);
          }
          if (batch.empty()) {
            batch.push_back(encode_sse_ping());
          }
          for (const std::string& frame : batch) {
            if (!sink.write(frame.data(), frame.size())) {
              return false;
            }
          }
          const std::lock_guard lock(subscriber->mutex);
          if (subscriber->closed) {
            sink.done();
          }
          return true;
        },
        [this, subscriber](bool) {
          const std::lock_guard lock(broadcast_mutex);
          std::erase(subscribers, subscriber);
        });
  }

  void stop() {
    std::vector<std::shared_ptr<Subscriber>> open;
    {
      const std::lock_guard lock(broadcast_mutex);
      stopping = true;
      open = subscribers;
    }
    for (auto& subscriber : open) {
      subscriber->close();
    }
    svr.stop();
  }

  Store& store;
  ServerOptions options;
  std::mutex broadcast_mutex;  ///< Orders apply + enqueue; guards `subscribers`, `next_subscriber_id`, `stopping`.
  std::vector<std::shared_ptr<Subscriber>> subscribers;
  std::size_t next_subscriber_id = 0;
  bool stopping = false;
  httplib::Server svr;
};
/// @endcond

Server::Server(Store& store, ServerOptions options) : impl_(std::make_unique<Impl>(store, std::move(options))) {}

Server::~Server() {
  impl_->stop();
}

bool Server::listen(const std::string& host, int port) {
  return impl_->svr.listen(host, port);
}

bool Server::bind_to_port(const std::string& host, int port) {
  return impl_->svr.bind_to_port(host, port);
}

int Server::bind_to_any_port(const std::string& host) {
  return impl_->svr.bind_to_any_port(host);
}

void Server::listen_after_bind() {
  impl_->svr.listen_after_bind();
}

void Server::stop() {
  impl_->stop();
}

}  // namespace astrosim::stateapi
