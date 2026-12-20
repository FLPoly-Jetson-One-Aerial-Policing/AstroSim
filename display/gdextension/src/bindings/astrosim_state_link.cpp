#include "bindings/astrosim_state_link.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <variant>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "bindings/properties.hpp"

namespace astrosim::bindings {

namespace {

using godot::UtilityFunctions;

constexpr std::size_t kMaxSourceBytes = 64;
constexpr std::chrono::milliseconds kRequestTimeout{1000};

godot::String to_godot(const std::string& text) {
  return godot::String::utf8(text.c_str(), static_cast<int64_t>(text.size()));
}

std::string to_std(const godot::String& text) {
  const godot::CharString utf8 = text.utf8();
  return std::string(utf8.get_data(), static_cast<std::size_t>(utf8.length()));
}

/// Make `text` a valid request source: every byte that is not printable ASCII (control characters and each byte of a
/// multi-byte character) becomes '_', then it is cut to at most `limit` bytes. The server refuses anything else.
std::string sanitize_source(std::string text, std::size_t limit) {
  for (char& c : text) {
    if (static_cast<unsigned char>(c) < 0x20U || static_cast<unsigned char>(c) > 0x7EU) c = '_';
  }
  if (text.size() > limit) text.resize(limit);
  return text;
}

/// The outcome of one request, in the form poll() reports it.
struct Finished {
  std::int64_t id = 0;
  bool accepted = false;
  std::string error;
};

}  // namespace

/// Everything that belongs to a running link: the event subscriber and the request worker thread.
struct AstroSimStateLink::Runtime {
  Runtime(const std::string& host, int port)
      : subscriber(host, port, subscriber_options()), client(host, port, kRequestTimeout), worker([this] { run(); }) {
    subscriber.start();
  }

  ~Runtime() {
    {
      const std::lock_guard lock(mutex);
      stopping = true;
    }
    cv.notify_all();
    subscriber.stop();
    worker.join();
  }

  Runtime(const Runtime&) = delete;
  Runtime& operator=(const Runtime&) = delete;

  /// The subscriber thread reports warnings here. It must not call Godot, so they wait for poll() on the main thread.
  stateapi::SubscriberOptions subscriber_options() {
    stateapi::SubscriberOptions options;
    options.on_warning = [this](std::string_view message) {
      const std::lock_guard lock(mutex);
      warnings.emplace_back(message);
    };
    return options;
  }

  std::vector<std::string> take_warnings() {
    const std::lock_guard lock(mutex);
    std::vector<std::string> out(std::move(warnings));
    warnings.clear();
    return out;
  }

  void submit(std::int64_t id, stateapi::ChangeRequest request) {
    {
      const std::lock_guard lock(mutex);
      pending.emplace_back(id, std::move(request));
    }
    cv.notify_one();
  }

  std::vector<Finished> take_finished() {
    const std::lock_guard lock(mutex);
    std::vector<Finished> out(std::move(finished));
    finished.clear();
    return out;
  }

  /// Worker thread: send queued requests one at a time.
  void run() {
    for (;;) {
      std::pair<std::int64_t, stateapi::ChangeRequest> next;
      {
        std::unique_lock lock(mutex);
        cv.wait(lock, [this] { return stopping || !pending.empty(); });
        if (stopping) return;
        next = std::move(pending.front());
        pending.pop_front();
      }
      Finished result;
      result.id = next.first;
      try {
        const auto outcome = client.post(next.second);
        result.accepted = outcome.ok();
        if (!outcome.ok()) {
          const stateapi::Error& error = outcome.error();
          result.error = std::string(stateapi::to_string(error.code));
          if (!error.detail.empty()) result.error += ": " + error.detail;
        }
      } catch (const std::exception& e) {
        result.error = std::string("unavailable: ") + e.what();
      }
      const std::lock_guard lock(mutex);
      finished.push_back(std::move(result));
    }
  }

