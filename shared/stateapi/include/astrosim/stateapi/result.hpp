#pragma once
/**
 * @file result.hpp
 * @brief A value-or-error result type for the state API. Standard C++20 only.
 */
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace astrosim::stateapi {

/// @brief Why an operation failed. Each value maps to one HTTP status in the server.
enum class ErrorCode {
  BadRequest,      ///< The request is malformed: not JSON, wrong shape or bad envelope.
  UnknownKind,     ///< The message kind is not in the schema.
  InvalidPayload,  ///< The payload does not match the kind's fields or constraints.
  Conflict,        ///< The request's base revision is stale; `Error::revision` holds the current revision.
  Unavailable,     ///< The state API cannot be reached.
  Incompatible,    ///< The peer speaks an incompatible protocol major version.
};

/// @brief The snake_case wire name of an error code, e.g. `"bad_request"`.
/// @param code The error code.
/// @return The wire name.
inline std::string_view to_string(ErrorCode code) {
  switch (code) {
    case ErrorCode::BadRequest: return "bad_request";
    case ErrorCode::UnknownKind: return "unknown_kind";
    case ErrorCode::InvalidPayload: return "invalid_payload";
    case ErrorCode::Conflict: return "conflict";
    case ErrorCode::Unavailable: return "unavailable";
    case ErrorCode::Incompatible: return "incompatible";
  }
  return "bad_request";
}

/// @brief An error code with a human-readable detail.
struct Error {
  ErrorCode code;      ///< What kind of failure.
  std::string detail;  ///< Human-readable explanation.
  /// For `Conflict`: the revision the store (or server) was at. Empty for every other error.
  std::optional<std::uint64_t> revision = std::nullopt;
};

/// @brief Either a value of type `T` or an @ref Error.
template <class T>
class Result {
 public:
  /// @brief Hold a value.
  /// @param value The value.
  Result(T value) : data_(std::in_place_index<0>, std::move(value)) {}
  /// @brief Hold an error.
  /// @param error The error.
  Result(Error error) : data_(std::in_place_index<1>, std::move(error)) {}

  /// @brief True when this holds a value.
  /// @return Whether a value is held.
  bool ok() const { return data_.index() == 0; }

  /// @brief The value. @throws std::logic_error when this holds an error.
  /// @return The value.
  T& value() & { return *checked_value(); }
  /// @copydoc value()
  const T& value() const& { return *checked_value(); }
  /// @copydoc value()
  T&& value() && { return std::move(*checked_value()); }

  /// @brief The error. @throws std::logic_error when this holds a value.
  /// @return The error.
  const Error& error() const {
    if (ok()) {
      throw std::logic_error("Result holds a value, not an error");
    }
    return std::get<1>(data_);
  }

 private:
  T* checked_value() {
    if (!ok()) {
      throw std::logic_error("Result holds an error: " + std::get<1>(data_).detail);
    }
    return &std::get<0>(data_);
  }
  const T* checked_value() const {
    if (!ok()) {
      throw std::logic_error("Result holds an error: " + std::get<1>(data_).detail);
    }
    return &std::get<0>(data_);
  }

  std::variant<T, Error> data_;
};

}  // namespace astrosim::stateapi
