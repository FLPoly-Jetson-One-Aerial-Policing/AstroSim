#pragma once
/**
 * @file server.hpp
 * @brief The state API HTTP server: JSON routes plus a server-sent event stream.
 */
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "astrosim/stateapi/store.hpp"

namespace astrosim::stateapi {

/// @brief Tunable limits of the @ref Server.
struct ServerOptions {
  std::chrono::milliseconds ping_interval{15000};  ///< Idle time before a `: ping` comment is sent.
  std::size_t subscriber_queue = 256;              ///< Events a subscriber may fall behind before it is closed.
  std::size_t max_body = 64 * 1024;                ///< Largest accepted request body, in bytes.
  std::size_t max_streams = 16;                    ///< Open `/v1/events` streams allowed; one more gets 503.

  /// Test seam: called with the subscriber id (1, 2, ... in connection order) just before a stream writes a batch.
  /// Blocking in it simulates a socket whose peer has stopped reading. Leave empty in production.
  std::function<void(std::size_t)> before_write;
};

/// @brief Serves the routes of protocol v1 over a @ref Store and broadcasts accepted changes to subscribers.
///
/// A subscriber that falls more than `subscriber_queue` events behind is closed; it never blocks the store or the
/// other subscribers. Each stream holds one worker thread, so the pool has `max_streams + 8` workers: streams can
/// never starve the other routes. Events reach every subscriber in revision order.
class Server {
 public:
  /// @brief Create a server over a store.
  /// @param store Must outlive the server.
  /// @param options Limits and test seams.
  Server(Store& store, ServerOptions options);
  ~Server();
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  /// @brief Bind and serve; blocks until @ref stop.
  /// @param host Address to listen on.
  /// @param port TCP port.
  /// @return False when binding fails.
  bool listen(const std::string& host, int port);

  /// @brief Bind to a given port without serving yet (for tests).
  /// @param host Address to listen on.
  /// @param port TCP port.
  /// @return False when the port cannot be bound, for example because another process holds it.
  bool bind_to_port(const std::string& host, int port);

  /// @brief Bind to a free port without serving yet (for tests).
  /// @param host Address to listen on.
  /// @return The port, or -1 on failure.
  int bind_to_any_port(const std::string& host);

  /// @brief Serve on the port bound by @ref bind_to_any_port; blocks until @ref stop.
  void listen_after_bind();

  /// @brief Close every open stream and stop serving. Safe to call from any thread, more than once.
  void stop();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace astrosim::stateapi