  stateapi::Subscriber subscriber;
  stateapi::Client client;
  std::mutex mutex;  ///< Guards the members below.
  std::condition_variable cv;
  std::deque<std::pair<std::int64_t, stateapi::ChangeRequest>> pending;
  std::vector<Finished> finished;
  std::vector<std::string> warnings;
  bool stopping = false;
  std::thread worker;  ///< Declared last: it starts running as soon as it is constructed.
};

AstroSimStateLink::AstroSimStateLink() {
  settings_ = AstroSimSettings::from_core(core_settings_);
}

AstroSimStateLink::~AstroSimStateLink() = default;

void AstroSimStateLink::_ready() {
  apply_poll_mode();
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  if (autostart_) start();
}

void AstroSimStateLink::start() {
  if (godot::Engine::get_singleton()->is_editor_hint()) return;
  stop();
  next_request_id_ = 1;
  last_stream_error_.clear();
  connections_ = 0;
  runtime_ = std::make_unique<Runtime>(to_std(host_), static_cast<int>(port_));
  ++runtime_generation_;
  running_ = true;
}

void AstroSimStateLink::stop() {
  runtime_.reset();
  ++runtime_generation_;
  running_ = false;
  awaiting_snapshot_ = false;
  if (connected_) {
    connected_ = false;
    emit_signal("connection_changed", false);
  }
}

void AstroSimStateLink::replace_settings(const stateapi::Snapshot& snapshot) {
  core_settings_ = snapshot.settings;
  revision_ = snapshot.revision;
  settings_ = AstroSimSettings::from_core(core_settings_);
}

void AstroSimStateLink::finish_connecting() {
  if (!awaiting_snapshot_) return;
  awaiting_snapshot_ = false;
  connected_ = true;
  if (++connections_ > 1) ++reconnects_;
  emit_signal("connection_changed", true);
}

void AstroSimStateLink::set_error(const std::string& message) {
  last_error_ = message;
}

void AstroSimStateLink::apply_event(const stateapi::SubscriberEvent& event) {
  ++received_;
  if (const auto* link = std::get_if<stateapi::Connected>(&event)) {
    if (link->connected) {
      // Wait for the snapshot, so a connection_changed(true) handler already sees the current settings.
      awaiting_snapshot_ = true;
    } else {
      awaiting_snapshot_ = false;
      if (connected_) {
        connected_ = false;
        emit_signal("connection_changed", false);
      }
    }
  } else if (const auto* problem = std::get_if<stateapi::VersionProblem>(&event)) {
    set_error(problem->message);
    UtilityFunctions::push_warning("AstroSimStateLink: ", to_godot(problem->message));
    awaiting_snapshot_ = false;
    // Always report it, even if the link never connected: listeners show "incompatible", not "still connecting".
    connected_ = false;
    emit_signal("connection_changed", false);
  } else if (const auto* first = std::get_if<stateapi::SnapshotEvent>(&event)) {
    // After the first snapshot, a snapshot that differs from the cache means changes were missed (a reconnect to the
    // same run, or an overflow): tell listeners to re-read everything.
    const bool resync =
        have_snapshot_ && (first->snapshot.revision != revision_ || first->snapshot.settings != core_settings_);
    replace_settings(first->snapshot);
    have_snapshot_ = true;
    finish_connecting();
    if (resync) emit_signal("state_reloaded", settings_);
  } else if (const auto* restarted = std::get_if<stateapi::EpochChanged>(&event)) {
    replace_settings(restarted->snapshot);
    have_snapshot_ = true;
    finish_connecting();
    emit_signal("state_reloaded", settings_);
  } else if (const auto* change = std::get_if<stateapi::ChangeEvent>(&event)) {
    stateapi::apply(core_settings_, change->change);
    revision_ = change->revision;
    settings_ = AstroSimSettings::from_core(core_settings_);
    emit_change(*change);
  } else if (const auto* reload = std::get_if<stateapi::ReloadEvent>(&event)) {
    replace_settings(reload->snapshot);
    emit_signal("state_reloaded", settings_);
  }
}

void AstroSimStateLink::poll() {
  if (!runtime_) return;
  // A handler may call stop() or start(). Either one ends this runtime, so events drained from it are stale and must
  // not be applied. The generation tells them apart even if a new runtime reuses the old one's address.
  const std::uint64_t generation = runtime_generation_;
  const auto same_runtime = [&] { return runtime_ && runtime_generation_ == generation; };
  const std::vector<stateapi::SubscriberEvent> events = runtime_->subscriber.drain();
  for (const std::string& warning : runtime_->take_warnings()) {
    UtilityFunctions::push_warning("AstroSimStateLink: ", to_godot(warning));
  }
  for (const stateapi::SubscriberEvent& event : events) {
    if (!same_runtime()) return;
    apply_event(event);
  }
  if (!same_runtime()) return;
  if (const std::string stream_error = runtime_->subscriber.last_error(); stream_error != last_stream_error_) {
    last_stream_error_ = stream_error;
    if (!stream_error.empty()) set_error(stream_error);
  }
  for (const Finished& result : runtime_->take_finished()) {
    if (!result.accepted) {
      ++requests_failed_;
      set_error("request " + std::to_string(result.id) + ": " + result.error);
    }
    emit_signal("request_finished", result.id, result.accepted, to_godot(result.error));
    if (!same_runtime()) return;
  }
}

godot::String AstroSimStateLink::get_last_error() const {
  return to_godot(last_error_);
}

godot::Dictionary AstroSimStateLink::get_stats() const {
  godot::Dictionary d;
  d["received"] = static_cast<int64_t>(received_);
  d["requests_sent"] = static_cast<int64_t>(requests_sent_);
  d["requests_failed"] = static_cast<int64_t>(requests_failed_);
  d["reconnects"] = static_cast<int64_t>(reconnects_);
  d["connected"] = connected_;
  return d;
}

std::string AstroSimStateLink::request_source() const {
  const godot::String where = is_inside_tree() ? godot::String(get_path()) : godot::String(get_name());
  return sanitize_source("godot:" + to_std(where), kMaxSourceBytes);
}

int AstroSimStateLink::reject_request(const char* method, const std::vector<std::string>& errors) {
  std::string message = std::string(method) + ":";
  for (std::size_t i = 0; i < errors.size(); ++i) {
    message += (i == 0 ? " " : "; ") + errors[i];
  }
  set_error(message);
  UtilityFunctions::push_error("AstroSimStateLink.", to_godot(message));
  return -1;
}

int AstroSimStateLink::enqueue_request(stateapi::Change change) {
  if (!runtime_) {
    const std::string message = "not running: call start() before sending a request";
    set_error(message);
    UtilityFunctions::push_error("AstroSimStateLink: ", to_godot(message));
    return -1;
  }
  const std::int64_t id = next_request_id_++;
  ++requests_sent_;
  runtime_->submit(id, stateapi::ChangeRequest{std::move(change), request_source(), std::nullopt});
  return static_cast<int>(id);
}

void AstroSimStateLink::set_host(const godot::String& value) {
  host_ = value;
  restart_if_running();
}

void AstroSimStateLink::set_port(int64_t value) {
  port_ = value;
  restart_if_running();
}

void AstroSimStateLink::set_poll_mode(int64_t value) {
  poll_mode_ = static_cast<PollMode>(std::clamp<int64_t>(value, PROCESS, MANUAL));
  apply_poll_mode();
}

void AstroSimStateLink::restart_if_running() {
  if (running_) start();
}

void AstroSimStateLink::apply_poll_mode() {
  const bool live = !godot::Engine::get_singleton()->is_editor_hint();
  set_process(live && poll_mode_ == PROCESS);
  set_physics_process(live && poll_mode_ == PHYSICS);
}

void AstroSimStateLink::_bind_methods() {
  using godot::Variant;
  godot::ClassDB::bind_method(godot::D_METHOD("start"), &AstroSimStateLink::start);
  godot::ClassDB::bind_method(godot::D_METHOD("stop"), &AstroSimStateLink::stop);
  godot::ClassDB::bind_method(godot::D_METHOD("poll"), &AstroSimStateLink::poll);
  godot::ClassDB::bind_method(godot::D_METHOD("is_running"), &AstroSimStateLink::is_running);
  godot::ClassDB::bind_method(godot::D_METHOD("is_connected_to_state"), &AstroSimStateLink::is_connected_to_state);
  godot::ClassDB::bind_method(godot::D_METHOD("get_settings"), &AstroSimStateLink::get_settings);
  godot::ClassDB::bind_method(godot::D_METHOD("get_revision"), &AstroSimStateLink::get_revision);
  godot::ClassDB::bind_method(godot::D_METHOD("get_last_error"), &AstroSimStateLink::get_last_error);
  godot::ClassDB::bind_method(godot::D_METHOD("get_stats"), &AstroSimStateLink::get_stats);
  ASTRO_RW_PROP(AstroSimStateLink, Variant::STRING, host);
  ASTRO_RW_PROP(AstroSimStateLink, Variant::INT, port, godot::PROPERTY_HINT_RANGE, "1,65535");
  ASTRO_RW_PROP(AstroSimStateLink, Variant::BOOL, autostart);
  ASTRO_RW_PROP(AstroSimStateLink, Variant::INT, poll_mode, godot::PROPERTY_HINT_ENUM, "Process,Physics,Manual");
  BIND_ENUM_CONSTANT(PROCESS);
  BIND_ENUM_CONSTANT(PHYSICS);
  BIND_ENUM_CONSTANT(MANUAL);
  ADD_SIGNAL(godot::MethodInfo("connection_changed", godot::PropertyInfo(Variant::BOOL, "connected")));
  ADD_SIGNAL(godot::MethodInfo(
      "state_reloaded",
      godot::PropertyInfo(Variant::OBJECT, "settings", godot::PROPERTY_HINT_RESOURCE_TYPE, "AstroSimSettings")));
  ADD_SIGNAL(godot::MethodInfo("request_finished", godot::PropertyInfo(Variant::INT, "id"),
                               godot::PropertyInfo(Variant::BOOL, "accepted"),
                               godot::PropertyInfo(Variant::STRING, "error")));
  bind_generated();
}

}  // namespace astrosim::bindings
