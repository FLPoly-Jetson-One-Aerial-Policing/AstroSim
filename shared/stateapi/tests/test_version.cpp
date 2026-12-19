#include <gtest/gtest.h>

#include <string>

#include "astrosim/stateapi/version.hpp"

using namespace astrosim::stateapi;

TEST(Version, SameProtocolAndHash) {
  EXPECT_EQ(check_protocol(kProtocol, kSchemaHash), Compatibility::Same);
}

TEST(Version, MinorDifferenceIsTolerated) {
  const std::string other_minor = std::to_string(kProtocolMajor) + "." + std::to_string(kProtocolMinor + 1);
  EXPECT_EQ(check_protocol(other_minor, kSchemaHash), Compatibility::NewerOrOlderMinor);
}

TEST(Version, SchemaHashDifferenceIsTolerated) {
  EXPECT_EQ(check_protocol(kProtocol, "0000"), Compatibility::NewerOrOlderMinor);
}

TEST(Version, MajorDifferenceIsIncompatible) {
  const std::string minor = "." + std::to_string(kProtocolMinor);
  EXPECT_EQ(check_protocol(std::to_string(kProtocolMajor + 1) + minor, kSchemaHash), Compatibility::IncompatibleMajor);
  EXPECT_EQ(check_protocol(std::to_string(kProtocolMajor + 2) + minor, kSchemaHash), Compatibility::IncompatibleMajor);
  if (kProtocolMajor > 0) {
    EXPECT_EQ(check_protocol(std::to_string(kProtocolMajor - 1) + minor, kSchemaHash),
              Compatibility::IncompatibleMajor);
  }
}

TEST(Version, MalformedProtocols) {
  for (const char* text :
       {"x", "", "1", "1.", ".1", "1.x", "1.0.0", "-1.0", "1.-0", " 1.0", "99999999999999999999.0"}) {
    SCOPED_TRACE(text);
    EXPECT_EQ(check_protocol(text, kSchemaHash), Compatibility::Malformed);
  }
}
