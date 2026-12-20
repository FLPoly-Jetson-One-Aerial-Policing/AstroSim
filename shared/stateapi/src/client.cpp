#include "astrosim/stateapi/client.hpp"

#include <httplib.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>

#include "astrosim/stateapi/version.hpp"

namespace astrosim::stateapi {

namespace {

using nlohmann::json;

constexpr const char* kJson = "application/json";
constexpr std::chrono::milliseconds kRequestTimeout{2000};

void apply_timeouts(httplib::Client& client, std::chrono::milliseconds connect, std::chrono::milliseconds io) {
  client.set_connection_timeout(connect);
  client.set_read_timeout(io);
  client.set_write_timeout(io);
}

Error unavailable(const std::string& what, const httplib::Result& result) {
  return Error{ErrorCode::Unavailable, what + ": " + httplib::to_string(result.error())};
}

std::optional<ErrorCode> error_code_from_name(const std::string& name) {
  for (const ErrorCode code : {ErrorCode::BadRequest, ErrorCode::UnknownKind, ErrorCode::InvalidPayload,
                               ErrorCode::Conflict, ErrorCode::Unavailable, ErrorCode::Incompatible}) {
    if (to_string(code) == name) {
      return code;
    }
  }
  return std::nullopt;
}

/// Map a non-200 reply to an error, using the server's error body when it has one.
Error error_from_reply(const httplib::Response& res) {
  const json body = json::parse(res.body, nullptr, false);
  std::optional<ErrorCode> code;
  std::string detail = "HTTP " + std::to_string(res.status);
  std::optional<std::uint64_t> revision;
  if (body.is_object()) {
    if (const auto it = body.find("error"); it != body.end() && it->is_string()) {
      code = error_code_from_name(it->get<std::string>());
    }
    if (const auto it = body.find("detail"); it != body.end() && it->is_string()) {
      detail = it->get<std::string>();
    }
    if (const auto it = body.find("revision"); it != body.end() && it->is_number_unsigned()) {
      revision = it->get<std::uint64_t>();
    }
  }
  if (!code.has_value()) {
    code = res.status == 409 ? ErrorCode::Conflict : res.status >= 500 ? ErrorCode::Unavailable : ErrorCode::BadRequest;
  }
  if (*code == ErrorCode::Conflict) {
    if (!revision.has_value()) {
      detail = "conflict: " + detail;
    } else {
      detail = "base revision is stale; the current revision is " + std::to_string(*revision);
    }
    return Error{*code, std::move(detail), revision};
  }
  return Error{*code, std::move(detail)};
}

std::string join(const std::vector<std::string>& messages) {
  std::string out;
  for (const auto& message : messages) {
    out += out.empty() ? message : "; " + message;
  }
  return out;
}

}  // namespace

Client::Client(std::string host, int port, std::chrono::milliseconds timeout)
    : host_(std::move(host)), port_(port), timeout_(timeout) {}

Result<Snapshot> Client::get_state() {
  httplib::Client http(host_, port_);
  apply_timeouts(http, timeout_, timeout_);
  const auto res = http.Get("/v1/state");
  if (!res) {
    return unavailable("GET /v1/state", res);
  }
  if (res->status != 200) {
    return error_from_reply(*res);
  }
  const json body = json::parse(res->body, nullptr, false);
  auto snapshot = snapshot_from_json(body, Decode::Lenient);
  if (!snapshot.ok()) {
    return Error{ErrorCode::Unavailable, "bad state reply: " + snapshot.error().detail};
  }
  const auto compatibility = check_protocol(snapshot.value().protocol, snapshot.value().schema_hash);
  if (compatibility == Compatibility::IncompatibleMajor || compatibility == Compatibility::Malformed) {
    return Error{ErrorCode::Incompatible, "server protocol " + snapshot.value().protocol + " is not compatible"};
  }
  return std::move(snapshot.value());
}

Result<std::uint64_t> Client::post(const ChangeRequest& request) {
  if (const auto errors = validate(request.change); !errors.empty()) {
    return Error{ErrorCode::InvalidPayload, join(errors)};
  }
  if (!is_valid_source(request.source)) {
    return Error{ErrorCode::BadRequest, "source: must be a string of 1 to 64 printable ASCII characters"};
  }
  httplib::Client http(host_, port_);
  apply_timeouts(http, timeout_, timeout_);
  const auto res = http.Post("/v1/changes", encode_request(request), kJson);
  if (!res) {
    return unavailable("POST /v1/changes", res);
  }
  if (res->status != 200) {
    return error_from_reply(*res);
  }
  const json body = json::parse(res->body, nullptr, false);
  if (!body.is_object() || !body.contains("revision") || !body["revision"].is_number_unsigned()) {
    return Error{ErrorCode::Unavailable, "bad reply to POST /v1/changes"};
  }
  return body["revision"].get<std::uint64_t>();
}

// ---------------------------------------------------------------------------------------------------------------------

/// @cond INTERNAL
struct Subscriber::Impl {
  enum class Outcome { Retry, Halt, Stopped };

