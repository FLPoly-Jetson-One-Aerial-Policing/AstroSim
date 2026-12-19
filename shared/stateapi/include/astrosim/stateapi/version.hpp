#pragma once
/**
 * @file version.hpp
 * @brief Protocol compatibility check between this build and a peer.
 */
#include <string_view>

#include "astrosim/stateapi/generated/kinds.hpp"

namespace astrosim::stateapi {

/// @brief How a peer's protocol relates to this build's.
enum class Compatibility {
  Same,               ///< Same protocol and the same schema hash.
  NewerOrOlderMinor,  ///< Same major; the minor version or the schema hash differs. Safe to talk to.
  IncompatibleMajor,  ///< A different major version. Must not talk.
  Malformed,          ///< The peer's protocol is not `<major>.<minor>`.
};

/// @brief Compare a peer's `protocol` ("major.minor") and `schemaHash` with this build's.
/// @param peer_protocol The peer's `protocol`.
/// @param peer_schema_hash The peer's `schemaHash`.
/// @return How the peer relates to this build.
Compatibility check_protocol(std::string_view peer_protocol, std::string_view peer_schema_hash);

}  // namespace astrosim::stateapi
