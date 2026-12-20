#include <gtest/gtest.h>

#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

#include "astrosim/stateapi/wire.hpp"

using namespace astrosim::stateapi;
using nlohmann::json;

namespace {

json read_golden(const std::string& name) {
  std::ifstream in(std::string(GOLDEN_DIR) + "/" + name);
  EXPECT_TRUE(in.good()) << name;
  std::stringstream text;
  text << in.rdbuf();
  return json::parse(text.str());
}

}  // namespace

TEST(Generated, LenientActionKindStillRequiresAnObject) {
  for (const json& bad : {json(5), json("x"), json(nullptr), json::array()}) {
    const auto strict = change_from_json("state.reload", bad);
    const auto lenient = change_from_json("state.reload", bad, Decode::Lenient);
    ASSERT_FALSE(lenient.ok()) << bad.dump();
    EXPECT_EQ(lenient.error().code, ErrorCode::InvalidPayload);
    ASSERT_FALSE(strict.ok());
    EXPECT_EQ(lenient.error().detail, strict.error().detail);
  }
  EXPECT_TRUE(change_from_json("state.reload", json::object(), Decode::Lenient).ok());
  EXPECT_TRUE(change_from_json("state.reload", json{{"future", 1}}, Decode::Lenient).ok());
  EXPECT_FALSE(change_from_json("state.reload", json{{"future", 1}}).ok());
}

TEST(Generated, DefaultsAreValid) {
  const Settings settings;
  EXPECT_EQ(settings.map.id, "default");
  EXPECT_EQ(settings.weather.wind_speed_mps, 0.0);
  EXPECT_TRUE(validate(settings.map).empty());
  EXPECT_TRUE(validate(settings.weather).empty());
}

TEST(Generated, ValidateRejectsOutOfRangeWind) {
  WeatherSettings weather;
  weather.wind_speed_mps = 60.5;
  const auto errors = validate(weather);
  ASSERT_EQ(errors.size(), 1U);
  EXPECT_NE(errors[0].find("windSpeedMps"), std::string::npos);
}

TEST(Generated, ValidateRejectsNonFinite) {
  WeatherSettings weather;
  weather.wind_from_deg = std::numeric_limits<double>::quiet_NaN();
  const auto errors = validate(weather);
  ASSERT_EQ(errors.size(), 1U);
  EXPECT_NE(errors[0].find("windFromDeg"), std::string::npos);
  weather.wind_from_deg = 0.0;
  weather.gust_speed_mps = std::numeric_limits<double>::infinity();
  EXPECT_EQ(validate(weather).size(), 1U);
}

TEST(Generated, ValidateRejectsBadMapIds) {
  MapSettings map;
  map.id = "Campus";
  EXPECT_FALSE(validate(map).empty());
  map.id = std::string(65, 'a');
  EXPECT_FALSE(validate(map).empty());
  map.id = std::string(64, 'a');
  EXPECT_TRUE(validate(map).empty());
}

TEST(Generated, ATooLongStringIsNotMatchedAgainstThePattern) {
  MapSettings map;
  map.id = std::string(65, 'A');  // breaks the pattern, too, but only the length is reported
  const auto errors = validate(map);
  ASSERT_EQ(errors.size(), 1U);
  EXPECT_NE(errors[0].find("longer than 64"), std::string::npos) << errors[0];
}

TEST(Generated, EveryGoldenRequestDecodesAndReencodes) {
  for (const char* name : {"request.map.set.json", "request.weather.set.json", "request.state.reload.json"}) {
    SCOPED_TRACE(name);
    const json golden = read_golden(name);
    const auto request = decode_request(golden.dump());
    ASSERT_TRUE(request.ok()) << request.error().detail;
    EXPECT_EQ(json::parse(encode_request(request.value())), golden);
  }
}

TEST(Generated, SnapshotGoldenRoundTrips) {
  const json golden = read_golden("snapshot.json");
  const auto snapshot = snapshot_from_json(golden);
  ASSERT_TRUE(snapshot.ok()) << snapshot.error().detail;
  EXPECT_EQ(snapshot.value().epoch, "golden-epoch");
  EXPECT_EQ(snapshot.value().protocol, std::string(kProtocol));
  EXPECT_EQ(snapshot.value().schema_hash, std::string(kSchemaHash));
  EXPECT_EQ(to_json(snapshot.value()), golden);
}

TEST(Generated, ChangeFromJsonRejectsExtraFields) {
  const auto change = change_from_json("map.set", json{{"id", "x"}, {"extra", 1}});
  ASSERT_FALSE(change.ok());
  EXPECT_EQ(change.error().code, ErrorCode::InvalidPayload);
}

TEST(Generated, ChangeFromJsonRejectsUnknownKind) {
  const auto change = change_from_json("nope.set", json::object());
  ASSERT_FALSE(change.ok());
  EXPECT_EQ(change.error().code, ErrorCode::UnknownKind);
}

TEST(Generated, ResultAccessors) {
  Result<int> good = 3;
  EXPECT_TRUE(good.ok());
  EXPECT_EQ(good.value(), 3);
  Result<int> bad = Error{ErrorCode::Conflict, "7"};
  EXPECT_FALSE(bad.ok());
  EXPECT_EQ(bad.error().code, ErrorCode::Conflict);
  EXPECT_THROW(bad.value(), std::logic_error);
  EXPECT_THROW(good.error(), std::logic_error);
  EXPECT_EQ(to_string(ErrorCode::BadRequest), "bad_request");
  EXPECT_EQ(to_string(ErrorCode::UnknownKind), "unknown_kind");
  EXPECT_EQ(to_string(ErrorCode::InvalidPayload), "invalid_payload");
  EXPECT_EQ(to_string(ErrorCode::Conflict), "conflict");
  EXPECT_EQ(to_string(ErrorCode::Unavailable), "unavailable");
  EXPECT_EQ(to_string(ErrorCode::Incompatible), "incompatible");
}
