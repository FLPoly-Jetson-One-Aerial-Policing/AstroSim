#include "config.hpp"

#include <charconv>
#include <string_view>

namespace astrosim::stateapi_container {

namespace {

using astrosim::stateapi::Error;
using astrosim::stateapi::ErrorCode;

// A variable's value, or nullptr when it is unset or empty.
const char* value_of(const std::function<const char*(const char*)>& getenv, const char* name) {
  const char* value = getenv(name);
  return (value == nullptr || *value == '\0') ? nullptr : value;
}

}  // namespace

astrosim::stateapi::Result<Config> config_from_env(const std::function<const char*(const char*)>& getenv) {
  Config config;
  if (const char* bind = value_of(getenv, "ASTROSIM_STATEAPI_BIND")) {
    config.bind = bind;
  }
  if (const char* port = value_of(getenv, "ASTROSIM_STATEAPI_PORT")) {
    const std::string_view text = port;
    int parsed = 0;
    const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (ec != std::errc{} || end != text.data() + text.size() || parsed < 0 || parsed > 65535) {
      return Error{ErrorCode::BadRequest,
                   std::string("ASTROSIM_STATEAPI_PORT must be an integer from 0 to 65535, got '") + port + "'"};
    }
    config.port = parsed;
  }
  if (const char* level = value_of(getenv, "ASTROSIM_LOG_LEVEL")) {
    const auto parsed = astrosim::log::parseLevel(level);
    if (!parsed) {
      return Error{ErrorCode::BadRequest,
                   std::string("ASTROSIM_LOG_LEVEL must be trace, debug, info, warn or error, got '") + level + "'"};
    }
    config.level = *parsed;
  }
  return config;
}

}  // namespace astrosim::stateapi_container
