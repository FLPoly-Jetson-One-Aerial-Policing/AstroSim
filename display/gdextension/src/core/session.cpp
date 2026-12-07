#include "core/session.hpp"

#include <utility>

#include "astrosim/proto/wire.hpp"

namespace astrosim::display {

namespace {

/// @brief Shared decode logic for a protocol namespace; @p Decoded and @p Wire differ per stream.
template <class Decoded, class Wire, class Body>
Decoded classify(std::span<const std::byte> datagram) {
  Decoded d;
  const auto result = Wire::decode(datagram);
  if (const auto* err = std::get_if<typename Wire::DecodeError>(&result)) {
    d.kind = Decoded::Kind::Error;
    d.error = Wire::toString(*err);
    return d;
  }
  const auto* packet = std::get_if<typename Wire::Packet>(&result);
  if (!packet) return d;
  if (const auto* body = std::get_if<Body>(&packet->msg)) {
    d.kind = Decoded::Kind::Message;
    d.seq = packet->seq;
    d.msg = *body;
  } else {
    d.kind = Decoded::Kind::WrongType;
  }
  return d;
}

struct EngineWire {
  using DecodeError = proto::wire::DecodeError;
  using Packet = proto::wire::Packet;
  static auto decode(std::span<const std::byte> d) { return proto::wire::decode(d); }
  static const char* toString(DecodeError e) { return proto::wire::toString(e); }
};

struct FcWire {
  using DecodeError = proto::fc_wire::DecodeError;
  using Packet = proto::fc_wire::Packet;
  static auto decode(std::span<const std::byte> d) { return proto::fc_wire::decode(d); }
  static const char* toString(DecodeError e) { return proto::fc_wire::toString(e); }
};

}  // namespace

EngineTraits::Decoded EngineTraits::decode(std::span<const std::byte> datagram) {
  return classify<Decoded, EngineWire, proto::StateMsg>(datagram);
}

std::vector<std::byte> EngineTraits::subscribe(std::uint32_t seq) {
  return proto::wire::encode(proto::SubscribeMsg{}, seq);
}

FcTraits::Decoded FcTraits::decode(std::span<const std::byte> datagram) {
  return classify<Decoded, FcWire, proto::FcTelemetryMsg>(datagram);
}

std::vector<std::byte> FcTraits::subscribe(std::uint32_t seq) {
  return proto::fc_wire::encode(proto::SubscribeMsg{}, seq);
}

template <class Traits>
StreamSession<Traits>::StreamSession(SessionConfig config) : config_(config) {}

template <class Traits>
void StreamSession<Traits>::setConfig(const SessionConfig& config) {
  config_ = config;
}

template <class Traits>
const SessionConfig& StreamSession<Traits>::config() const {
  return config_;
}

template <class Traits>
void StreamSession<Traits>::start(double now_s) {
  running_ = true;
  connected_ = false;
  have_last_ = false;
  stale_run_ = 0;
  next_subscribe_seq_ = 1;
  subscribe_due_ = true;
  last_subscribe_s_ = now_s;
}

template <class Traits>
void StreamSession<Traits>::stop() {
  running_ = false;
  connected_ = false;
  have_last_ = false;
  stale_run_ = 0;
  subscribe_due_ = false;
}

template <class Traits>
bool StreamSession<Traits>::running() const {
  return running_;
}

template <class Traits>
std::optional<std::vector<std::byte>> StreamSession<Traits>::tick(double now_s) {
  if (!running_) return std::nullopt;
  if (connected_ && now_s - stats_.last_rx_s > config_.stale_timeout_s) {
    connected_ = false;
    have_last_ = false;
    stale_run_ = 0;
  }
  if (!subscribe_due_ && now_s - last_subscribe_s_ < config_.subscribe_period_s) return std::nullopt;
  subscribe_due_ = false;
  last_subscribe_s_ = now_s;
  ++stats_.subscribes_sent;
  return Traits::subscribe(next_subscribe_seq_++);
}

template <class Traits>
std::optional<typename StreamSession<Traits>::Accepted> StreamSession<Traits>::onDatagram(
    std::span<const std::byte> datagram, double now_s) {
  if (!running_) return std::nullopt;
  ++stats_.received;
  auto decoded = Traits::decode(datagram);
  using Kind = decltype(decoded.kind);
  if (decoded.kind == Kind::Error) {
    ++stats_.decode_errors[decoded.error];
    return std::nullopt;
  }
  if (decoded.kind == Kind::WrongType) {
    ++stats_.wrong_type;
    return std::nullopt;
  }
  if (have_last_) {
    if (decoded.seq == last_seq_) {
      ++stats_.dropped_duplicate;
      return std::nullopt;
    }
    if (!proto::wire::seqNewer(decoded.seq, last_seq_)) {
      if (stale_run_ < config_.resync_after_stale) {
        ++stale_run_;
        ++stats_.dropped_stale;
        return std::nullopt;
      }
      ++stats_.resyncs;
    }
  }
  have_last_ = true;
  last_seq_ = decoded.seq;
  stale_run_ = 0;
  connected_ = true;
  stats_.last_rx_s = now_s;
  ++stats_.accepted;
  return Accepted{decoded.seq, std::move(decoded.msg)};
}

template <class Traits>
bool StreamSession<Traits>::connected() const {
  return connected_;
}

template <class Traits>
const LinkStats& StreamSession<Traits>::stats() const {
  return stats_;
}

template class StreamSession<EngineTraits>;
template class StreamSession<FcTraits>;

}  // namespace astrosim::display
