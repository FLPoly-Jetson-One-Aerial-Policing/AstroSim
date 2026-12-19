#include <gtest/gtest.h>

#include "astrosim/stateapi/version.hpp"

using namespace astrosim::stateapi;

TEST(Version, SameProtocolAndHash) {
  EXPECT_EQ(check_protocol("1.0", kSchemaHash), Compatibility::Same);
}

TEST(Version, MinorDifferenceIsTolerated) {
  EXPECT_EQ(check_protocol("1.3", kSchemaHash), Compatibility::NewerOrOlderMinor);
}

TEST(Version, SchemaHashDifferenceIsTolerated) {
  EXPECT_EQ(check_protocol("1.0", "0000"), Compatibility::NewerOrOlderMinor);
}

TEST(Version, MajorDifferenceIsIncompatible) {
  EXPECT_EQ(check_protocol("2.0", kSchemaHash), Compatibility::IncompatibleMajor);
  EXPECT_EQ(check_protocol("0.9", kSchemaHash), Compatibility::IncompatibleMajor);
}

TEST(Version, MalformedProtocols) {
  for (const char* text :
       {"x", "", "1", "1.", ".1", "1.x", "1.0.0", "-1.0", "1.-0", " 1.0", "99999999999999999999.0"}) {
    SCOPED_TRACE(text);
    EXPECT_EQ(check_protocol(text, kSchemaHash), Compatibility::Malformed);
  }
}
