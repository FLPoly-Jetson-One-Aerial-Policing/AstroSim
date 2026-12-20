#pragma once
/**
 * @file config.hpp
 * @brief Configuration of the astrosim-stateapi program, read from the environment.
 */
#include <functional>
#include <string>

#include "astrosim/log/log.hpp"
#include "astrosim/stateapi/result.hpp"

namespace astrosim::stateapi_container {

/// @brief Where to listen and how much to log.
struct Config {
  std::string bind = "0.0.0.0";                             ///< `ASTROSIM_STATEAPI_BIND`.
  int port = 8767;                                          ///< `ASTROSIM_STATEAPI_PORT`, 1..65535.
  astrosim::log::Level level = astrosim::log::Level::Info;  ///< `ASTROSIM_LOG_LEVEL`.
};

/// @brief Read the configuration; unset or empty variables keep their defaults.
/// @param getenv Looks a variable up; returns nullptr when it is unset.
/// @return The configuration, or a `BadRequest` error naming the offending variable.
astrosim::stateapi::Result<Config> config_from_env(const std::function<const char*(const char*)>& getenv);

}  // namespace astrosim::stateapi_container
