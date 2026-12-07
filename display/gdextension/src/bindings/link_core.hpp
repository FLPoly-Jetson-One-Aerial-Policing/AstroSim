#pragma once
/**
 * @file link_core.hpp
 * @brief Shared socket + session driver behind AstroSimEngineLink and AstroSimFcLink.
 *
 * One connected PacketPeerUDP per link: it sends the Subscribe keepalives and receives the stream on the same socket,
 * because the peer replies to the source endpoint of the Subscribe. All protocol logic lives in the core session.
 */
#include <cmath>
#include <cstdint>
#include <optional>

#include <godot_cpp/classes/packet_peer_udp.hpp>
#include <godot_cpp/classes/time.hpp>
#include <godot_cpp/variant/dictionary.hpp>
#include <godot_cpp/variant/string.hpp>
#include <godot_cpp/variant/utility_functions.hpp>

#include "bindings/convert.hpp"
#include "core/session.hpp"

namespace astrosim::bindings {

/// @brief When a link handles incoming data.
enum class PollModeValue : int { Process = 0, Physics = 1, Manual = 2 };

/**
 * @brief Socket and session state for one stream.
 * @tparam Session core StreamSession instantiation.
 * @tparam Wrapper Godot wrapper (from_message(), is_valid()).
 */
template <class Session, class Wrapper>
class LinkCore {
 public:
  /// @brief What one poll() produced.
  struct PollResult {
    bool connection_changed = false;  ///< The connected flag differs from the previous poll.
    bool connected = false;           ///< Current connected flag.
    godot::Ref<Wrapper> state;        ///< Newest accepted message, if any.
  };

  /// @param default_port Port used until set.
  explicit LinkCore(int default_port) : port_(default_port) {}

  godot::String host_ = "127.0.0.1";
  int port_;

  /// @brief Whether start() was called without a later stop().
  bool running() const { return session_.running(); }
  /// @brief Whether data is arriving.
  bool connected() const { return session_.connected(); }
  /// @brief Newest delivered message (invalid Ref before the first).
  godot::Ref<Wrapper> latest() const { return latest_; }

  /// @brief Seconds since the newest delivered message arrived, -1 if none.
  double latest_age() const { return latest_.is_valid() ? now() - latest_rx_s_ : -1.0; }

  /// @brief Set the staleness timeout.
  void set_stale_timeout(double seconds) {
    auto cfg = session_.config();
    cfg.stale_timeout_s = seconds;
    session_.setConfig(cfg);
  }
  /// @brief Staleness timeout.
  double stale_timeout() const { return session_.config().stale_timeout_s; }

  /// @brief Begin (or restart) the session. Socket errors are retried quietly by poll().
  void start() {
    close();
    warned_ = false;
    next_connect_s_ = 0.0;
    last_connected_ = false;
    session_.start(now());
    tryConnect(now());
  }

  /// @brief Stop the session and close the socket.
  /// @return True if the link was connected, so the caller should emit connection_changed(false).
  bool stop() {
    close();
    session_.stop();
    const bool was = last_connected_;
    last_connected_ = false;
    return was;
  }

  /// @brief Send keepalives, drain the socket, and report what changed.
  PollResult poll() {
    PollResult result;
    if (!session_.running()) return result;
    const double t = now();
    if (!open_ && !tryConnect(t)) return result;

    if (const auto subscribe = session_.tick(t)) {
      peer_->put_packet(toPacked(*subscribe));  // Send errors are ignored; the next keepalive retries.
    }

    // Drain everything, feed it all to the session (it filters order) and keep only the newest accepted message.
    constexpr int kMaxPerPoll = 4096;
    std::optional<typename Session::Accepted> newest;
    for (int i = 0; i < kMaxPerPoll && peer_->get_available_packet_count() > 0; ++i) {
      const godot::PackedByteArray packet = peer_->get_packet();
      if (peer_->get_packet_error() != godot::OK) continue;
      if (auto accepted = session_.onDatagram(asBytes(packet), t)) newest = std::move(accepted);
    }

    const bool now_connected = session_.connected();
    if (now_connected != last_connected_) {
      last_connected_ = now_connected;
      result.connection_changed = true;
    }
    result.connected = now_connected;

    if (newest) {
      godot::Ref<Wrapper> w = Wrapper::from_message(newest->msg, newest->seq);
      if (w->is_valid()) {
        latest_ = w;
        latest_rx_s_ = t;
        result.state = w;
      } else {
        ++non_finite_;
      }
    }
    return result;
  }

  /// @brief All link counters as a Dictionary.
  godot::Dictionary stats() const {
    const auto& s = session_.stats();
    godot::Dictionary d;
    d["received"] = static_cast<int64_t>(s.received);
    d["accepted"] = static_cast<int64_t>(s.accepted);
    d["dropped_duplicate"] = static_cast<int64_t>(s.dropped_duplicate);
    d["dropped_stale"] = static_cast<int64_t>(s.dropped_stale);
    d["dropped_non_finite"] = static_cast<int64_t>(non_finite_);
    d["wrong_type"] = static_cast<int64_t>(s.wrong_type);
    d["resyncs"] = static_cast<int64_t>(s.resyncs);
    d["subscribes_sent"] = static_cast<int64_t>(s.subscribes_sent);
    godot::Dictionary errors;
    for (const auto& [name, count] : s.decode_errors) {
      errors[godot::String(name.c_str())] = static_cast<int64_t>(count);
    }
    d["decode_errors"] = errors;
    d["last_rx_s"] = s.last_rx_s < 0 ? -1.0 : now() - s.last_rx_s;  // seconds since the last accepted packet
    d["connected"] = session_.connected();
    return d;
  }

