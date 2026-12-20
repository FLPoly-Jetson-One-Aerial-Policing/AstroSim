#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "astrosim/stateapi/wire.hpp"

using namespace astrosim::stateapi;
using nlohmann::json;

namespace {

Snapshot sample_snapshot() {
  Snapshot snapshot;
  snapshot.protocol = std::string(kProtocol);
  snapshot.schema_hash = std::string(kSchemaHash);
  snapshot.epoch = "epoch-1";
  snapshot.revision = 4;
  snapshot.settings.map.id = "campus";
  snapshot.settings.weather.wind_speed_mps = 7.5;
  return snapshot;
}

std::vector<Event> sample_events() {
  WeatherSet weather;
  weather.value.wind_speed_mps = 3.25;
  return {SnapshotEvent{sample_snapshot()}, ChangeEvent{5, "godot", Change{weather}},
          ChangeEvent{5, "godot", Change{StateReload{}}}, ReloadEvent{sample_snapshot()}};
}

std::string valid_body() {
  return R"({"kind":"map.set","payload":{"id":"campus"},"source":"t","baseRevision":3})";
}

}  // namespace

TEST(Wire, RequestRoundTrip) {
  const auto request = decode_request(valid_body());
  ASSERT_TRUE(request.ok()) << request.error().detail;
  EXPECT_EQ(request.value().source, "t");
  EXPECT_EQ(request.value().base_revision, std::optional<std::uint64_t>(3));
  const auto again = decode_request(encode_request(request.value()));
  ASSERT_TRUE(again.ok());
  EXPECT_EQ(again.value(), request.value());
}

TEST(Wire, RequestWithoutBaseRevision) {
  const auto request = decode_request(R"({"kind":"state.reload","payload":{},"source":"t"})");
  ASSERT_TRUE(request.ok()) << request.error().detail;
  EXPECT_FALSE(request.value().base_revision.has_value());
}

TEST(Wire, HostileBodiesAreBadRequest) {
  const std::vector<std::string> bodies = {
      "",
      "not json",
      "[]",
      "42",
      "null",
      R"("text")",
      R"({"payload":{"id":"a"},"source":"t"})",                                                 // missing kind
      R"({"kind":7,"payload":{"id":"a"},"source":"t"})",                                        // kind not a string
      R"({"kind":"map.set","payload":{"id":"a"}})",                                             // missing source
      R"({"kind":"map.set","payload":{"id":"a"},"source":""})",                                 // empty source
      R"({"kind":"map.set","payload":{"id":"a"},"source":")" + std::string(65, 's') + R"("})",  // long source
      R"({"kind":"map.set","payload":{"id":"a"},"source":5})",                                  // source not a string
      R"({"kind":"map.set","payload":{"id":"a"},"source":"t","extra":1})",                      // unknown top-level key
      R"({"kind":"map.set","payload":{"id":"a"},"source":"t","baseRevision":-1})",
      R"({"kind":"map.set","payload":{"id":"a"},"source":"t","baseRevision":1.5})",
      R"({"kind":"map.set","payload":{"id":"a"},"source":"t","baseRevision":"1"})",
      std::string(70000, ' ') + valid_body(),  // over 64 KiB
  };
  for (const auto& body : bodies) {
    SCOPED_TRACE(body.substr(0, 100));
    const auto request = decode_request(body);
    ASSERT_FALSE(request.ok());
    EXPECT_EQ(request.error().code, ErrorCode::BadRequest);
  }
}

TEST(Wire, SourceMustBePrintableAscii) {
  const std::string head = R"({"kind":"state.reload","payload":{},"source":")";
  for (const std::string& source : {std::string("a\\nb"), std::string("a\\u001bb"), std::string("caf\\u00e9"),
                                    std::string("\\u007f"), std::string("snow\\u2603")}) {
    SCOPED_TRACE(source);
    const auto request = decode_request(head + source + R"("})");
    ASSERT_FALSE(request.ok());
    EXPECT_EQ(request.error().code, ErrorCode::BadRequest);
  }
  const auto printable = decode_request(head + R"( !~ godot:/root/A-b_c.d)" + R"("})");
  EXPECT_TRUE(printable.ok());
  EXPECT_TRUE(is_valid_source(" ~"));
  EXPECT_FALSE(is_valid_source(""));
  EXPECT_FALSE(is_valid_source(std::string(65, 'a')));
  EXPECT_FALSE(is_valid_source("a\x01"));
  EXPECT_FALSE(is_valid_source("\xC3\xA9"));
}

TEST(Wire, SourceOfExactlySixtyFourCharactersIsAccepted) {
  const auto request =
      decode_request(R"({"kind":"state.reload","payload":{},"source":")" + std::string(64, 's') + R"("})");
  EXPECT_TRUE(request.ok());
}

