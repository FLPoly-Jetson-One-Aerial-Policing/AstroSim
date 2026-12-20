#pragma once
/**
 * @file astrosim_state_link.hpp
 * @brief AstroSimStateLink: node that reads and changes the simulator's settings through the state API.
 */
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <godot_cpp/classes/engine.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>

#include "astrosim/stateapi/client.hpp"
#include "state_resources.hpp"

namespace astrosim::bindings {

/**
 * @brief Follows the state API's event stream and sends typed change requests to it.
 *
 * Settings and their changes arrive on a background thread and are delivered by poll(), on the main thread, as
 * the signals `<section>_changed`, `state_reloaded` and `connection_changed`. Requests run on a second background
 * thread; their outcome is delivered by poll() as `request_finished`. The per-section members (the
 * `request_<kind>` methods and `<section>_changed` signals) are generated from the schema and included below.
 */
class AstroSimStateLink : public godot::Node {
  GDCLASS(AstroSimStateLink, godot::Node)

 public:
  /// @brief When incoming events are handled.
  enum PollMode { PROCESS = 0, PHYSICS = 1, MANUAL = 2 };

  AstroSimStateLink();
  ~AstroSimStateLink() override;

  void _ready() override;
  void _process(double) override { poll(); }
  void _physics_process(double) override { poll(); }
  void _exit_tree() override { stop(); }

  /// @brief Start (or restart) following the state API.
  void start();
  /// @brief Stop following and drop requests that have not finished.
  void stop();
  /// @brief Handle events and request results now (needed in MANUAL mode).
  void poll();
  /// @brief Whether start() was called without a later stop().
  bool is_running() const { return running_; }
  /// @brief True while the event stream is connected and its first snapshot has arrived.
  bool is_connected_to_state() const { return connected_; }
  /// @brief The current settings (defaults before the first snapshot).
  godot::Ref<AstroSimSettings> get_settings() const { return settings_; }
  /// @brief The revision of the current settings, 0 before the first snapshot.
  int64_t get_revision() const { return static_cast<int64_t>(revision_); }
  /// @brief The most recent problem, or an empty string.
  godot::String get_last_error() const;
  /// @brief Counters for troubleshooting only; the settings are never reported through here.
  godot::Dictionary get_stats() const;

  /// @brief Set the state API host.
  void set_host(const godot::String& value);
  /// @brief State API host.
  godot::String get_host() const { return host_; }
  /// @brief Set the state API port.
  void set_port(int64_t value);
  /// @brief State API port.
  int64_t get_port() const { return port_; }
  /// @brief Set whether the node connects when it enters the scene.
  void set_autostart(bool value) { autostart_ = value; }
  /// @brief Whether the node connects when it enters the scene.
  bool get_autostart() const { return autostart_; }
  /// @brief Set when events are handled.
  void set_poll_mode(int64_t value);
  /// @brief When events are handled.
  int64_t get_poll_mode() const { return poll_mode_; }

 protected:
  static void _bind_methods();

 private:
  struct Runtime;

  void restart_if_running();
  void apply_poll_mode();
  void apply_event(const stateapi::SubscriberEvent& event);
  void replace_settings(const stateapi::Snapshot& snapshot);
  void finish_connecting();
  void set_error(const std::string& message);
  /// The `source` of a request: "godot:" and this node's path or name with every non-printable-ASCII byte replaced by
  /// '_', at most 64 bytes.
  std::string request_source() const;
  /// Report a request that failed local checks and return -1.
  int reject_request(const char* method, const std::vector<std::string>& errors);
  /// Queue a validated request for the worker and return its id, or -1 if the link is not running.
  int enqueue_request(stateapi::Change change);

  godot::String host_ = "127.0.0.1";
  int64_t port_ = 8767;
  bool autostart_ = true;
  PollMode poll_mode_ = PROCESS;
  bool running_ = false;
  bool connected_ = false;
  bool awaiting_snapshot_ = false;
  bool have_snapshot_ = false;  ///< A snapshot has been cached; later differing ones are resyncs.
  std::uint64_t revision_ = 0;
  stateapi::Settings core_settings_;
  godot::Ref<AstroSimSettings> settings_;
  std::string last_error_;
  std::string last_stream_error_;
  std::int64_t next_request_id_ = 1;
  std::uint64_t received_ = 0;
  std::uint64_t requests_sent_ = 0;
  std::uint64_t requests_failed_ = 0;
  std::uint64_t reconnects_ = 0;
  std::uint64_t connections_ = 0;
  std::unique_ptr<Runtime> runtime_;
  std::uint64_t runtime_generation_ = 0;  ///< Bumped whenever runtime_ is replaced or dropped; see poll().

#include "state_link_methods.inc"
};

}  // namespace astrosim::bindings

VARIANT_ENUM_CAST(astrosim::bindings::AstroSimStateLink::PollMode)
