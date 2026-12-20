#pragma once
/**
 * @file client.hpp
 * @brief The state API client: request/response calls and a background event subscriber.
 */
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "astrosim/stateapi/wire.hpp"

namespace astrosim::stateapi {

/// @brief Calls the routes of protocol v1. Safe to use from several threads; each call opens its own connection.
class Client {
 public:
  /// @brief Create a client; nothing connects until a call is made.
  /// @param host Server host name or address.
  /// @param port Server TCP port.
  /// @param timeout Applied to connecting, reading and writing.
  Client(std::string host, int port, std::chrono::milliseconds timeout = std::chrono::seconds(2));

  /// @brief Fetch the current state.
  /// @return `Unavailable` when the server cannot be reached or answers badly; `Incompatible` for a different
  ///         protocol major version.
  Result<Snapshot> get_state();

  /// @brief Validate and send a change.
  /// @param request The change to make.
  /// @return The new revision. `InvalidPayload` (or `BadRequest` for the source) without sending when the change is
  ///         invalid; `Conflict` with `Error::revision` set when `base_revision` is stale; `Unavailable` when the
  ///         server cannot be reached; otherwise the server's error.
  Result<std::uint64_t> post(const ChangeRequest& request);

 private:
  std::string host_;
  int port_;
  std::chrono::milliseconds timeout_;
};

/// @brief The event stream connected (`true`) or was lost (`false`).
struct Connected {
  bool connected;  ///< Whether the stream is connected now.
};

/// @brief The server speaks an incompatible protocol major version; the subscriber has stopped retrying.
struct VersionProblem {
  std::string message;  ///< What is incompatible.
};

/// @brief The first snapshot after (re)connecting came from a different run of the state API: treat it as a reload.
struct EpochChanged {
  Snapshot snapshot;  ///< The state of the new run.
};

/// @brief Everything a @ref Subscriber reports, in arrival order.
using SubscriberEvent = std::variant<Connected, VersionProblem, SnapshotEvent, EpochChanged, ChangeEvent, ReloadEvent>;

/// @brief Tunable timing of a @ref Subscriber.
struct SubscriberOptions {
  std::chrono::milliseconds backoff_min{250};      ///< First wait before reconnecting; doubles on each failure.
  std::chrono::milliseconds backoff_max{5000};     ///< Longest wait before reconnecting.
  std::chrono::milliseconds stale_timeout{45000};  ///< No data or ping for this long means the stream is dead.
  /// Most events kept between calls to @ref Subscriber::drain. On overflow the backlog is dropped, the stream is
  /// closed and the subscriber reconnects, so the owner sees a fresh snapshot of the full current state.
  std::size_t max_queued_events = 1024;
  std::chrono::milliseconds connect_timeout{500};  ///< Limit for opening a connection; bounds `stop()` too.
  /// Receives each warning: once per unknown change kind or event name, and once for a minor version or schema
  /// difference. Called on the subscriber thread, so it must be thread-safe and must not block. A null function
  /// discards the warnings.
  std::function<void(std::string_view)> on_warning = nullptr;
};

/// @brief Follows `/v1/events` on a background thread and reconnects with exponential backoff.
///
/// Events queue up until @ref drain. After an `IncompatibleMajor` server the subscriber reports one
/// @ref VersionProblem and stays idle until @ref start is called again.
class Subscriber {
 public:
  /// @brief Create a subscriber; call @ref start to connect.
  /// @param host Server host name or address.
  /// @param port Server TCP port.
  /// @param options Timing.
  Subscriber(std::string host, int port, SubscriberOptions options = {});
  ~Subscriber();
  Subscriber(const Subscriber&) = delete;
  Subscriber& operator=(const Subscriber&) = delete;

  /// @brief Start the background thread. Does nothing while it is running; restarts it after a
  /// @ref VersionProblem or @ref stop.
  void start();

  /// @brief Stop the thread and wait for it; returns within about 100 ms, or the connect timeout while a connection
  /// attempt is in flight. Safe to call more than once.
  void stop();

  /// @brief Take the events received so far, oldest first. Never blocks for long.
  /// @return The queued events; the queue is emptied.
  std::vector<SubscriberEvent> drain();

  /// @brief The most recent connection or protocol problem; empty if none.
  /// @return The message.
  std::string last_error() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace astrosim::stateapi