TEST(Wire, KindAndPayloadErrorsKeepTheirCodes) {
  const auto unknown = decode_request(R"({"kind":"nope.set","payload":{},"source":"t"})");
  ASSERT_FALSE(unknown.ok());
  EXPECT_EQ(unknown.error().code, ErrorCode::UnknownKind);
  const auto invalid = decode_request(R"({"kind":"map.set","payload":{"id":"Campus"},"source":"t"})");
  ASSERT_FALSE(invalid.ok());
  EXPECT_EQ(invalid.error().code, ErrorCode::InvalidPayload);
}

TEST(Wire, SnapshotFromJsonRejectsMalformed) {
  json good = to_json(sample_snapshot());
  ASSERT_TRUE(snapshot_from_json(good).ok());
  json extra = good;
  extra["extra"] = 1;
  EXPECT_FALSE(snapshot_from_json(extra).ok());
  json missing = good;
  missing.erase("epoch");
  EXPECT_FALSE(snapshot_from_json(missing).ok());
  json bad_revision = good;
  bad_revision["revision"] = -1;
  EXPECT_FALSE(snapshot_from_json(bad_revision).ok());
  EXPECT_FALSE(snapshot_from_json(json::array()).ok());
}

TEST(Wire, SnapshotFromJsonRejectsAnEmptyOrMissingEpoch) {
  const json good = to_json(sample_snapshot());
  json empty = good;
  empty["epoch"] = "";
  json missing = good;
  missing.erase("epoch");
  for (const Decode mode : {Decode::Strict, Decode::Lenient}) {
    const auto rejected_empty = snapshot_from_json(empty, mode);
    ASSERT_FALSE(rejected_empty.ok());
    EXPECT_EQ(rejected_empty.error().code, ErrorCode::InvalidPayload);
    EXPECT_NE(rejected_empty.error().detail.find("epoch"), std::string::npos) << rejected_empty.error().detail;
    EXPECT_FALSE(snapshot_from_json(missing, mode).ok());
  }
}

TEST(Wire, SseFraming) {
  const std::string text = encode_sse(Event{ReloadEvent{sample_snapshot()}});
  EXPECT_EQ(text.rfind("event: reload\nid: 4\ndata: {", 0), 0U);
  EXPECT_EQ(text.substr(text.size() - 2), "\n\n");
  EXPECT_EQ(text.find('\n', text.find("data:")), text.size() - 2) << "data must be one line";
  EXPECT_EQ(encode_sse_ping(), ": ping\n\n");
  EXPECT_EQ(encode_sse(Event{ChangeEvent{9, "s", Change{StateReload{}}}}).rfind("event: change\nid: 9\n", 0), 0U);
  EXPECT_EQ(encode_sse(Event{SnapshotEvent{sample_snapshot()}}).rfind("event: snapshot\nid: 4\n", 0), 0U);
}

TEST(Wire, EveryEventRoundTripsThroughSse) {
  for (const Event& event : sample_events()) {
    SseParser parser;
    const auto messages = parser.feed(encode_sse(event));
    ASSERT_EQ(messages.size(), 1U);
    const auto decoded = decode_event(messages[0]);
    ASSERT_TRUE(decoded.ok()) << decoded.error().detail;
    EXPECT_EQ(decoded.value(), event);
  }
}

TEST(Wire, ChangeEventsMatchGolden) {
  WeatherSet weather;
  weather.value = {7.5, 270.0, 12.0};
  const std::vector<std::pair<std::string, Change>> cases = {
      {"event.change.weather.set.json", Change{weather}},
      {"event.change.state.reload.json", Change{StateReload{}}},
      {"event.change.map.set.json", Change{MapSet{MapSettings{"campus"}}}},
  };
  for (const auto& [name, change] : cases) {
    SCOPED_TRACE(name);
    std::ifstream in(std::string(GOLDEN_DIR) + "/" + name);
    ASSERT_TRUE(in.good());
    std::stringstream text;
    text << in.rdbuf();
    SseParser parser;
    const auto messages = parser.feed(encode_sse(Event{ChangeEvent{8, "golden", change}}));
    ASSERT_EQ(messages.size(), 1U);
    EXPECT_EQ(json::parse(messages[0].data), json::parse(text.str()));
  }
}

TEST(Wire, ParserHandlesSplitInEveryPosition) {
  const auto events = sample_events();
  const std::string stream = encode_sse(events[0]) + encode_sse_ping() + encode_sse(events[1]);
  for (std::size_t cut = 0; cut <= stream.size(); ++cut) {
    SseParser parser;
    auto messages = parser.feed(std::string_view(stream).substr(0, cut));
    const auto rest = parser.feed(std::string_view(stream).substr(cut));
    messages.insert(messages.end(), rest.begin(), rest.end());
    ASSERT_EQ(messages.size(), 2U) << "cut at " << cut;
    EXPECT_EQ(decode_event(messages[0]).value(), events[0]);
    EXPECT_EQ(decode_event(messages[1]).value(), events[1]);
  }
}

