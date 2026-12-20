#include "astrosim/stateapi/wire.hpp"

#include <cstddef>
#include <utility>

namespace astrosim::stateapi {

using nlohmann::json;

namespace {

Error bad_request(std::string detail) {
  return Error{ErrorCode::BadRequest, std::move(detail)};
}

Error invalid(std::string detail) {
  return Error{ErrorCode::InvalidPayload, std::move(detail)};
}

/// Fetch a required string member.
const std::string* find_string(const json& object, const char* key) {
  const auto it = object.find(key);
  if (it == object.end() || !it->is_string()) {
    return nullptr;
  }
  return it->get_ptr<const std::string*>();
}

json change_event_to_json(const ChangeEvent& event) {
  json out = json::object();
  out["kind"] = std::string(kind_name(event.change));
  out["payload"] = payload_to_json(event.change);
  out["revision"] = event.revision;
  out["source"] = event.source;
  return out;
}

Result<ChangeEvent> change_event_from_json(const json& json_event, Decode mode) {
  if (!json_event.is_object()) {
    return invalid("change event must be an object");
  }
  if (mode == Decode::Strict) {
    for (const auto& item : json_event.items()) {
      const std::string& key = item.key();
      if (key != "kind" && key != "payload" && key != "revision" && key != "source") {
        return invalid("unknown field " + key);
      }
    }
  }
  const std::string* kind = find_string(json_event, "kind");
  const std::string* source = find_string(json_event, "source");
  const auto revision = json_event.find("revision");
  const auto payload = json_event.find("payload");
  if (kind == nullptr || source == nullptr || revision == json_event.end() || !revision->is_number_unsigned() ||
      payload == json_event.end()) {
    return invalid("change event needs kind, source, revision and payload");
  }
  auto change = change_from_json(*kind, *payload, mode);
  if (!change.ok()) {
    return change.error();
  }
  return ChangeEvent{revision->get<std::uint64_t>(), *source, std::move(change.value())};
}

Result<Event> decode_event_data(const std::string& event_name, const json& data) {
  // A stream comes from a server that may be on another minor version, so it is decoded leniently.
  if (event_name == "change") {
    auto event = change_event_from_json(data, Decode::Lenient);
    if (!event.ok()) {
      return event.error();
    }
    return Event{std::move(event.value())};
  }
  auto snapshot = snapshot_from_json(data, Decode::Lenient);
  if (!snapshot.ok()) {
    return snapshot.error();
  }
  if (event_name == "snapshot") {
    return Event{SnapshotEvent{std::move(snapshot.value())}};
  }
  return Event{ReloadEvent{std::move(snapshot.value())}};
}

}  // namespace

bool is_valid_source(std::string_view source) {
  if (source.empty() || source.size() > kMaxSourceLength) {
    return false;
  }
  for (const char c : source) {
    if (c < 0x20 || c > 0x7E) {
      return false;
    }
  }
  return true;
}

std::string encode_request(const ChangeRequest& request) {
  json out = json::object();
  out["kind"] = std::string(kind_name(request.change));
  out["payload"] = payload_to_json(request.change);
  out["source"] = request.source;
  if (request.base_revision.has_value()) {
    out["baseRevision"] = *request.base_revision;
  }
  return out.dump();
}

Result<ChangeRequest> decode_request(std::string_view body) {
  if (body.size() > kMaxRequestBytes) {
    return bad_request("body is larger than 64 KiB");
  }
  const json parsed = json::parse(body.begin(), body.end(), nullptr, false);
  if (parsed.is_discarded()) {
    return bad_request("body is not valid JSON");
  }
  if (!parsed.is_object()) {
    return bad_request("body must be a JSON object");
  }
  for (const auto& item : parsed.items()) {
    const std::string& key = item.key();
    if (key != "kind" && key != "payload" && key != "source" && key != "baseRevision") {
      return bad_request("unknown field " + key);
    }
  }
  const std::string* kind = find_string(parsed, "kind");
  if (kind == nullptr) {
    return bad_request("kind: missing or not a string");
  }
  const std::string* source = find_string(parsed, "source");
  if (source == nullptr || !is_valid_source(*source)) {
    return bad_request("source: must be a string of 1 to 64 printable ASCII characters");
  }
  ChangeRequest request{StateReload{}, *source, std::nullopt};
  if (const auto base = parsed.find("baseRevision"); base != parsed.end()) {
    if (!base->is_number_unsigned()) {
      return bad_request("baseRevision: must be a non-negative integer");
    }
    request.base_revision = base->get<std::uint64_t>();
  }
  const auto payload = parsed.find("payload");
  auto change = change_from_json(*kind, payload == parsed.end() ? json::object() : *payload);
  if (!change.ok()) {
    return change.error();
  }
  request.change = std::move(change.value());
  return request;
}

json to_json(const Snapshot& snapshot) {
  json out = json::object();
  out["protocol"] = snapshot.protocol;
  out["schemaHash"] = snapshot.schema_hash;
  out["epoch"] = snapshot.epoch;
  out["revision"] = snapshot.revision;
  out["settings"] = to_json(snapshot.settings);
  return out;
}

Result<Snapshot> snapshot_from_json(const json& json_snapshot, Decode mode) {
  if (!json_snapshot.is_object()) {
    return invalid("snapshot must be an object");
  }
  if (mode == Decode::Strict) {
    for (const auto& item : json_snapshot.items()) {
      const std::string& key = item.key();
      if (key != "protocol" && key != "schemaHash" && key != "epoch" && key != "revision" && key != "settings") {
        return invalid("unknown field " + key);
      }
    }
  }
  const std::string* protocol = find_string(json_snapshot, "protocol");
  const std::string* schema_hash = find_string(json_snapshot, "schemaHash");
  const std::string* epoch = find_string(json_snapshot, "epoch");
  const auto revision = json_snapshot.find("revision");
  const auto settings = json_snapshot.find("settings");
  if (protocol == nullptr || schema_hash == nullptr || epoch == nullptr || revision == json_snapshot.end() ||
      !revision->is_number_unsigned() || settings == json_snapshot.end()) {
    return invalid("snapshot needs protocol, schemaHash, epoch, revision and settings");
  }
  if (epoch->empty()) {
    return invalid("snapshot epoch must not be empty");
  }
  auto parsed = settings_from_json(*settings, mode);
  if (!parsed.ok()) {
    return Error{parsed.error().code, "settings: " + parsed.error().detail};
  }
  Snapshot snapshot;
  snapshot.protocol = *protocol;
  snapshot.schema_hash = *schema_hash;
  snapshot.epoch = *epoch;
  snapshot.revision = revision->get<std::uint64_t>();
  snapshot.settings = std::move(parsed.value());
  return snapshot;
}

std::string encode_sse(const Event& event) {
  std::string name;
  std::uint64_t revision = 0;
  json data;
  if (const auto* snapshot = std::get_if<SnapshotEvent>(&event)) {
    name = "snapshot";
    revision = snapshot->snapshot.revision;
    data = to_json(snapshot->snapshot);
  } else if (const auto* change = std::get_if<ChangeEvent>(&event)) {
    name = "change";
    revision = change->revision;
    data = change_event_to_json(*change);
  } else {
    const auto& reload = std::get<ReloadEvent>(event);
    name = "reload";
    revision = reload.snapshot.revision;
    data = to_json(reload.snapshot);
  }
  // dump() without an indent never emits a newline, so the data stays on one line.
  return "event: " + name + "\nid: " + std::to_string(revision) + "\ndata: " + data.dump() + "\n\n";
}

std::string encode_sse_ping() {
  return ": ping\n\n";
}

std::vector<SseMessage> SseParser::feed(std::string_view chunk) {
  std::vector<SseMessage> out;
  if (failed_) {
    return out;
  }
  buffer_.append(chunk);
  std::size_t start = 0;
  while (true) {
    const std::size_t end = buffer_.find_first_of("\r\n", start);
    if (end == std::string::npos) {
      break;
    }
    // A CR at the very end may be the first half of CRLF; wait for the next chunk.
    if (buffer_[end] == '\r' && end + 1 == buffer_.size()) {
      break;
    }
    if (end - start >= kMaxSseEventBytes) {
      fail();
      return out;
    }
    process_line(buffer_.substr(start, end - start), out);
    if (failed_) {
      return out;
    }
    start = end + 1;
    if (buffer_[end] == '\r' && buffer_[start] == '\n') {
      ++start;
    }
  }
  buffer_.erase(0, start);
  if (buffer_.size() >= kMaxSseEventBytes) {
    fail();
  }
  return out;
}

void SseParser::fail() {
  failed_ = true;
  buffer_.clear();
  buffer_.shrink_to_fit();
  current_ = SseMessage{};
  has_data_ = false;
}

void SseParser::process_line(const std::string& line, std::vector<SseMessage>& out) {
  if (line.empty()) {
    if (has_data_) {
      current_.data.pop_back();  // drop the newline appended after the last data line
      out.push_back(std::move(current_));
    }
    current_ = SseMessage{};
    has_data_ = false;
    return;
  }
  if (line[0] == ':') {
    return;
  }
  const std::size_t colon = line.find(':');
  const std::string field = line.substr(0, colon);
  std::string value = colon == std::string::npos ? std::string() : line.substr(colon + 1);
  if (!value.empty() && value[0] == ' ') {
    value.erase(0, 1);
  }
  if (field == "event") {
    current_.event = std::move(value);
  } else if (field == "id") {
    current_.id = std::move(value);
  } else if (field == "data") {
    current_.data += value;
    current_.data += '\n';
    has_data_ = true;
    if (current_.data.size() > kMaxSseEventBytes) {
      fail();
    }
  }
}

Result<Event> decode_event(const SseMessage& message) {
  if (message.event != "snapshot" && message.event != "change" && message.event != "reload") {
    return Error{ErrorCode::UnknownKind, "event " + message.event};
  }
  const json data = json::parse(message.data, nullptr, false);
  if (data.is_discarded()) {
    return invalid("event data is not valid JSON");
  }
  return decode_event_data(message.event, data);
}

}  // namespace astrosim::stateapi
