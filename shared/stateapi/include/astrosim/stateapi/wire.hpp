#pragma once
/**
 * @file wire.hpp
 * @brief State API wire format: JSON request bodies, snapshots and server-sent events.
 *
 * Every payload is a generated, typed struct; JSON appears only inside this codec. Keys are camelCase.
 */
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include <nlohmann/json.hpp>

#include "astrosim/stateapi/generated/kinds.hpp"
#include "astrosim/stateapi/result.hpp"

namespace astrosim::stateapi {

/// @brief The largest request body the server accepts, in bytes (64 KiB).
inline constexpr std::size_t kMaxRequestBytes = 64 * 1024;
/// @brief The longest allowed `source` string.
inline constexpr std::size_t kMaxSourceLength = 64;
/// @brief The most bytes @ref SseParser buffers for one line or one event's data (1 MiB).
inline constexpr std::size_t kMaxSseEventBytes = 1 << 20;

/// @brief The full state at one revision.
struct Snapshot {
  std::string protocol;     ///< Protocol version, "major.minor".
  std::string schema_hash;  ///< Hash of the schema the sender was built from.
  std::string epoch;        ///< Identifies one run of the state API; changes on restart.
  std::uint64_t revision = 0;
  Settings settings;

  bool operator==(const Snapshot&) const = default;
};

/// @brief A client's request to change the state.
struct ChangeRequest {
  Change change;
  std::string source;                          ///< Who sent it, 1 to 64 characters.
  std::optional<std::uint64_t> base_revision;  ///< If set, the revision the client last saw.

  bool operator==(const ChangeRequest&) const = default;
};

/// @brief An accepted change, as broadcast to subscribers.
struct ChangeEvent {
  std::uint64_t revision = 0;
  std::string source;
  Change change;

  bool operator==(const ChangeEvent&) const = default;
};

/// @brief The full state, sent to a subscriber when it connects.
struct SnapshotEvent {
  Snapshot snapshot;

  bool operator==(const SnapshotEvent&) const = default;
};

/// @brief The full state, rebroadcast without a change to any setting.
struct ReloadEvent {
  Snapshot snapshot;

  bool operator==(const ReloadEvent&) const = default;
};

/// @brief Anything a subscriber can receive.
using Event = std::variant<SnapshotEvent, ChangeEvent, ReloadEvent>;

/// @brief One parsed server-sent event.
struct SseMessage {
  std::string event;
  std::string id;
  std::string data;

  bool operator==(const SseMessage&) const = default;
};

/// @brief Encode a request as a one-line JSON body.
std::string encode_request(const ChangeRequest& request);

/// @brief Decode and validate a request body.
/// @return `BadRequest` for a broken envelope or a body over @ref kMaxRequestBytes; `UnknownKind` or
///         `InvalidPayload` for a bad kind or payload.
Result<ChangeRequest> decode_request(std::string_view body);

/// @brief A snapshot as JSON.
nlohmann::json to_json(const Snapshot& snapshot);

/// @brief Parse a snapshot; unknown or missing keys are an error.
Result<Snapshot> snapshot_from_json(const nlohmann::json& json);

/// @brief Frame an event as `event: ...\nid: <revision>\ndata: <one-line json>\n\n`.
std::string encode_sse(const Event& event);

/// @brief The keep-alive comment frame.
std::string encode_sse_ping();

/// @brief Incremental parser for a server-sent event stream; accepts LF, CRLF and CR line ends and chunks that
/// split anywhere.
class SseParser {
 public:
  /// @brief Add bytes from the stream.
  /// @return The messages completed by this chunk. Comments are dropped.
  std::vector<SseMessage> feed(std::string_view chunk);

  /// @brief True once a line or an event's data exceeded @ref kMaxSseEventBytes. The stream is broken: the parser
  /// drops everything fed after that and the caller should reconnect.
  bool failed() const { return failed_; }

 private:
  void fail();
  void process_line(const std::string& line, std::vector<SseMessage>& out);

  std::string buffer_;
  SseMessage current_;
  bool has_data_ = false;
  bool failed_ = false;
};

/// @brief Decode a parsed server-sent event into a typed event.
Result<Event> decode_event(const SseMessage& message);

}  // namespace astrosim::stateapi
