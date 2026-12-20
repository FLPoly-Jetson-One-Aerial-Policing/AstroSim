#include <gtest/gtest.h>

#include <map>
#include <string>

#include "config.hpp"

using astrosim::stateapi_container::Config;
using astrosim::stateapi_container::config_from_env;

namespace {

astrosim::stateapi::Result<Config> load(const std::map<std::string, std::string>& env) {
  return config_from_env([&](const char* name) -> const char* {
    auto it = env.find(name);
    return it == env.end() ? nullptr : it->second.c_str();
  });
}

}  // namespace

TEST(Config, Defaults) {
  auto result = load({});
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(result.value().bind, "0.0.0.0");
  EXPECT_EQ(result.value().port, 8767);
  EXPECT_EQ(result.value().level, astrosim::log::Level::Info);
}

TEST(Config, EmptyValuesKeepDefaults) {
  auto result = load({{"ASTROSIM_STATEAPI_PORT", ""}, {"ASTROSIM_LOG_LEVEL", ""}, {"ASTROSIM_STATEAPI_BIND", ""}});
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(result.value().port, 8767);
  EXPECT_EQ(result.value().bind, "0.0.0.0");
}

TEST(Config, Overrides) {
  auto result = load(
      {{"ASTROSIM_STATEAPI_BIND", "127.0.0.1"}, {"ASTROSIM_STATEAPI_PORT", "9000"}, {"ASTROSIM_LOG_LEVEL", "debug"}});
  ASSERT_TRUE(result.ok());
  EXPECT_EQ(result.value().bind, "127.0.0.1");
  EXPECT_EQ(result.value().port, 9000);
  EXPECT_EQ(result.value().level, astrosim::log::Level::Debug);
}

TEST(Config, PortOneAndMaxAreAccepted) {
  ASSERT_TRUE(load({{"ASTROSIM_STATEAPI_PORT", "1"}}).ok());
  EXPECT_EQ(load({{"ASTROSIM_STATEAPI_PORT", "65535"}}).value().port, 65535);
}

TEST(Config, BadPortIsAnError) {
  for (const char* bad : {"0", "70000", "abc", "-1", "80x", " 80", "65536", "99999999999999999999"}) {
    auto result = load({{"ASTROSIM_STATEAPI_PORT", bad}});
    ASSERT_FALSE(result.ok()) << bad;
    EXPECT_NE(result.error().detail.find("ASTROSIM_STATEAPI_PORT"), std::string::npos) << bad;
  }
}

TEST(Config, BadLevelIsAnError) {
  auto result = load({{"ASTROSIM_LOG_LEVEL", "loud"}});
  ASSERT_FALSE(result.ok());
  EXPECT_NE(result.error().detail.find("ASTROSIM_LOG_LEVEL"), std::string::npos);
}