 private:
  static double now() { return static_cast<double>(godot::Time::get_singleton()->get_ticks_usec()) / 1e6; }

  void close() {
    if (peer_.is_valid()) peer_->close();
    peer_.unref();
    open_ = false;
  }

  bool tryConnect(double t) {
    if (t < next_connect_s_) return false;
    peer_.instantiate();
    const godot::Error err = peer_->connect_to_host(host_, port_);
    if (err == godot::OK) {
      open_ = true;
      return true;
    }
    peer_->close();
    peer_.unref();
    next_connect_s_ = t + 1.0;
    if (!warned_) {
      warned_ = true;
      godot::UtilityFunctions::push_warning("AstroSim: cannot open UDP socket to ", host_, ":", port_,
                                            " (will keep retrying)");
    }
    return false;
  }

  Session session_;
  godot::Ref<godot::PacketPeerUDP> peer_;
  godot::Ref<Wrapper> latest_;
  double latest_rx_s_ = 0.0;
  double next_connect_s_ = 0.0;
  std::uint64_t non_finite_ = 0;
  bool open_ = false;
  bool warned_ = false;
  bool last_connected_ = false;
};

}  // namespace astrosim::bindings

/// Members and methods shared by both link nodes. Expects `core_` (LinkCore) and `poll_mode_`/`autostart_`.
#define ASTRO_LINK_ACCESSORS()                                           \
 public:                                                                 \
  enum PollMode { PROCESS = 0, PHYSICS = 1, MANUAL = 2 };                \
  void set_host(const godot::String& v) {                                \
    core_.host_ = v;                                                     \
    restart_if_running();                                                \
  }                                                                      \
  godot::String get_host() const {                                       \
    return core_.host_;                                                  \
  }                                                                      \
  void set_port(int64_t v) {                                             \
    core_.port_ = static_cast<int>(v);                                   \
    restart_if_running();                                                \
  }                                                                      \
  int64_t get_port() const {                                             \
    return core_.port_;                                                  \
  }                                                                      \
  void set_autostart(bool v) {                                           \
    autostart_ = v;                                                      \
  }                                                                      \
  bool get_autostart() const {                                           \
    return autostart_;                                                   \
  }                                                                      \
  void set_poll_mode(int64_t v) {                                        \
    poll_mode_ = static_cast<PollMode>(v < 0 ? 0 : (v > 2 ? 2 : v));     \
    apply_poll_mode();                                                   \
  }                                                                      \
  int64_t get_poll_mode() const {                                        \
    return poll_mode_;                                                   \
  }                                                                      \
  void set_stale_timeout(double v) {                                     \
    core_.set_stale_timeout(v);                                          \
  }                                                                      \
  double get_stale_timeout() const {                                     \
    return core_.stale_timeout();                                        \
  }                                                                      \
  bool is_running() const {                                              \
    return core_.running();                                              \
  }                                                                      \
  godot::Dictionary get_stats() const {                                  \
    return core_.stats();                                                \
  }                                                                      \
  double get_latest_state_age() const {                                  \
    return core_.latest_age();                                           \
  }                                                                      \
  void _process(double) override {                                       \
    poll();                                                              \
  }                                                                      \
  void _physics_process(double) override {                               \
    poll();                                                              \
  }                                                                      \
  void _exit_tree() override {                                           \
    stop();                                                              \
  }                                                                      \
                                                                         \
 private:                                                                \
  void restart_if_running() {                                            \
    if (core_.running()) start();                                        \
  }                                                                      \
  void apply_poll_mode() {                                               \
    const bool live = !godot::Engine::get_singleton()->is_editor_hint(); \
    set_process(live && poll_mode_ == PROCESS);                          \
    set_physics_process(live && poll_mode_ == PHYSICS);                  \
  }                                                                      \
  bool autostart_ = true;                                                \
  PollMode poll_mode_ = PROCESS;

/// Bind the properties and methods declared by ASTRO_LINK_ACCESSORS.
#define ASTRO_LINK_BIND_COMMON(Class)                                                                                \
  godot::ClassDB::bind_method(godot::D_METHOD("start"), &Class::start);                                              \
  godot::ClassDB::bind_method(godot::D_METHOD("stop"), &Class::stop);                                                \
  godot::ClassDB::bind_method(godot::D_METHOD("poll"), &Class::poll);                                                \
  godot::ClassDB::bind_method(godot::D_METHOD("is_running"), &Class::is_running);                                    \
  godot::ClassDB::bind_method(godot::D_METHOD("get_stats"), &Class::get_stats);                                      \
  godot::ClassDB::bind_method(godot::D_METHOD("get_latest_state_age"), &Class::get_latest_state_age);                \
  ASTRO_RW_PROP(Class, godot::Variant::STRING, host);                                                                \
  ASTRO_RW_PROP(Class, godot::Variant::INT, port, godot::PROPERTY_HINT_RANGE, "1,65535");                            \
  ASTRO_RW_PROP(Class, godot::Variant::BOOL, autostart);                                                             \
  ASTRO_RW_PROP(Class, godot::Variant::INT, poll_mode, godot::PROPERTY_HINT_ENUM, "Process,Physics,Manual");         \
  ASTRO_RW_PROP(Class, godot::Variant::FLOAT, stale_timeout, godot::PROPERTY_HINT_RANGE, "0.05,60,0.05,or_greater"); \
  BIND_ENUM_CONSTANT(PROCESS);                                                                                       \
  BIND_ENUM_CONSTANT(PHYSICS);                                                                                       \
  BIND_ENUM_CONSTANT(MANUAL)