  Impl(std::string host_in, int port_in, SubscriberOptions options_in)
      : host(std::move(host_in)), port(port_in), options(options_in) {}

  void start() {
    const std::lock_guard lifecycle(lifecycle_mutex);
    if (thread.joinable()) {
      if (!finished) {
        return;
      }
      thread.join();
    }
    {
      const std::lock_guard lock(mutex);
      stop_requested = false;
      warned_minor = false;
      warned_unknown.clear();
    }
    finished = false;
    thread = std::thread([this] {
      run();
      finished = true;
    });
  }

  void stop() {
    const std::lock_guard lifecycle(lifecycle_mutex);
    {
      const std::lock_guard lock(mutex);
      stop_requested = true;
      if (active != nullptr) {
        active->stop();  // shuts the socket down so a blocked read returns
      }
    }
    cv.notify_all();
    if (thread.joinable()) {
      thread.join();
    }
  }

  std::vector<SubscriberEvent> drain() {
    const std::lock_guard lock(mutex);
    std::vector<SubscriberEvent> out(std::make_move_iterator(events.begin()), std::make_move_iterator(events.end()));
    events.clear();
    return out;
  }

  std::string last_error() {
    const std::lock_guard lock(mutex);
    return error;
  }

  void push(SubscriberEvent event) {
    const std::lock_guard lock(mutex);
    events.push_back(std::move(event));
  }

  /// Queue an event from the stream. Returns false when the queue was full: the backlog (and this event) is dropped
  /// and the caller must close the stream, so the reconnect delivers a snapshot of the full current state.
  bool push_bounded(SubscriberEvent event) {
    const std::lock_guard lock(mutex);
    if (events.size() < options.max_queued_events) {
      events.push_back(std::move(event));
      return true;
    }
    // A dropped reload marker must not be lost: the next snapshot is reported as one.
    const auto is_reload = [](const SubscriberEvent& e) {
      return std::holds_alternative<EpochChanged>(e) || std::holds_alternative<ReloadEvent>(e);
    };
    reload_dropped = reload_dropped || is_reload(event) || std::any_of(events.begin(), events.end(), is_reload);
    events.clear();
    return false;
  }

  void set_error(std::string message) {
    const std::lock_guard lock(mutex);
    error = std::move(message);
  }

  bool stopping() {
    const std::lock_guard lock(mutex);
    return stop_requested;
  }

  void run() {
    auto backoff = options.backoff_min;
    while (!stopping()) {
      bool got_snapshot = false;
      Outcome outcome = Outcome::Retry;
      try {
        outcome = attempt(got_snapshot);
      } catch (const std::exception& e) {
        set_error(std::string("unexpected error: ") + e.what());
      }
      if (outcome != Outcome::Retry) {
        return;
      }
      auto delay = backoff;
      backoff = got_snapshot ? options.backoff_min : std::min(backoff * 2, options.backoff_max);
      if (got_snapshot) {
        delay = options.backoff_min;
      }
      std::unique_lock lock(mutex);
      if (cv.wait_for(lock, delay, [&] { return stop_requested; })) {
        return;
      }
    }
  }

  /// Handle the protocol advertised by the server. Returns true if the subscriber must give up.
  bool check_version(const std::string& protocol, const std::string& schema_hash) {
    switch (check_protocol(protocol, schema_hash)) {
      case Compatibility::Same: return false;
      case Compatibility::NewerOrOlderMinor: {
        bool first = false;
        {
          const std::lock_guard lock(mutex);
          first = !warned_minor;
          warned_minor = true;
        }
        if (first) {
          warn("state API protocol " + protocol + " differs from this build's " + std::string(kProtocol) +
               " in minor version or schema");
        }
        return false;
      }
      case Compatibility::Malformed:  // a protocol that cannot be read cannot be trusted either
      case Compatibility::IncompatibleMajor: {
        std::string message = "state API protocol " + protocol + " is not compatible with " + std::string(kProtocol);
        set_error(message);
        push(VersionProblem{std::move(message)});
        return true;
      }
    }
    return false;
  }

  /// Log a change kind or event name this build does not know, once per name. Subscriber thread only.
  void warn_unknown_once(const std::string& what) {
    if (warned_unknown.insert(what).second) {
      warn("state API: skipping unknown '" + what + "' (the server may be on a newer minor version)");
    }
  }

  /// Hand a warning to the owner's sink, if there is one. Subscriber thread only.
  void warn(const std::string& message) const {
    if (options.on_warning) {
      options.on_warning(message);
    }
  }