TEST(Wire, ParserHandlesOneByteAtATime) {
  const auto events = sample_events();
  const std::string stream = encode_sse(events[3]) + encode_sse(events[2]);
  SseParser parser;
  std::vector<SseMessage> messages;
  for (const char c : stream) {
    const auto got = parser.feed(std::string_view(&c, 1));
    messages.insert(messages.end(), got.begin(), got.end());
  }
  ASSERT_EQ(messages.size(), 2U);
  EXPECT_EQ(decode_event(messages[0]).value(), events[3]);
  EXPECT_EQ(decode_event(messages[1]).value(), events[2]);
}

TEST(Wire, ParserHandlesCrlfMultiLineDataAndComments) {
  SseParser parser;
  const auto messages = parser.feed(": hello\r\n\r\nevent: x\r\nid: 12\r\ndata: one\r\ndata:two\r\ndata\r\n\r\n");
  ASSERT_EQ(messages.size(), 1U);
  EXPECT_EQ(messages[0].event, "x");
  EXPECT_EQ(messages[0].id, "12");
  EXPECT_EQ(messages[0].data, "one\ntwo\n");
}

TEST(Wire, ParserIgnoresPings) {
  SseParser parser;
  EXPECT_TRUE(parser.feed(encode_sse_ping()).empty());
}

TEST(Wire, DecodeEventRejectsBadMessages) {
  const auto unknown = decode_event(SseMessage{"mystery", "1", "{}"});
  ASSERT_FALSE(unknown.ok());
  EXPECT_EQ(unknown.error().code, ErrorCode::UnknownKind);
  const auto garbage = decode_event(SseMessage{"change", "1", "not json"});
  ASSERT_FALSE(garbage.ok());
  EXPECT_EQ(garbage.error().code, ErrorCode::InvalidPayload);
  const auto bad_kind =
      decode_event(SseMessage{"change", "1", R"({"kind":"nope.set","payload":{},"revision":1,"source":"s"})"});
  ASSERT_FALSE(bad_kind.ok());
  EXPECT_EQ(bad_kind.error().code, ErrorCode::UnknownKind);
}

TEST(Wire, ParserHandlesACrSplitFromItsLfAcrossChunks) {
  SseParser parser;
  EXPECT_TRUE(parser.feed("event: reload\r\ndata: x\r").empty());
  EXPECT_TRUE(parser.feed("\n\r").empty());
  const auto messages = parser.feed("\n");
  ASSERT_EQ(messages.size(), 1U);
  EXPECT_EQ(messages[0].event, "reload");
  EXPECT_EQ(messages[0].data, "x");
  EXPECT_FALSE(parser.failed());
}

TEST(Wire, ParserAcceptsBareCrLineEndings) {
  SseParser parser;
  EXPECT_TRUE(parser.feed("event: change\rdata: a\rdata: b\r").empty());
  auto messages = parser.feed("\rdata: next\r\r");  // the final CR could still be half a CRLF
  ASSERT_EQ(messages.size(), 1U);
  EXPECT_EQ(messages[0].event, "change");
  EXPECT_EQ(messages[0].data, "a\nb");
  messages = parser.feed("data: more\r");  // the next byte shows it was a bare CR
  ASSERT_EQ(messages.size(), 1U);
  EXPECT_EQ(messages[0].data, "next");
}

TEST(Wire, ParserFailsOnAnOverlongLine) {
  SseParser parser;
  EXPECT_TRUE(parser.feed("data: " + std::string(kMaxSseEventBytes, 'x')).empty());
  EXPECT_TRUE(parser.failed());
  EXPECT_TRUE(parser.feed("\n\n").empty());  // stays failed and yields nothing
  EXPECT_TRUE(parser.failed());
}

TEST(Wire, ParserFailsWhenEventDataGrowsPastTheCap) {
  SseParser parser;
  const std::string line = "data: " + std::string(kMaxSseEventBytes / 4, 'x') + "\n";
  std::vector<SseMessage> messages;
  for (int i = 0; i < 8 && !parser.failed(); ++i) {
    for (auto& message : parser.feed(line)) {
      messages.push_back(std::move(message));
    }
  }
  EXPECT_TRUE(parser.failed());
  EXPECT_TRUE(messages.empty());
  EXPECT_TRUE(parser.feed("\n").empty());
}

TEST(Wire, ParserAcceptsAnEventJustUnderTheCap) {
  SseParser parser;
  const auto messages = parser.feed("data: " + std::string(kMaxSseEventBytes - 100, 'x') + "\n\n");
  ASSERT_EQ(messages.size(), 1U);
  EXPECT_FALSE(parser.failed());
}
