#pragma once
/**
 * @file session.hpp
 * @brief Socket-free UDP stream session: Subscribe keepalive, sequence filtering and link statistics.
 *
 * The caller owns the socket and the clock. Each frame it calls tick() (send the returned datagram, if any) and feeds
 * every received datagram to onDatagram(). Implements the display-side rules of shared/proto/PROTOCOL.md section 7.
 */
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "astrosim/proto/fc_telemetry.hpp"
#include "astrosim/proto/messages.hpp"

namespace astrosim::display {

inline constexpr std::uint16_t kEnginePort = 8765;  ///< Default UDP port of the physics engine.

/// @brief Tunable session behaviour.
struct SessionConfig {
  double subscribe_period_s = 0.5;        ///< Subscribe keepalive cadence, s (the spec minimum is 1 Hz).
  double stale_timeout_s = 1.0;           ///< No accepted packet for this long means disconnected, s.
  std::uint32_t resync_after_stale = 50;  ///< Consecutive stale drops before the peer is assumed restarted.
};

/// @brief Counters describing one link.
struct LinkStats {
  std::uint64_t received = 0;                          ///< Datagrams handed to onDatagram().
  std::uint64_t accepted = 0;                          ///< Datagrams accepted.
  std::uint64_t dropped_duplicate = 0;                 ///< Sequence equal to the last accepted.
  std::uint64_t dropped_stale = 0;                     ///< Sequence older than the last accepted.
  std::uint64_t wrong_type = 0;                        ///< Valid datagrams of a type a display must not receive.
  std::uint64_t resyncs = 0;                           ///< Filter resets after resync_after_stale stale drops.
  std::uint64_t subscribes_sent = 0;                   ///< Subscribe datagrams produced by tick().
  std::map<std::string, std::uint64_t> decode_errors;  ///< Count per proto toString() name, e.g. "bad_magic".
  double last_rx_s = -1;                               ///< Time of the last accepted packet, -1 if none.
};

/// @brief Engine stream traits: State messages over proto::wire.
struct EngineTraits {
  using Msg = proto::StateMsg;  ///< Accepted message type.

  /// @brief Outcome of decoding one datagram.
  struct Decoded {
    /// @brief Classification of a datagram.
    enum class Kind {
      Message,    ///< A message this stream delivers.
      Error,      ///< Rejected by the decoder.
      WrongType,  ///< Valid, but of a type a display must not receive.
    };
    Kind kind = Kind::Error;  ///< What the datagram was.
    std::uint32_t seq = 0;    ///< Header sequence (Message only).
    Msg msg;                  ///< Message (Message only).
    const char* error = "";   ///< Error name (Error only).
  };

  /// @brief Decode a datagram.
  /// @param datagram Received bytes.
  /// @return Classified result.
  static Decoded decode(std::span<const std::byte> datagram);

  /// @brief Encode a Subscribe datagram.
  /// @param seq Sequence number.
  /// @return Datagram bytes.
  static std::vector<std::byte> subscribe(std::uint32_t seq);
};

/// @brief FC telemetry stream traits: telemetry messages over proto::fc_wire.
struct FcTraits {
  using Msg = proto::FcTelemetryMsg;  ///< Accepted message type.

  /// @brief Outcome of decoding one datagram.
  struct Decoded {
    /// @brief Classification of a datagram.
    enum class Kind {
      Message,    ///< A message this stream delivers.
      Error,      ///< Rejected by the decoder.
      WrongType,  ///< Valid, but of a type a display must not receive.
    };
    Kind kind = Kind::Error;  ///< What the datagram was.
    std::uint32_t seq = 0;    ///< Header sequence (Message only).
    Msg msg;                  ///< Message (Message only).
    const char* error = "";   ///< Error name (Error only).
  };

  /// @brief Decode a datagram.
  /// @param datagram Received bytes.
  /// @return Classified result.
  static Decoded decode(std::span<const std::byte> datagram);

  /// @brief Encode a Subscribe datagram.
  /// @param seq Sequence number.
  /// @return Datagram bytes.
  static std::vector<std::byte> subscribe(std::uint32_t seq);
};

/**
 * @brief One subscribed UDP stream: keepalive generation, newest-wins sequence filtering, staleness detection.
 * @tparam Traits EngineTraits or FcTraits.
 */
template <class Traits>
class StreamSession {
 public:
  using Msg = typename Traits::Msg;  ///< Message type delivered by this session.

  /// @brief An accepted message with its sequence number.
  struct Accepted {
    std::uint32_t seq;  ///< Header sequence number.
    Msg msg;            ///< Decoded message.
  };

  /// @brief Construct a stopped session.
  /// @param config Initial configuration.
  explicit StreamSession(SessionConfig config = {});

  /// @brief Replace the configuration.
  /// @param config New configuration.
  void setConfig(const SessionConfig& config);

  /// @brief Current configuration.
  /// @return The configuration.
  const SessionConfig& config() const;

  /// @brief Begin (or restart) the session: the next tick() returns a Subscribe; filter and connected state reset.
  /// @param now_s Current time, s.
  void start(double now_s);

  /// @brief Stop the session: tick() returns nothing and connected() becomes false.
  void stop();

  /// @brief Whether start() was called without a later stop().
  /// @return True if running.
  bool running() const;

  /**
   * @brief Per-frame update.
   * @param now_s Current time, s.
   * @return The Subscribe datagram to send now, or nullopt. Also detects staleness: when connected and no packet
   *         was accepted for stale_timeout_s, sets connected false and resets the sequence filter.
   */
  std::optional<std::vector<std::byte>> tick(double now_s);

  /**
   * @brief Feed one received datagram.
   * @param datagram Received bytes.
   * @param now_s Current time, s.
   * @return The message if accepted (first, newer, or after a resync); nullopt if dropped or not running.
   */
  std::optional<Accepted> onDatagram(std::span<const std::byte> datagram, double now_s);

  /// @brief Whether an accepted packet arrived within stale_timeout_s.
  /// @return True if connected.
  bool connected() const;

  /// @brief Link counters.
  /// @return The statistics.
  const LinkStats& stats() const;

 private:
  SessionConfig config_;
  LinkStats stats_;
  bool running_ = false;
  bool connected_ = false;
  bool have_last_ = false;
  std::uint32_t last_seq_ = 0;
  std::uint32_t stale_run_ = 0;
  std::uint32_t next_subscribe_seq_ = 1;
  bool subscribe_due_ = false;
  double last_subscribe_s_ = 0;
};

/// @brief Session on the physics engine State stream.
using EngineSession = StreamSession<EngineTraits>;
/// @brief Session on the flight computer telemetry stream.
using FcSession = StreamSession<FcTraits>;

extern template class StreamSession<EngineTraits>;
extern template class StreamSession<FcTraits>;

}  // namespace astrosim::display