  /// One connection: health check, then the stream until it ends.
  Outcome attempt(bool& got_snapshot) {
    httplib::Client http(host, port);
    apply_timeouts(http, options.connect_timeout, kRequestTimeout);
    {
      const std::lock_guard lock(mutex);
      if (stop_requested) {
        return Outcome::Stopped;
      }
      active = &http;
    }
    const struct Release {
      Impl& self;
      ~Release() {
        const std::lock_guard lock(self.mutex);
        self.active = nullptr;
      }
    } release{*this};

    const auto health = http.Get("/v1/health");
    if (!health) {
      set_error("health check failed: " + httplib::to_string(health.error()));
      return Outcome::Retry;
    }
    if (health->status != 200) {
      set_error("health check answered HTTP " + std::to_string(health->status));
      return Outcome::Retry;
    }
    const json info = json::parse(health->body, nullptr, false);
    if (info.is_object() && info.value("protocol", json()).is_string() &&
        info.value("schemaHash", json()).is_string()) {
      if (check_version(info["protocol"].get<std::string>(), info["schemaHash"].get<std::string>())) {
        return Outcome::Halt;
      }
    }

    http.set_read_timeout(options.stale_timeout);
    SseParser parser;
    bool halted = false;
    bool connected = false;
    std::string stream_error;
    const auto receiver = [&](const char* data, std::size_t length) {
      if (stopping()) {
        return false;
      }
      for (const SseMessage& message : parser.feed(std::string_view(data, length))) {
        const auto event = decode_event(message);
        bool queued = true;
        if (!event.ok()) {
          if (event.error().code == ErrorCode::UnknownKind) {
            // A newer minor version may add kinds and events; old clients ignore them.
            warn_unknown_once(event.error().detail);
            continue;
          }
          stream_error = "bad event: " + event.error().detail;
          return false;
        }
        if (const auto* snapshot = std::get_if<SnapshotEvent>(&event.value())) {
          if (check_version(snapshot->snapshot.protocol, snapshot->snapshot.schema_hash)) {
            halted = true;
            return false;
          }
          if (!connected) {
            connected = true;
            got_snapshot = true;
            push(Connected{true});
          }
          const bool new_epoch = reload_dropped || (epoch.has_value() && *epoch != snapshot->snapshot.epoch);
          reload_dropped = false;
          epoch = snapshot->snapshot.epoch;
          queued = new_epoch ? push_bounded(EpochChanged{snapshot->snapshot}) : push_bounded(*snapshot);
        } else if (!connected) {
          stream_error = "stream did not start with a snapshot";
          return false;
        } else if (const auto* change = std::get_if<ChangeEvent>(&event.value())) {
          queued = push_bounded(*change);
        } else {
          queued = push_bounded(std::get<ReloadEvent>(event.value()));
        }
        if (!queued) {
          stream_error = "event queue overflow (the owner is not draining): reconnecting for a fresh snapshot";
          return false;
        }
      }
      if (parser.failed()) {
        stream_error = "event larger than the limit";
        return false;
      }
      return true;
    };
    const auto result = http.Get("/v1/events", receiver);

    if (stopping()) {
      return Outcome::Stopped;  // a deliberate stop is not a lost connection
    }
    if (connected) {
      push(Connected{false});
    }
    if (halted) {
      return Outcome::Halt;
    }
    if (!stream_error.empty()) {
      set_error(stream_error);
    } else if (!result) {
      set_error("event stream: " + httplib::to_string(result.error()));
    } else if (result->status != 200) {
      set_error("event stream answered HTTP " + std::to_string(result->status));
    } else {
      set_error("event stream closed by the server");
    }
    return Outcome::Retry;
  }

  const std::string host;
  const int port;
  const SubscriberOptions options;

  std::mutex lifecycle_mutex;  ///< Serialises start() and stop().
  std::thread thread;
  std::atomic<bool> finished{false};

  std::mutex mutex;  ///< Guards everything below.
  std::condition_variable cv;
  std::deque<SubscriberEvent> events;
  std::string error;
  bool stop_requested = false;
  bool warned_minor = false;
  httplib::Client* active = nullptr;
  std::optional<std::string> epoch;      ///< Only touched by the subscriber thread.
  std::set<std::string> warned_unknown;  ///< Unknown kinds and events already warned about; subscriber thread only.
  bool reload_dropped = false;           ///< An overflow discarded a reload; only the subscriber thread uses it.
};
/// @endcond

Subscriber::Subscriber(std::string host, int port, SubscriberOptions options)
    : impl_(std::make_unique<Impl>(std::move(host), port, options)) {}

Subscriber::~Subscriber() {
  impl_->stop();
}

void Subscriber::start() {
  impl_->start();
}

void Subscriber::stop() {
  impl_->stop();
}

std::vector<SubscriberEvent> Subscriber::drain() {
  return impl_->drain();
}

std::string Subscriber::last_error() const {
  return impl_->last_error();
}

}  // namespace astrosim::stateapi
