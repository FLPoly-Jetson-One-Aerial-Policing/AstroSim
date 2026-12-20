#include "astrosim/stateapi/version.hpp"

#include <cstddef>

namespace astrosim::stateapi {

namespace {

constexpr std::size_t kMaxDigits = 9;

/// Parse a non-empty run of at most kMaxDigits decimal digits.
bool parse_number(std::string_view text, int& out) {
  if (text.empty() || text.size() > kMaxDigits) {
    return false;
  }
  int value = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') {
      return false;
    }
    value = value * 10 + (c - '0');
  }
  out = value;
  return true;
}

}  // namespace

Compatibility check_protocol(std::string_view peer_protocol, std::string_view peer_schema_hash) {
  const std::size_t dot = peer_protocol.find('.');
  if (dot == std::string_view::npos) {
    return Compatibility::Malformed;
  }
  int major = 0;
  int minor = 0;
  if (!parse_number(peer_protocol.substr(0, dot), major) || !parse_number(peer_protocol.substr(dot + 1), minor)) {
    return Compatibility::Malformed;
  }
  if (major != kProtocolMajor) {
    return Compatibility::IncompatibleMajor;
  }
  if (minor == kProtocolMinor && peer_schema_hash == kSchemaHash) {
    return Compatibility::Same;
  }
  return Compatibility::NewerOrOlderMinor;
}

}  // namespace astrosim::stateapi
